"""Official Meta Graph API only. Real network I/O disabled by default."""
from contextlib import closing
from dataclasses import dataclass,field
import base64
import hashlib
import hmac
import json
import os
import re
import time
import uuid
from urllib.parse import urlparse
import httpx
import voice_store as store
from voice_audio import MAX_MEDIA,AudioError,from_whatsapp,to_whatsapp

PHONE_RE=re.compile(r"[1-9][0-9]{7,14}\Z")
STATUS_RANK={"sent":1,"delivered":2,"read":3,"played":4,"failed":1}

@dataclass(repr=False)
class Settings:
    access_token:str=""
    phone_number_id:str=""
    waba_id:str=""
    app_secret:str=""
    verify_token:str=""
    graph_version:str="v26.0"
    real_io:bool=False
    def validate(self):
        if not re.fullmatch(r"v(?:2[5-9]|[3-9][0-9])\.0",self.graph_version): raise ValueError("Pin a supported Graph API version")
        if self.phone_number_id and not re.fullmatch(r"[0-9]{1,32}",self.phone_number_id): raise ValueError("Invalid phone number ID")
        if self.waba_id and not re.fullmatch(r"[0-9]{1,32}",self.waba_id): raise ValueError("Invalid WABA ID")
        if self.real_io and not all((self.access_token,self.phone_number_id,self.app_secret,self.verify_token)):
            raise ValueError("Real API disabled until all credentials configured")

def settings_from_env():
    result=Settings(access_token=os.getenv("WHATSAPP_ACCESS_TOKEN",""),phone_number_id=os.getenv("WHATSAPP_PHONE_NUMBER_ID",""),
        waba_id=os.getenv("WHATSAPP_WABA_ID",""),app_secret=os.getenv("WHATSAPP_APP_SECRET",""),verify_token=os.getenv("WHATSAPP_WEBHOOK_VERIFY_TOKEN",""),
        graph_version=os.getenv("WHATSAPP_GRAPH_VERSION","v26.0"),real_io=os.getenv("WHATSAPP_ENABLE_REAL_IO","0")=="1")
    result.validate(); return result

def link_family(path,device,phone,*,consent,authorized_test):
    if not consent or not PHONE_RE.fullmatch(phone) or not store.DEVICE_RE.fullmatch(device): raise ValueError("Explicit consent and E164 digits required")
    with closing(store.connect(path)) as db,db:
        prior=db.execute("SELECT device_id,authorized FROM family_links WHERE phone=?",(phone,)).fetchone()
        if prior and prior[0]!=device and prior[1]: raise ValueError("Phone already assigned; revoke explicitly first")
        if not prior and db.execute("SELECT count(*) FROM family_links WHERE device_id=? AND authorized=1",(device,)).fetchone()[0]>=8:
            raise ValueError("Prototype family limit reached")
        db.execute("INSERT INTO family_links(phone,device_id,authorized,authorized_test,consented_at) VALUES(?,?,1,?,?) ON CONFLICT(phone) DO UPDATE SET device_id=excluded.device_id,authorized=1,authorized_test=excluded.authorized_test,consented_at=excluded.consented_at,last_user_ts=CASE WHEN family_links.device_id=excluded.device_id THEN family_links.last_user_ts ELSE NULL END",
                   (phone,device,int(authorized_test),time.time()))

def revoke_family(path,phone):
    if not PHONE_RE.fullmatch(phone): raise ValueError("Invalid phone")
    with closing(store.connect(path)) as db,db:
        db.execute("UPDATE family_links SET authorized=0 WHERE phone=?",(phone,))
        db.execute("UPDATE wa_events SET state='REJECTED',error='AUTH_REVOKED' WHERE phone=? AND state='PENDING'",(phone,))
        db.execute("UPDATE wa_jobs SET state='REJECTED',error='AUTH_REVOKED' WHERE phone=? AND state IN ('PENDING','WAIT_WINDOW')",(phone,))

