import base64
from contextlib import closing
import hashlib
import hmac
import json
import time
import pytest
import httpx
from fastapi.testclient import TestClient
from app import create_app,provision
from webhook_app import create_webhook_app
import voice_store as store
from voice_audio import synthetic_wav,to_whatsapp
from whatsapp import Settings,GraphClient,signature_valid,link_family,revoke_family,process_webhook,queue_outgoing,work_once

DEVICE="kv-000000000001"; PHONE="16505550101"; NOW=1795546800

@pytest.fixture
def env(tmp_path):
    db=tmp_path/"db.sqlite3"; create_app(db); provision(db,DEVICE,"a"*64)
    s=Settings(access_token="test-meta-token",phone_number_id="123456789",waba_id="987654321",app_secret="synthetic-app-secret",verify_token="synthetic-verify",real_io=True)
    link_family(db,DEVICE,PHONE,consent=True,authorized_test=True)
    return db,s

def event(s,*,mid="wamid.synthetic-in",phone=PHONE,timestamp=NOW,kind="audio",digest=None):
    message={"id":mid,"from":phone,"timestamp":str(timestamp),"type":kind}
    if kind=="audio": message["audio"]={"id":"11111","mime_type":"audio/ogg; codecs=opus","sha256":digest or base64.b64encode(bytes(32)).decode()}
    return {"object":"whatsapp_business_account","entry":[{"id":s.waba_id,"changes":[{"field":"messages","value":{"metadata":{"phone_number_id":s.phone_number_id},"messages":[message]}}]}]}

def signed(s,body):
    raw=json.dumps(body,separators=(",",":")).encode()
    return raw,{"X-Hub-Signature-256":"sha256="+hmac.new(s.app_secret.encode(),raw,hashlib.sha256).hexdigest(),"Content-Type":"application/json"}

def count(db,table):
    with closing(store.connect(db)) as c: return c.execute("SELECT count(*) FROM "+table).fetchone()[0]

def test_webhook_validation_and_only_public_routes(env):
    db,s=env
    with TestClient(create_webhook_app(db,s)) as c:
        query={"hub.mode":"subscribe","hub.verify_token":s.verify_token,"hub.challenge":"123456"}
        assert c.get("/webhooks/whatsapp",params=query).text=="123456"
        assert c.get("/webhooks/whatsapp",params=dict(query,**{"hub.verify_token":"wrong"})).status_code==403
        assert c.get("/webhooks/whatsapp",params=dict(query,**{"hub.challenge":"<script>"})).status_code==403
        for route in ("/health","/api/v1/messages/inbox","/api/v1/devices/heartbeat","/docs"):
            assert c.get(route).status_code==404

def test_raw_hmac_dedup_and_no_network_in_webhook(env):
    db,s=env; body=event(s,timestamp=int(time.time())); raw,headers=signed(s,body)
    with TestClient(create_webhook_app(db,s)) as c:
        assert c.post("/webhooks/whatsapp",content=raw,headers=headers).status_code==200
        assert c.post("/webhooks/whatsapp",content=raw,headers=headers).status_code==200
        assert c.post("/webhooks/whatsapp",content=raw+b" ",headers=headers).status_code==403
    assert count(db,"wa_events")==1 and count(db,"voice_messages")==0

@pytest.mark.parametrize("signature",["","sha1="+"0"*40,"sha256="+"0"*64,"sha256="+"A"*64,"sha256=bad"])
def test_bad_signature_fails_before_parsing(env,signature):
    db,s=env
    with TestClient(create_webhook_app(db,s)) as c:
        assert c.post("/webhooks/whatsapp",content=b"not-json",headers={"X-Hub-Signature-256":signature}).status_code==403
    assert count(db,"wa_events")==0

def test_payload_bound_and_wrong_accounts(env):
    db,s=env
    with TestClient(create_webhook_app(db,s)) as c:
        assert c.post("/webhooks/whatsapp",content=b"x"*65537).status_code==413
        for modified in (event(s,phone="16505550199"),event(s,timestamp=int(time.time())+1000)):
            raw,h=signed(s,modified); assert c.post("/webhooks/whatsapp",content=raw,headers=h).status_code==200
        bad=event(s); bad["entry"][0]["id"]="00000"; raw,h=signed(s,bad)
        assert c.post("/webhooks/whatsapp",content=raw,headers=h).status_code==200
    assert count(db,"wa_events")==0

