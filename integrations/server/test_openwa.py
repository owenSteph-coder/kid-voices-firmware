import base64
from contextlib import closing
import hashlib
import json
from pathlib import Path
import time
import httpx
import pytest
from fastapi.testclient import TestClient
from app import create_app,provision
import openwa_bridge as bridge
import voice_store as store
from voice_audio import synthetic_wav,to_whatsapp,validate_wav,AudioTooLong,_run

DEVICE="kv-000000000001"; LOCAL="000000000001-0000000000000001"
PHONE="447700900123@c.us"; KEY="a"*64; TOKEN="b"*64

@pytest.fixture
def system(tmp_path,monkeypatch):
    config=tmp_path/"mvp.json"
    config.write_text(json.dumps(dict(device=DEVICE,contact=PHONE,authorized_test=True,enabled=True,enabled_at=time.time()-10)))
    secret=tmp_path/"secret.json"; secret.write_text(json.dumps(dict(apiKey=KEY)))
    monkeypatch.setenv("KV_OPENWA_CONFIG",str(config)); monkeypatch.setenv("KV_OPENWA_SECRETS",str(secret))
    path=tmp_path/"messages.sqlite3"; app=create_app(path); provision(path,DEVICE,"c"*64); store.provision_voice(path,DEVICE,TOKEN)
    with TestClient(app,base_url="https://testserver") as client: yield path,client,bridge.settings(with_key=True),config

def rows(path,table):
    with closing(store.connect(path)) as db: return [dict(row) for row in db.execute("SELECT * FROM "+table)]

def upload(client,wav=None,local=LOCAL):
    wav=wav or synthetic_wav()
    return client.post("/api/v1/messages/upload",headers={"Authorization":"Bearer "+TOKEN,"X-Kid-Device":DEVICE,
        "Content-Type":"audio/wav","X-Message-ID":local,"X-Content-SHA256":hashlib.sha256(wav).hexdigest(),
        "X-Authorized-Test":"1"},content=wav)

def message(**fields):
    value=dict(id="false_447700900123@c.us_TESTVOICE",type="ptt",body="",fromMe=False,isGroupMsg=False,self="in",t=time.time(),
               chatId=PHONE,sender={"id":PHONE},chat={"id":PHONE,"isGroup":False,"msgs":["not persisted"]},mimetype="audio/ogg")
    value["from"]=PHONE; value.update(fields); return value

def test_only_new_uploads_queue_once_and_restarts_never_scan_history(system):
    path,client,cfg,_=system
    old=store.commit_message(path,DEVICE,"000000000001-0000000000000002","OUT",synthetic_wav(),authorized_test=True)
    bridge.initialize(path); assert rows(path,"openwa_out")==[]
    reply=upload(client); assert reply.status_code==200
    for _ in range(3): assert upload(client).json()==reply.json()
    assert len(rows(path,"openwa_out"))==1
    assert rows(path,"openwa_out")[0]["message_id"]==reply.json()["id"]!=old["id"]
    bridge.initialize(path); bridge.recover_uncertain(path)
    assert len(rows(path,"openwa_out"))==1 and len(rows(path,"voice_messages"))==2

def test_authorization_and_disabled_or_old_upload_never_forward(system):
    path,client,cfg,config=system
    config.write_text(json.dumps(dict(device=DEVICE,contact=PHONE,authorized_test=False,enabled=True,enabled_at=cfg.enabled_at)))
    assert upload(client).status_code==200 and rows(path,"openwa_out")==[]
    config.unlink(); assert bridge.settings() is None
    assert client.get("/api/v1/messages/inbox").status_code==401
    # A later activation does not scan or queue already stored audio.
    config.write_text(json.dumps(dict(device=DEVICE,contact=PHONE,authorized_test=True,enabled=True,enabled_at=time.time())))
    assert upload(client).status_code==200 and rows(path,"openwa_out")==[]