def signature_valid(raw,signature,secret):
    if not secret or not re.fullmatch(r"sha256=[0-9a-f]{64}",signature or ""): return False
    expected=hmac.new(secret.encode(),raw,hashlib.sha256).hexdigest()
    return hmac.compare_digest(signature[7:],expected)

def _sha_bytes(value):
    if re.fullmatch(r"[0-9a-fA-F]{64}",value or ""): return bytes.fromhex(value)
    try:
        decoded=base64.b64decode(value,validate=True)
        if len(decoded)==32: return decoded
    except (ValueError,TypeError): pass
    raise ValueError("Invalid media digest")

def process_webhook(path,body,settings,*,now=None):
    """Call only after raw-body HMAC validation; persist first, download in worker."""
    now=time.time() if now is None else now
    if body.get("object")!="whatsapp_business_account" or not isinstance(body.get("entry"),list): raise ValueError("Wrong webhook object")
    if len(body["entry"])>32: raise ValueError("Excessive event batch")
    accepted=0
    with closing(store.connect(path)) as db,db:
        for entry in body["entry"]:
            if settings.waba_id and entry.get("id")!=settings.waba_id: continue
            changes=entry.get("changes",[])
            if not isinstance(changes,list) or len(changes)>64: raise ValueError("Invalid changes")
            for change in changes:
                value=change.get("value",{})
                if change.get("field")!="messages" or value.get("metadata",{}).get("phone_number_id")!=settings.phone_number_id: continue
                messages=value.get("messages",[]); statuses=value.get("statuses",[])
                if not isinstance(messages,list) or not isinstance(statuses,list) or len(messages)+len(statuses)>128: raise ValueError("Invalid batch")
                for message in messages:
                    phone=message.get("from",""); mid=message.get("id","")
                    if not PHONE_RE.fullmatch(phone) or not isinstance(mid,str) or not 1<=len(mid)<=256: continue
                    link=db.execute("SELECT * FROM family_links WHERE phone=? AND authorized=1 AND authorized_test=1",(phone,)).fetchone()
                    if not link: continue
                    timestamp=int(message.get("timestamp","0"))
                    if not 0<timestamp<=now+300: continue
                    db.execute("UPDATE family_links SET last_user_ts=MAX(COALESCE(last_user_ts,0),?) WHERE phone=?",(timestamp,phone))
                    audio=message.get("audio",{}) if message.get("type")=="audio" else None
                    if audio is None: continue
                    media=audio.get("id",""); mime=audio.get("mime_type",""); digest=audio.get("sha256","")
                    if not isinstance(media,str) or not re.fullmatch(r"[0-9]{1,64}",media) or not isinstance(mime,str): continue
                    _sha_bytes(digest)
                    key="in:"+mid
                    cursor=db.execute("INSERT OR IGNORE INTO wa_events(event_id,kind,phone,device_id,media_id,mime,expected_sha,state,created_at) VALUES(?,?,?,?,?,?,?,'PENDING',?)",
                        (key,"audio",phone,link["device_id"],media,mime,digest,now))
                    accepted+=cursor.rowcount
                for status in statuses:
                    state=status.get("status"); mid=status.get("id",""); ts=int(status.get("timestamp","0"))
                    if state not in STATUS_RANK or not isinstance(mid,str) or not 1<=len(mid)<=256 or not 0<ts<=now+300: continue
                    job=db.execute("SELECT * FROM wa_jobs WHERE wamid=?",(mid,)).fetchone()
                    if not job: continue
                    # Do not regress an already observed delivered/read/played state.
                    if STATUS_RANK.get(job["state"],-1)>STATUS_RANK[state] or ts<job["status_ts"]: continue
                    code=""
                    if state=="failed":
                        errors=status.get("errors",[])
                        if errors and isinstance(errors[0].get("code"),int): code=str(errors[0]["code"])
                    db.execute("UPDATE wa_jobs SET state=?,status_ts=?,error=? WHERE id=?",(state,ts,code,job["id"]))
    return accepted