@pytest.mark.parametrize("host",["https://127.0.0.1/private","http://lookaside.fbsbx.com/audio","https://lookaside.fbsbx.com.evil.test/audio","https://example.test@evil.test/audio"])
def test_media_ssrf_rejected_before_token_forward(env,host):
    _,s=env; calls=[]
    def handler(req):
        calls.append(req)
        return httpx.Response(200,json={"id":"11111","url":host,"file_size":8,"sha256":"0"*64,"mime_type":"audio/ogg"})
    with httpx.Client(transport=httpx.MockTransport(handler)) as transport:
        client=GraphClient(s,transport)
        with pytest.raises(ValueError): client.download_audio("11111","0"*64)
    assert len(calls)==1 and calls[0].url.host=="graph.facebook.com"

def test_real_conversion_and_mocked_official_media_download(env):
    db,s=env; ogg=to_whatsapp(synthetic_wav()); sha=hashlib.sha256(ogg).hexdigest(); calls=[]
    def handler(req):
        calls.append(req)
        if req.url.host=="graph.facebook.com":
            return httpx.Response(200,json={"id":"11111","url":"https://lookaside.fbsbx.com/whatsapp_business/attachments/test","file_size":len(ogg),"sha256":sha,"mime_type":"audio/ogg"})
        return httpx.Response(200,content=ogg)
    process_webhook(db,event(s,digest=sha),s,now=NOW)
    with httpx.Client(transport=httpx.MockTransport(handler)) as transport:
        result=work_once(db,GraphClient(s,transport),now=NOW)
        assert result["processed"]==1
        assert work_once(db,GraphClient(s,transport),now=NOW)["processed"]==0
    assert len(calls)==2 and all(req.headers["authorization"]=="Bearer test-meta-token" for req in calls)
    assert store.inbox(db,DEVICE)["message"]["samples"]==16000

def test_media_hash_mismatch_and_authorization_revoked(env):
    db,s=env
    class Client:
        def __init__(self): self.s=s; self.calls=0
        def download_audio(self,*_): self.calls+=1; raise ValueError("Integrity rejected")
    client=Client(); process_webhook(db,event(s),s,now=NOW)
    work_once(db,client,now=NOW)
    with closing(store.connect(db)) as c: assert c.execute("SELECT state FROM wa_events").fetchone()[0]=="REJECTED"
    process_webhook(db,event(s,mid="wamid.second"),s,now=NOW)
    with closing(store.connect(db)) as c,c: c.execute("UPDATE family_links SET authorized=0")
    work_once(db,client,now=NOW); assert client.calls==1
    assert count(db,"voice_messages")==0

def test_retry_then_incoming_duplicate_and_full_store(env,monkeypatch):
    db,s=env; process_webhook(db,event(s),s,now=NOW)
    class Client:
        def __init__(self): self.s=s; self.calls=0
        def download_audio(self,*_):
            self.calls+=1
            if self.calls==1: raise httpx.ReadTimeout("synthetic timeout")
            return synthetic_wav()
    client=Client(); work_once(db,client,now=NOW)
    with closing(store.connect(db)) as c: row=c.execute("SELECT * FROM wa_events").fetchone(); assert row["state"]=="PENDING" and row["due"]>NOW
    work_once(db,client,now=NOW+1); assert client.calls==1
    work_once(db,client,now=NOW+3); assert client.calls==2 and count(db,"voice_messages")==1
    process_webhook(db,event(s),s,now=NOW+5); work_once(db,client,now=NOW+5); assert count(db,"voice_messages")==1
    monkeypatch.setattr(store,"MAX_DEVICE_MESSAGES",1)
    process_webhook(db,event(s,mid="wamid.quota"),s,now=NOW)
    work_once(db,client,now=NOW+5); assert count(db,"voice_messages")==1

def setup_outgoing(db,s,*,window=True):
    message=store.commit_message(db,DEVICE,"000000000001-0000000000000001","OUT",synthetic_wav(),authorized_test=True)
    if window: process_webhook(db,event(s,kind="text"),s,now=NOW)
    queue_outgoing(db,message["id"],PHONE,authorized_test=True)
    return message

