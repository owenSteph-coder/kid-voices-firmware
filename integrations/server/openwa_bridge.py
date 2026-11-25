"""One-contact OpenWA v5 bridge. No Meta API, public endpoint or history scan."""
from contextlib import closing
from dataclasses import dataclass
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import time
import httpx
import voice_store as store
from voice_audio import AudioError,MAX_MEDIA,from_whatsapp,to_whatsapp

ROOT=Path(__file__).resolve().parent.parent
MAX_EVENT=262144
MAX_QUEUE=100
DIRECT_RE=re.compile(r"[1-9][0-9]{7,14}@c\.us\Z")
LID_RE=re.compile(r"[0-9]{1,32}@lid\Z")

@dataclass(frozen=True,repr=False)
class Settings:
    device:str
    contact:str
    enabled_at:float
    api_key:str=""

def settings(*,with_key=False):
    path=Path(os.getenv("KV_OPENWA_CONFIG",ROOT/"openwa/private/mvp.json"))
    if not path.exists(): return None
    try:
        data=json.loads(path.read_text(encoding="utf-8-sig"))
        if not isinstance(data,dict): raise ValueError()
        if data.get("enabled") is not True or data.get("authorized_test") is not True: return None
        device=data["device"]; contact=data["contact"]; stamp=data["enabled_at"]
        if not store.DEVICE_RE.fullmatch(device) or not DIRECT_RE.fullmatch(contact): raise ValueError()
        if isinstance(stamp,bool) or not isinstance(stamp,(int,float)) or not 0<stamp<=time.time()+300: raise ValueError()
        key=""
        if with_key:
            secrets=Path(os.getenv("KV_OPENWA_SECRETS",ROOT/"openwa/private/secrets.json"))
            key=json.loads(secrets.read_text(encoding="utf-8-sig"))["apiKey"]
            if not re.fullmatch(r"[0-9a-f]{64}",key): raise ValueError()
        return Settings(device,contact,float(stamp),key)
    except (OSError,KeyError,TypeError,ValueError) as error:
        raise ValueError("Invalid private OpenWA configuration; bridge disabled") from error

def initialize(path):
    with closing(store.connect(path)) as db,db:
        db.executescript("""
        CREATE TABLE IF NOT EXISTS openwa_out(
          message_id TEXT PRIMARY KEY REFERENCES voice_messages(id),device_id TEXT NOT NULL,
          contact TEXT NOT NULL,state TEXT NOT NULL,waid TEXT,error TEXT,
          attempts INTEGER NOT NULL DEFAULT 0,due REAL NOT NULL DEFAULT 0,
          created_at REAL NOT NULL);
        CREATE TABLE IF NOT EXISTS openwa_in(
          event_id TEXT PRIMARY KEY,device_id TEXT NOT NULL,contact TEXT NOT NULL,
          payload TEXT NOT NULL,state TEXT NOT NULL,error TEXT,
          attempts INTEGER NOT NULL DEFAULT 0,due REAL NOT NULL DEFAULT 0,
          created_at REAL NOT NULL,message_id TEXT);
        """)

def enqueue_uploaded(path,device,mid):
    """Only an explicit fresh upload triggers this. Never enumerate old WAVs."""
    cfg=settings()
    if cfg is None or cfg.device!=device: return False
    with closing(store.connect(path)) as db,db:
        row=db.execute("SELECT direction,authorized_test,created_at FROM voice_messages WHERE id=? AND device_id=?",(mid,device)).fetchone()
        if not row or row[0]!="OUT" or not row[1] or row[2]<cfg.enabled_at: return False
        if db.execute("SELECT 1 FROM openwa_out WHERE message_id=?",(mid,)).fetchone(): return True
        if db.execute("SELECT count(*) FROM openwa_out WHERE state IN ('PENDING','SUBMITTING')").fetchone()[0]>=MAX_QUEUE:
            raise OverflowError("OpenWA queue full; uploaded WAV retained")
        db.execute("INSERT INTO openwa_out(message_id,device_id,contact,state,created_at) VALUES(?,?,?,'PENDING',?)",(mid,device,cfg.contact,time.time()))
    return True