class GraphClient:
    def __init__(self,settings,client=None):
        settings.validate(); self.s=settings
        self.client=client or httpx.Client(timeout=httpx.Timeout(15,connect=5),follow_redirects=False)
        self.owned=client is None
    def close(self):
        if self.owned: self.client.close()
    def _check(self):
        if not self.s.real_io: raise PermissionError("Real WhatsApp I/O disabled")
    def _url(self,tail): return f"https://graph.facebook.com/{self.s.graph_version}/{tail}"
    def _headers(self): return {"Authorization":"Bearer "+self.s.access_token}
    def json(self,method,tail,**kwargs):
        self._check()
        with self.client.stream(method,self._url(tail),headers=self._headers(),**kwargs) as response:
            if response.status_code!=200: raise RuntimeError("Meta HTTP "+str(response.status_code))
            raw=bytearray()
            for block in response.iter_bytes(4096):
                if len(raw)+len(block)>65536: raise ValueError("Meta JSON too large")
                raw.extend(block)
            return json.loads(raw)
    def upload_audio(self,wav):
        encoded=to_whatsapp(wav)
        data=self.json("POST",self.s.phone_number_id+"/media",data={"messaging_product":"whatsapp","type":"audio/ogg"},
            files={"file":("voice.ogg",encoded,"audio/ogg")})
        mid=data.get("id","")
        if not re.fullmatch(r"[0-9]{1,64}",mid): raise ValueError("Invalid media ID")
        return mid
    def send_audio(self,phone,media):
        data=self.json("POST",self.s.phone_number_id+"/messages",json={"messaging_product":"whatsapp","recipient_type":"individual", "to":phone,
            "type":"audio","audio":{"id":media,"voice":True}})
        mid=data.get("messages",[{}])[0].get("id","")
        if not isinstance(mid,str) or not 1<=len(mid)<=256: raise ValueError("Invalid WhatsApp message ID")
        return mid
    def download_audio(self,media,expected):
        meta=self.json("GET",media,params={"phone_number_id":self.s.phone_number_id})
        u=urlparse(meta.get("url","")); host=u.hostname or ""
        if u.scheme!="https" or u.username or u.password or u.port not in (None,443) or not (host=="lookaside.fbsbx.com" or host.endswith(".fbcdn.net")):
            raise ValueError("Media origin rejected")
        if meta.get("id")!=media or not 0<int(meta.get("file_size",0))<=MAX_MEDIA: raise ValueError("Media size/ID rejected")
        raw=bytearray()
        with self.client.stream("GET",meta["url"],headers=self._headers()) as response:
            if response.status_code!=200: raise RuntimeError("Media download HTTP "+str(response.status_code))
            for block in response.iter_bytes(4096):
                if len(raw)+len(block)>MAX_MEDIA: raise ValueError("Media too large")
                raw.extend(block)
        if len(raw)!=int(meta["file_size"]): raise ValueError("Media length mismatch")
        digest=hashlib.sha256(raw).digest()
        if not hmac.compare_digest(digest,_sha_bytes(expected)) or not hmac.compare_digest(digest,_sha_bytes(meta.get("sha256",""))):
            raise ValueError("Media SHA256 mismatch")
        return from_whatsapp(bytes(raw),meta.get("mime_type",""))

def queue_outgoing(path,mid,phone,*,authorized_test):
    if not authorized_test or not PHONE_RE.fullmatch(phone): raise PermissionError("Explicit test authorization required")
    with closing(store.connect(path)) as db,db:
        message=db.execute("SELECT * FROM voice_messages WHERE id=? AND direction='OUT' AND authorized_test=1",(mid,)).fetchone()
        link=db.execute("SELECT * FROM family_links WHERE phone=? AND authorized=1 AND authorized_test=1",(phone,)).fetchone()
        if not message or not link or link["device_id"]!=message["device_id"]: raise PermissionError("Recipient not authorized for this device")
        db.execute("INSERT OR IGNORE INTO wa_jobs(id,message_id,phone,state,created_at) VALUES(?,?,?,'PENDING',?)",(uuid.uuid4().hex,mid,phone,time.time()))