def test_v5_exact_routes_headers_and_media_payload(system):
    _,_,cfg,_=system; event=message(); observed=[]
    def handler(request):
        assert request.url.host=="127.0.0.1" and request.headers["X-API-Key"]==KEY
        assert "key" not in request.url.query.decode()
        observed.append(request.url.path)
        if request.url.path=="/health": return httpx.Response(200,json=dict(connected=True,session=dict(ready=True)))
        if request.url.path=="/api/contacts/get":
            assert request.method=="GET" and request.url.params["contactId"]==PHONE
            return httpx.Response(200,json=dict(success=True,data={"id":"1234567890123@lid"}))
        if request.url.path=="/api/messages/getAll":
            assert request.method=="GET" and request.url.params["chatId"]==PHONE and request.url.params["includeMe"]=="false"
            return httpx.Response(200,json=dict(success=True,data=[event]))
        body=json.loads(request.content)
        if request.url.path=="/api/messages/sendPtt":
            assert body==dict(to=PHONE,file="data:audio/ogg;base64,T2dnUw==",options={})
            return httpx.Response(200,json=dict(success=True,data={"_serialized":"true_TEST_SENT"}))
        assert request.url.path=="/api/media/decrypt" and body==dict(message=event)
        return httpx.Response(200,json=dict(success=True,data="data:audio/ogg;base64,T2dnUw=="))
    api=bridge.EasyAPI(KEY,transport=httpx.MockTransport(handler))
    assert api.health() and api.aliases(cfg)=={PHONE,"1234567890123@lid"}
    assert api.catch_up(cfg)==[event] and api.send_ptt(PHONE,b"OggS")=="true_TEST_SENT"
    assert api.media(event)==(b"OggS","audio/ogg"); api.close()
    assert len(observed)==5

@pytest.mark.parametrize("change",[
    {"fromMe":True},{"self":"out"},{"isGroupMsg":True},{"type":"audio"},{"type":"chat"},
    {"from":"447700900999@c.us"},{"chatId":"447700900999@c.us"},
    {"chat":{"id":PHONE,"isGroup":True}},{"t":1},{"t":time.time()+1000},{"chat":"bad"},
])
def test_contact_group_loop_history_filters(system,change):
    path,_,cfg,_=system
    assert not bridge.receive(path,cfg,message(**change),{PHONE})
    assert rows(path,"openwa_in")==[]

def test_receive_dedup_lid_and_persistent_conversion(system,monkeypatch):
    path,_,cfg,_=system; event=message(); wav=synthetic_wav()
    assert bridge.receive(path,cfg,event,{PHONE})
    assert not bridge.receive(path,cfg,event,{PHONE})
    assert "not persisted" not in rows(path,"openwa_in")[0]["payload"]
    monkeypatch.setattr(bridge,"from_whatsapp",lambda data,mime:wav)
    class Client:
        def media(self,message): return b"encoded","audio/ogg"
    assert bridge.work_once(path,cfg,Client())=="INCOMING_READY"
    assert bridge.work_once(path,cfg,Client()) is None
    inbox=store.inbox(path,DEVICE)["message"]; assert inbox and inbox["authorized_test"]
    row=store.find(path,DEVICE,inbox["id"]); assert row["wav"]==wav and row["source"]=="openwa"
    assert len(rows(path,"voice_messages"))==1
    # A verified LID alias can receive; an arbitrary LID cannot.
    lid_event=message(id="false_LID_TEST",**{"from":"1234567890123@lid","chatId":"1234567890123@lid"})
    assert not bridge.receive(path,cfg,lid_event,{PHONE})
    assert bridge.receive(path,cfg,lid_event,{PHONE,"1234567890123@lid"})

def test_outgoing_send_once_retains_wav_and_ambiguous_send_not_retried(system,monkeypatch):
    path,client,cfg,_=system; mid=upload(client).json()["id"]
    monkeypatch.setattr(bridge,"to_whatsapp",lambda wav:b"OggS")
    class Client:
        count=0
        def send_ptt(self,contact,data): self.count+=1; return "true_TEST_SENT"
    easy=Client(); assert bridge.work_once(path,cfg,easy)=="OUTGOING_SENT"
    assert bridge.work_once(path,cfg,easy) is None and easy.count==1
    assert store.find(path,DEVICE,mid)["wav"]==synthetic_wav()
    assert client.get(f"/api/v1/messages/{mid}/status",headers={"Authorization":"Bearer "+TOKEN,"X-Kid-Device":DEVICE}).json()["openwa"][0]["state"]=="SENT"
    other=upload(client,local="000000000001-0000000000000002").json()["id"]
    class Unknown:
        def send_ptt(self,*args): raise bridge.EasyError("OPENWA_SEND_OUTCOME_UNKNOWN")
    assert bridge.work_once(path,cfg,Unknown())=="OUTGOING_UNKNOWN_CHECK_CHAT"
    assert bridge.work_once(path,cfg,Unknown()) is None
    assert next(row for row in rows(path,"openwa_out") if row["message_id"]==other)["state"]=="UNKNOWN"

def test_only_known_not_sent_retries_and_reboot_submitting_is_unknown(system,monkeypatch):
    path,client,cfg,_=system; mid=upload(client).json()["id"]
    monkeypatch.setattr(bridge,"to_whatsapp",lambda wav:b"OggS")
    class Offline:
        def send_ptt(self,*args): raise bridge.EasyError("OPENWA_CONNECT",not_sent=True)
    assert bridge.work_once(path,cfg,Offline())=="OUTGOING_RETRY"
    assert rows(path,"openwa_out")[0]["state"]=="PENDING"
    bridge._update(path,"openwa_out","message_id",mid,state="SUBMITTING")
    bridge.recover_uncertain(path)
    assert rows(path,"openwa_out")[0]["state"]=="UNKNOWN"