class EasyError(Exception):
    def __init__(self,code,*,not_sent=False):
        super().__init__(code); self.code=code; self.not_sent=not_sent

def rejection_code(status,body):
    # Persist only an allowlisted cause and HTTP status. Raw errors may contain
    # phone IDs, local paths or data URLs and must never reach logs/SQLite.
    error=body.get("error")
    known={
        "Not a contact":"NOT_A_CONTACT",
        "The current media patch is unavailable in this session.":"MEDIA_PATCH_UNAVAILABLE",
        "Audio sending requires audio media.":"INVALID_AUDIO_MEDIA",
        "Media submission did not return a message ID or success status; check the chat before retrying.":"NO_SEND_CONFIRMATION",
        "Starting a chat with a new number requires an applied restricted or premium license.":"NEW_CHAT_LICENSE_REQUIRED",
    }
    cause=known.get(error,"REJECTED") if isinstance(error,str) else "REJECTED"
    return f"OPENWA_{cause}_HTTP_{status}"

class EasyAPI:
    def __init__(self,key,*,transport=None):
        self.http=httpx.Client(base_url="http://127.0.0.1:8080",headers={"X-API-Key":key},
                               timeout=httpx.Timeout(40,connect=5),follow_redirects=False,trust_env=False,transport=transport)
    def close(self): self.http.close()
    def health(self):
        response=self.http.get("/health")
        response.raise_for_status(); body=response.json()
        return isinstance(body,dict) and body.get("connected") is True and isinstance(body.get("session"),dict) and body["session"].get("ready") is True
    def call(self,route,arguments,*,method="POST",limit=MAX_MEDIA*4//3+4096):
        # Fixed loopback base, fixed source-backed routes, never follow URLs from messages.
        kwargs={"params":{key:str(value).lower() if isinstance(value,bool) else value for key,value in arguments.items()}} if method=="GET" else {"json":arguments}
        try:
            with self.http.stream(method,route,**kwargs) as response:
                raw=bytearray()
                for block in response.iter_bytes():
                    if len(raw)+len(block)>limit: raise EasyError("OPENWA_RESPONSE_LIMIT")
                    raw.extend(block)
                try: body=json.loads(raw)
                except (ValueError,UnicodeDecodeError): raise EasyError("OPENWA_INVALID_RESPONSE")
                if not isinstance(body,dict): raise EasyError("OPENWA_INVALID_RESPONSE")
                if response.status_code!=200 or body.get("success") is not True:
                    # Only rejection before dispatch is safe to retry automatically.
                    unavailable=response.status_code==503 and body.get("error")=="API not available until the session is truly ready"
                    known=response.status_code in (400,401,403,404,405,422) or unavailable
                    raise EasyError("OPENWA_NOT_READY" if unavailable else rejection_code(response.status_code,body),not_sent=known)
                return body.get("data")
        except httpx.ConnectError as error: raise EasyError("OPENWA_CONNECT",not_sent=True) from error
        except httpx.HTTPError as error: raise EasyError("OPENWA_CONNECTION_OUTCOME_UNKNOWN") from error
    def aliases(self,cfg):
        allowed={cfg.contact}
        contact=self.call("/api/contacts/get",{"contactId":cfg.contact},method="GET",limit=MAX_EVENT)
        # getContact was requested for exactly the configured number. Its canonical
        # opaque ID is the only LID alias trusted; never accept an arbitrary sender.
        if isinstance(contact,dict) and isinstance(contact.get("id"),str) and LID_RE.fullmatch(contact["id"]): allowed.add(contact["id"])
        return allowed
    def catch_up(self,cfg):
        messages=self.call("/api/messages/getAll",{"chatId":cfg.contact,"includeMe":False,"includeNotifications":False},method="GET",limit=2*1024*1024)
        if not isinstance(messages,list): raise EasyError("OPENWA_INVALID_HISTORY")
        return messages
    def send_ptt(self,contact,ogg):
        value=self.call("/api/messages/sendPtt",{"to":contact,"file":"data:audio/ogg;base64,"+base64.b64encode(ogg).decode(),"options":{}},limit=65536)
        mid=value.get("_serialized") if isinstance(value,dict) else value
        if not isinstance(mid,str) or not 1<=len(mid)<=512 or "\0" in mid: raise EasyError("OPENWA_SEND_OUTCOME_UNKNOWN")
        return mid
    def media(self,message):
        value=self.call("/api/media/decrypt",{"message":message})
        if not isinstance(value,str) or not value.startswith("data:audio/") or ";base64," not in value: raise AudioError("Invalid audio data URL")
        prefix,encoded=value.split(";base64,",1)
        if len(encoded)>4*((MAX_MEDIA+2)//3): raise AudioError("Media size exceeded")
        try: data=base64.b64decode(encoded,validate=True)
        except ValueError as error: raise AudioError("Invalid audio encoding") from error
        if len(data)>MAX_MEDIA: raise AudioError("Media size exceeded")
        return data,prefix[5:]

def receive(path,cfg,message,aliases,*,now=None):
    """Durably record ONLY an authorized, fresh direct voice note."""
    now=time.time() if now is None else now
    if not isinstance(message,dict): return False
    if message.get("fromMe") is not False or message.get("isGroupMsg") is not False or message.get("type")!="ptt": return False
    if message.get("self")!="in": return False
    if not isinstance(message.get("chat"),dict) or message["chat"].get("isGroup") is not False: return False
    direct=message.get("from") in aliases and message.get("chatId") in aliases
    if not direct:
        # Real v5 serializers can return a PN contact from getContact(number),
        # while the same direct message uses its LID. Bind that LID only when
        # BOTH serialized sender and chat.contact identify the configured PN.
        sender=message.get("sender"); chat=message["chat"]; contact=chat.get("contact")
        lid=message.get("from")
        direct=(isinstance(lid,str) and bool(LID_RE.fullmatch(lid)) and message.get("chatId")==lid and chat.get("id")==lid and
                isinstance(sender,dict) and sender.get("id")==cfg.contact and sender.get("lid")==lid and
                isinstance(contact,dict) and contact.get("id")==cfg.contact and contact.get("lid")==lid)
    if not direct: return False
    mid=message.get("id"); stamp=message.get("t")
    if not isinstance(mid,str) or not 1<=len(mid)<=512 or "\0" in mid: return False
    if isinstance(stamp,bool) or not isinstance(stamp,(int,float)): return False
    if stamp>1e12: stamp/=1000
    if not cfg.enabled_at<=stamp<=now+300: return False
    # Keep media fields required by v5 decryptMedia, but avoid persisting chat history.
    message=dict(message)
    for field in ("chat","sender"):
        if not isinstance(message.get(field),dict): return False
        message[field]={key:value for key,value in message[field].items() if key!="msgs"}
    payload=json.dumps(message,separators=(",",":"))
    if len(payload.encode())>MAX_EVENT: return False
    with closing(store.connect(path)) as db,db:
        if db.execute("SELECT 1 FROM openwa_in WHERE event_id=?",(mid,)).fetchone(): return False
        if db.execute("SELECT count(*) FROM openwa_in WHERE state='PENDING'").fetchone()[0]>=MAX_QUEUE: raise OverflowError("Incoming queue full")
        db.execute("INSERT INTO openwa_in(event_id,device_id,contact,payload,state,created_at) VALUES(?,?,?,?,'PENDING',?)",(mid,cfg.device,cfg.contact,payload,now))
    return True

def recover_uncertain(path):
    """Only at exclusive worker startup; an in-flight send may have succeeded."""
    with closing(store.connect(path)) as db,db:
        db.execute("UPDATE openwa_out SET state='UNKNOWN',error='INTERRUPTED_SEND_CHECK_CHAT' WHERE state='SUBMITTING'")

def _update(path,table,key,value,**fields):
    assert table in ("openwa_in","openwa_out") and key in ("event_id","message_id")
    assert set(fields)<={"state","error","attempts","due","waid","message_id"}
    with closing(store.connect(path)) as db,db:
        db.execute("UPDATE "+table+" SET "+",".join(k+"=?" for k in fields)+" WHERE "+key+"=?",(*fields.values(),value))

def work_once(path,cfg,client):
    now=time.time()
    with closing(store.connect(path)) as db:
        incoming=db.execute("SELECT * FROM openwa_in WHERE state='PENDING' AND due<=? ORDER BY created_at LIMIT 1",(now,)).fetchone()
    if incoming:
        try:
            if incoming["device_id"]!=cfg.device or incoming["contact"]!=cfg.contact: raise AudioError("Configuration changed")
            message=json.loads(incoming["payload"])
            data,mime=client.media(message)
            wav=from_whatsapp(data,mime)
            local="openwa:"+hashlib.sha256(incoming["event_id"].encode()).hexdigest()
            receipt=store.commit_message(path,cfg.device,local,"IN",wav,authorized_test=True,source="openwa")
            _update(path,"openwa_in","event_id",incoming["event_id"],state="DONE",message_id=receipt["id"],error=None)
            return "INCOMING_READY"
        except (AudioError,ValueError,FileExistsError):
            _update(path,"openwa_in","event_id",incoming["event_id"],state="REJECTED",error="INVALID_OR_OVER_5S_AUDIO")
            return "INCOMING_REJECTED"
        except (EasyError,OverflowError):
            attempts=incoming["attempts"]+1
            _update(path,"openwa_in","event_id",incoming["event_id"],attempts=attempts,due=now+min(60,2**min(attempts,6)),error="RETRY_MEDIA_OR_CAPACITY")
    with closing(store.connect(path)) as db:
        outgoing=db.execute("SELECT * FROM openwa_out WHERE state='PENDING' AND due<=? ORDER BY created_at LIMIT 1",(now,)).fetchone()
    if not outgoing: return None
    mid=outgoing["message_id"]
    if outgoing["device_id"]!=cfg.device or outgoing["contact"]!=cfg.contact or outgoing["created_at"]<cfg.enabled_at:
        _update(path,"openwa_out","message_id",mid,state="REJECTED",error="CONFIG_CHANGED")
        return "OUTGOING_REJECTED"
    row=store.find(path,cfg.device,mid)
    try:
        if not row or not row["authorized_test"] or row["direction"]!="OUT" or hashlib.sha256(row["wav"]).hexdigest()!=row["sha256"]: raise AudioError("Invalid source")
        ogg=to_whatsapp(row["wav"])
    except AudioError:
        _update(path,"openwa_out","message_id",mid,state="REJECTED",error="INVALID_SOURCE_WAV")
        return "OUTGOING_REJECTED"
    _update(path,"openwa_out","message_id",mid,state="SUBMITTING",error=None)
    try:
        waid=client.send_ptt(cfg.contact,ogg)
        _update(path,"openwa_out","message_id",mid,state="SENT",waid=waid,error=None)
        return "OUTGOING_SENT"
    except EasyError as error:
        attempts=outgoing["attempts"]+1
        _update(path,"openwa_out","message_id",mid,state="PENDING" if error.not_sent else "UNKNOWN",attempts=attempts,
                due=now+min(60,2**min(attempts,6)),error=error.code)
        return "OUTGOING_RETRY" if error.not_sent else "OUTGOING_UNKNOWN_CHECK_CHAT"

def sse_messages(lines):
    """Bounded SSE envelopes; API key remains a header, never a URL parameter."""
    data=[]; size=0
    for line in lines:
        if not line:
            if data:
                try:
                    event=json.loads("\n".join(data))
                    if event.get("event")=="message.received" and isinstance(event.get("payload"),dict): yield event["payload"].get("message")
                except (ValueError,TypeError): pass
            data=[]; size=0
        elif line.startswith("data:"):
            value=line[5:].lstrip(); size+=len(value.encode())
            if size>MAX_EVENT: raise ValueError("SSE event exceeded bound")
            data.append(value)