def work_once(path,client,*,now=None):
    """One process owns jobs (launcher lock). No automatic retry of ambiguous sends."""
    if not client.s.real_io: return dict(processed=0,disabled=True)
    now=time.time() if now is None else now; count=0
    with closing(store.connect(path)) as db:
        incoming=db.execute("SELECT * FROM wa_events WHERE state='PENDING' AND due<=? ORDER BY created_at LIMIT 5",(now,)).fetchall()
    for event in incoming:
        try:
            with closing(store.connect(path)) as db:
                link=db.execute("SELECT 1 FROM family_links WHERE phone=? AND device_id=? AND authorized=1 AND authorized_test=1",(event["phone"],event["device_id"])).fetchone()
            if not link: raise PermissionError("Family authorization revoked")
            wav=client.download_audio(event["media_id"],event["expected_sha"])
            store.commit_message(path,event["device_id"],event["event_id"],"IN",wav,authorized_test=True,source="whatsapp")
            with closing(store.connect(path)) as db,db: db.execute("UPDATE wa_events SET state='DONE',error=NULL WHERE event_id=?",(event["event_id"],))
        except (AudioError,ValueError,PermissionError):
            with closing(store.connect(path)) as db,db: db.execute("UPDATE wa_events SET state='REJECTED',error='FORMAT_DURATION_OR_AUTH' WHERE event_id=?",(event["event_id"],))
        except Exception:
            attempts=event["attempts"]+1
            with closing(store.connect(path)) as db,db:
                db.execute("UPDATE wa_events SET attempts=?,due=?,error='TRANSIENT' WHERE event_id=?",(attempts,now+min(60,2**min(attempts,6)),event["event_id"]))
        count+=1
    with closing(store.connect(path)) as db,db:
        # A prior process died during a POST: do not send the voice twice.
        db.execute("UPDATE wa_jobs SET state='UNKNOWN',error='MANUAL_RECONCILIATION_REQUIRED' WHERE state='SUBMITTING'")
        jobs=db.execute("SELECT * FROM wa_jobs WHERE state IN ('PENDING','WAIT_WINDOW') AND due<=? ORDER BY created_at LIMIT 5",(now,)).fetchall()
    for job in jobs:
        with closing(store.connect(path)) as db,db:
            link=db.execute("SELECT * FROM family_links WHERE phone=? AND authorized=1 AND authorized_test=1",(job["phone"],)).fetchone()
            msg=db.execute("SELECT * FROM voice_messages WHERE id=?",(job["message_id"],)).fetchone()
            if not link or not msg or link["device_id"]!=msg["device_id"]:
                db.execute("UPDATE wa_jobs SET state='REJECTED',error='AUTH' WHERE id=?",(job["id"],)); continue
            if not link["last_user_ts"] or not 0<=now-link["last_user_ts"]<24*3600:
                db.execute("UPDATE wa_jobs SET state='WAIT_WINDOW',due=?,error='USER_MUST_OPEN_24H_WINDOW' WHERE id=?",(now+30,job["id"])); continue
        try:
            media=job["media_id"] or client.upload_audio(msg["wav"])
            with closing(store.connect(path)) as db,db:
                db.execute("UPDATE wa_jobs SET media_id=?,state='SUBMITTING' WHERE id=?",(media,job["id"]))
            wamid=client.send_audio(job["phone"],media)
            with closing(store.connect(path)) as db,db:
                db.execute("UPDATE wa_jobs SET state='sent',wamid=?,error=NULL WHERE id=?",(wamid,job["id"]))
        except Exception:
            with closing(store.connect(path)) as db,db:
                row=db.execute("SELECT state FROM wa_jobs WHERE id=?",(job["id"],)).fetchone()
                state="UNKNOWN" if row[0]=="SUBMITTING" else "PENDING"
                attempts=job["attempts"]+1
                db.execute("UPDATE wa_jobs SET state=?,attempts=?,due=?,error='API_ERROR_OR_AMBIGUOUS_SEND' WHERE id=?",
                    (state,attempts,now+min(60,2**min(attempts,6)),job["id"]))
        count+=1
    return dict(processed=count,disabled=False)