def test_official_upload_send_dedup_and_delivery_statuses(env):
    db,s=env; message=setup_outgoing(db,s); calls=[]
    def handler(req):
        calls.append(req)
        assert req.url.host=="graph.facebook.com" and "/v26.0/" in req.url.path
        if req.url.path.endswith("/media"):
            assert b"OggS" in req.read() and b"audio/ogg" in req.read()
            return httpx.Response(200,json={"id":"99999"})
        payload=json.loads(req.read()); assert payload["type"]=="audio" and payload["audio"]==dict(id="99999",voice=True)
        return httpx.Response(200,json={"messages":[{"id":"wamid.mock-output"}]})
    with httpx.Client(transport=httpx.MockTransport(handler)) as transport:
        client=GraphClient(s,transport); work_once(db,client,now=NOW); work_once(db,client,now=NOW+1)
    assert len(calls)==2
    for state,timestamp in (("delivered",NOW+1),("read",NOW+2),("delivered",NOW+3),("played",NOW+4)):
        body=event(s,kind="text"); value=body["entry"][0]["changes"][0]["value"]; value.pop("messages")
        value["statuses"]=[{"id":"wamid.mock-output","status":state,"timestamp":str(timestamp)}]
        process_webhook(db,body,s,now=NOW+5)
    with closing(store.connect(db)) as c: assert c.execute("SELECT state FROM wa_jobs").fetchone()[0]=="played"

def test_window_closed_and_default_disabled_never_send(env):
    db,s=env; setup_outgoing(db,s,window=False)
    def forbidden(_): raise AssertionError("Must not access network")
    with httpx.Client(transport=httpx.MockTransport(forbidden)) as transport:
        client=GraphClient(s,transport); work_once(db,client,now=NOW)
        with closing(store.connect(db)) as c: assert c.execute("SELECT state FROM wa_jobs").fetchone()[0]=="WAIT_WINDOW"
        s.real_io=False; assert work_once(db,client,now=NOW+40)["disabled"]
        with pytest.raises(PermissionError): client.upload_audio(synthetic_wav())

def test_ambiguous_send_never_automatically_repeated(env):
    db,s=env; setup_outgoing(db,s)
    class Client:
        def __init__(self): self.s=s; self.sends=0
        def upload_audio(self,_): return "99999"
        def send_audio(self,*_): self.sends+=1; raise httpx.ReadTimeout("Response lost after request")
    client=Client(); work_once(db,client,now=NOW); work_once(db,client,now=NOW+100)
    assert client.sends==1
    with closing(store.connect(db)) as c: assert c.execute("SELECT state FROM wa_jobs").fetchone()[0]=="UNKNOWN"

def test_crash_after_submit_and_failed_webhook(env):
    db,s=env; setup_outgoing(db,s)
    with closing(store.connect(db)) as c,c: c.execute("UPDATE wa_jobs SET state='SUBMITTING'")
    class Client:
        def __init__(self): self.s=s
        def send_audio(self,*_): raise AssertionError("Must not resend ambiguous job")
    work_once(db,Client(),now=NOW)
    with closing(store.connect(db)) as c,c:
        assert c.execute("SELECT state FROM wa_jobs").fetchone()[0]=="UNKNOWN"
        c.execute("UPDATE wa_jobs SET state='sent',wamid='wamid.failed'")
    body=event(s,kind="text"); v=body["entry"][0]["changes"][0]["value"]; v.pop("messages")
    v["statuses"]=[{"id":"wamid.failed","timestamp":str(NOW),"status":"failed","errors":[{"code":131047,"title":"Do not log details"}]}]
    process_webhook(db,body,s,now=NOW)
    with closing(store.connect(db)) as c:
        row=c.execute("SELECT state,error FROM wa_jobs").fetchone(); assert tuple(row)==("failed","131047")

def test_family_mapping_opt_in_scope_and_no_reassignment(env):
    db,s=env
    with pytest.raises(ValueError): link_family(db,DEVICE,"16505550102",consent=False,authorized_test=True)
    with pytest.raises(ValueError): link_family(db,"kv-000000000002",PHONE,consent=True,authorized_test=True)
    msg=store.commit_message(db,DEVICE,"000000000001-0000000000000001","OUT",synthetic_wav(),authorized_test=True)
    with pytest.raises(PermissionError): queue_outgoing(db,msg["id"],"16505550199",authorized_test=True)
    with pytest.raises(PermissionError): queue_outgoing(db,msg["id"],PHONE,authorized_test=False)

def test_revoke_cancels_pending_but_preserves_messages(env):
    db,s=env; setup_outgoing(db,s)
    process_webhook(db,event(s),s,now=NOW)
    revoke_family(db,PHONE)
    with closing(store.connect(db)) as c:
        assert c.execute("SELECT authorized FROM family_links").fetchone()[0]==0
        assert c.execute("SELECT state FROM wa_jobs").fetchone()[0]=="REJECTED"
        assert c.execute("SELECT state FROM wa_events").fetchone()[0]=="REJECTED"
        assert c.execute("SELECT count(*) FROM voice_messages").fetchone()[0]==1