def test_real_ffmpeg_receive_and_overfive_rejection(system,tmp_path):
    path,_,cfg,_=system; event=message(); encoded=to_whatsapp(synthetic_wav())
    class Client:
        def media(self,message): return encoded,"audio/ogg; codecs=opus"
    assert bridge.receive(path,cfg,event,{PHONE})
    assert bridge.work_once(path,cfg,Client())=="INCOMING_READY"
    row=rows(path,"voice_messages")[0]; assert validate_wav(row["wav"])["samples"]==16000
    out=tmp_path/"six.ogg"
    _run(["-f","lavfi","-i","sine=frequency=440:sample_rate=16000:duration=6","-ac","1","-c:a","libopus",str(out)])
    encoded=out.read_bytes(); event=message(id="false_TOO_LONG")
    assert bridge.receive(path,cfg,event,{PHONE})
    assert bridge.work_once(path,cfg,Client())=="INCOMING_REJECTED"
    assert len(rows(path,"voice_messages"))==1

def test_sse_and_bounds(system):
    _,_,cfg,_=system; event=message()
    lines=["id: 1","event: message.received","data: "+json.dumps(dict(event="message.received",payload=dict(message=event))),"",":keepalive",""]
    assert list(bridge.sse_messages(lines))==[event]
    with pytest.raises(ValueError): list(bridge.sse_messages(["data: "+"x"*(bridge.MAX_EVENT+1)]))

def test_not_ready_reject_and_false_send_are_not_false_success():
    def handler(request): return httpx.Response(503,json={"error":"API not available until the session is truly ready","status":503})
    api=bridge.EasyAPI(KEY,transport=httpx.MockTransport(handler))
    with pytest.raises(bridge.EasyError) as caught: api.send_ptt(PHONE,b"OggS")
    assert caught.value.not_sent
    api.close()
    api=bridge.EasyAPI(KEY,transport=httpx.MockTransport(lambda request:httpx.Response(200,json=dict(success=True,data=False))))
    with pytest.raises(bridge.EasyError) as caught: api.send_ptt(PHONE,b"OggS")
    assert not caught.value.not_sent
    api.close()

def test_send_rejection_diagnostics_keep_status_and_no_private_error_text():
    responses=[
        ({"error":"Not a contact"},"OPENWA_NOT_A_CONTACT_HTTP_500"),
        ({"error":"The current media patch is unavailable in this session."},"OPENWA_MEDIA_PATCH_UNAVAILABLE_HTTP_500"),
        ({"error":"Private phone 447700900123@c.us and data:audio/ogg;base64,SECRET"},"OPENWA_REJECTED_HTTP_500"),
    ]
    for body,expected in responses:
        api=bridge.EasyAPI(KEY,transport=httpx.MockTransport(lambda request:httpx.Response(500,json=body)))
        with pytest.raises(bridge.EasyError) as caught: api.send_ptt(PHONE,b"OggS")
        assert caught.value.code==expected and not caught.value.not_sent
        assert "447700" not in str(caught.value) and "SECRET" not in str(caught.value)
        api.close()

def test_real_v5_lid_voice_requires_sender_and_chat_contact_pn_binding(system):
    path,_,cfg,_=system; lid="123456789012345@lid"
    event=message(**{"from":lid,"chatId":lid,"sender":{"id":PHONE,"lid":lid,"phoneNumber":PHONE},
                     "chat":{"id":lid,"isGroup":False,"contact":{"id":PHONE,"lid":lid}},
                     "duration":"2","mimetype":"audio/ogg; codecs=opus"})
    # Sanitize real production shape: getContact(PN) returned PN only, yet the
    # authorized voice's sender+chat.contact both bind its LID back to that PN.
    assert bridge.receive(path,cfg,event,{PHONE})
    assert not bridge.receive(path,cfg,event,{PHONE})
    for index,field in enumerate(("sender_id","sender_lid","contact_id","contact_lid","chat_id")):
        changed=json.loads(json.dumps(event)); changed["id"]="false_BAD_BINDING_"+str(index)
        if field.startswith("sender_"): changed["sender"][field[7:]]="447700900999@c.us"
        elif field.startswith("contact_"): changed["chat"]["contact"][field[8:]]="447700900999@c.us"
        else: changed["chat"]["id"]="987654321@lid"
        assert not bridge.receive(path,cfg,changed,{PHONE})
    assert len(rows(path,"openwa_in"))==1
