import hashlib
import json
import ssl
import threading
import socket
import time
from contextlib import closing
from concurrent.futures import ThreadPoolExecutor
import pytest
import httpx
import uvicorn
from fastapi.testclient import TestClient
from app import create_app,provision
import voice_store as store
from voice_audio import synthetic_wav,validate_wav,to_whatsapp,from_whatsapp,AudioError,AudioTooLong,MAX_MEDIA
from prepare_tls import prepare

A="kv-000000000001"; B="kv-000000000002"
TOKEN="b"*64; OTHER="c"*64
LOCAL="000000000001-0000000000000001"

@pytest.fixture
def system(tmp_path):
    path=tmp_path/"devices.sqlite3"; app=create_app(path)
    provision(path,A,"a"*64); provision(path,B,"a"*64)
    store.provision_voice(path,A,TOKEN); store.provision_voice(path,B,OTHER)
    with TestClient(app,base_url="https://testserver") as client:
        yield path,client

def headers(wav=None,local=LOCAL,device=A,token=TOKEN):
    h={"Authorization":"Bearer "+token,"X-Kid-Device":device}
    if wav is not None: h.update({"Content-Type":"audio/wav","Content-Length":str(len(wav)),"X-Content-SHA256":hashlib.sha256(wav).hexdigest(),"X-Message-ID":local,"X-Authorized-Test":"1"})
    return h

def test_upload_download_integrity_and_status(system):
    path,c=system; wav=synthetic_wav()
    h=headers(wav); reply=c.post("/api/v1/messages/upload",headers=h,content=wav)
    assert reply.status_code==200
    mid=reply.json()["id"]; assert reply.json()["sha256"]==hashlib.sha256(wav).hexdigest()
    assert c.get(f"/api/v1/messages/{mid}/audio",headers=headers()).content==wav
    assert c.get(f"/api/v1/messages/{mid}/status",headers=headers()).json()["direction"]=="OUT"
    assert c.get("/api/v1/messages/inbox",headers=headers()).json()==dict(ok=True,message=None)
    with closing(store.connect(path)) as db: assert db.execute("PRAGMA integrity_check").fetchone()[0]=="ok"

def test_duplicate_retry_and_id_conflict(system):
    path,c=system; wav=synthetic_wav()
    first=c.post("/api/v1/messages/upload",headers=headers(wav),content=wav).json()
    for _ in range(4): assert c.post("/api/v1/messages/upload",headers=headers(wav),content=wav).json()==first
    changed=synthetic_wav(peak=4096)
    assert c.post("/api/v1/messages/upload",headers=headers(changed),content=changed).status_code==409
    with closing(store.connect(path)) as db: assert db.execute("SELECT count(*) FROM voice_messages").fetchone()[0]==1

def test_concurrent_duplicate_commit(system):
    path,_=system; wav=synthetic_wav()
    def commit(_): return store.commit_message(path,A,LOCAL,"OUT",wav,authorized_test=True)["id"]
    with ThreadPoolExecutor(max_workers=8) as pool: ids=list(pool.map(commit,range(24)))
    assert len(set(ids))==1

@pytest.mark.parametrize("route",["inbox","0"*32+"/audio","0"*32+"/status"])
def test_authentication_every_get(system,route):
    _,c=system
    for bad in ({},headers(device=A,token=OTHER),headers(device=B,token=TOKEN),headers(device=A,token="a"*64)):
        assert c.get("/api/v1/messages/"+route,headers=bad).status_code==401

@pytest.mark.parametrize("route",["upload","0"*32+"/ack"])
def test_authentication_every_post(system,route):
    _,c=system
    assert c.post("/api/v1/messages/"+route,json={},headers=headers(token=OTHER)).status_code==401

def test_private_http_cannot_transfer_audio(system):
    _,c=system; wav=synthetic_wav()
    assert c.post("http://testserver/api/v1/messages/upload",headers=headers(wav),content=wav).status_code==426
    assert c.get("http://testserver/api/v1/messages/inbox",headers=headers()).status_code==426

@pytest.mark.parametrize("mutation,expected",[("test",403),("hash",400),("truncated",400),("excess",413),("mime",415),("foreign_id",422),("pcm",422)])
def test_invalid_uploads_do_not_commit(system,mutation,expected):
    path,c=system; wav=synthetic_wav(); h=headers(wav); body=wav
    if mutation=="test": h.pop("X-Authorized-Test")
    if mutation=="hash": h["X-Content-SHA256"]="0"*64
    if mutation=="truncated": body=wav[:-2]
    if mutation=="excess": body=wav+b"xx"
    if mutation=="mime": h["Content-Type"]="application/octet-stream"
    if mutation=="foreign_id": h["X-Message-ID"]="000000000002-0000000000000001"
    if mutation=="pcm": body=wav[:44]+b"\xff\x7f"+wav[46:]; h["X-Content-SHA256"]=hashlib.sha256(body).hexdigest()
    assert c.post("/api/v1/messages/upload",headers=h,content=body).status_code==expected
    with closing(store.connect(path)) as db: assert db.execute("SELECT count(*) FROM voice_messages").fetchone()[0]==0

def test_inbox_ack_duplicates_cross_device_and_recovery(system):
    path,c=system; wav=synthetic_wav()
    incoming=store.commit_message(path,A,"approved-test","IN",wav,authorized_test=True)
    assert store.commit_message(path,A,"approved-test","IN",wav,authorized_test=True)==incoming
    mid=incoming["id"]; item=c.get("/api/v1/messages/inbox",headers=headers()).json()["message"]
    assert item["id"]==mid and item["authorized_test"]
    assert c.get(f"/api/v1/messages/{mid}/audio",headers=headers(device=B,token=OTHER)).status_code==404
    assert c.get(f"/api/v1/messages/{mid}/status",headers=headers(device=B,token=OTHER)).status_code==404
    ack=dict(sha256=item["sha256"],local_id=LOCAL)
    assert c.post(f"/api/v1/messages/{mid}/ack",headers=headers(device=B,token=OTHER),json=ack).status_code==422
    # A half download is not an ACK; it remains pending after app/database restart.
    assert c.get(f"/api/v1/messages/{mid}/audio",headers=headers()).content[:1000]==wav[:1000]
    with TestClient(create_app(path),base_url="https://testserver") as rebooted:
        assert rebooted.get("/api/v1/messages/inbox",headers=headers()).json()["message"]["id"]==mid
    assert c.post(f"/api/v1/messages/{mid}/ack",headers=headers(),json=dict(ack,sha256="0"*64)).status_code==409
    for _ in range(2): assert c.post(f"/api/v1/messages/{mid}/ack",headers=headers(),json=ack).status_code==200
    assert c.get("/api/v1/messages/inbox",headers=headers()).json()["message"] is None
    assert c.get(f"/api/v1/messages/{mid}/audio",headers=headers()).content==wav
    assert c.post(f"/api/v1/messages/{mid}/ack",headers=headers(),json=dict(ack,local_id=LOCAL[:-1]+"2")).status_code==409

def test_quota_no_eviction(system,monkeypatch):
    path,c=system; monkeypatch.setattr(store,"MAX_DEVICE_MESSAGES",2); wav=synthetic_wav()
    for n in (1,2):
        local=f"000000000001-{n:016x}"
        assert c.post("/api/v1/messages/upload",headers=headers(wav,local=local),content=wav).status_code==200
    assert c.post("/api/v1/messages/upload",headers=headers(wav,local="000000000001-0000000000000003"),content=wav).status_code==507
    with closing(store.connect(path)) as db: assert db.execute("SELECT count(*) FROM voice_messages").fetchone()[0]==2

def test_actual_ffmpeg_ogg_opus_round_trip():
    original=synthetic_wav(); encoded=to_whatsapp(original)
    assert encoded[:4]==b"OggS" and b"OpusHead" in encoded[:256]
    decoded=from_whatsapp(encoded,"audio/ogg; codecs=opus")
    info=validate_wav(decoded); assert info["samples"]==16000 and info["peak"]<=16384

def test_actual_ffmpeg_rejects_over_five_seconds(tmp_path):
    from voice_audio import _run
    long=tmp_path/"long.ogg"
    _run(["-f","lavfi","-i","sine=frequency=440:sample_rate=16000:duration=6","-ac","1","-c:a","libopus","-f","ogg",str(long)])
    with pytest.raises(AudioTooLong): from_whatsapp(long.read_bytes(),"audio/ogg")

@pytest.mark.parametrize("data,mime",[(b"bad","audio/ogg"),(b"#EXTM3U\nhttp://127.0.0.1/private","audio/mpeg"),(b"OggS"*20,"audio/ogg"),(b"x","audio/webm")])
def test_invalid_conversions(data,mime):
    with pytest.raises(AudioError): from_whatsapp(data,mime)

def test_media_input_bound_before_decoder():
    with pytest.raises(AudioError): from_whatsapp(b"x"*(MAX_MEDIA+1),"audio/ogg")

def test_real_tls_upload_download_restart_and_certificate_rejection(tmp_path):
    path=tmp_path/"db.sqlite3"; app=create_app(path); provision(path,A,"a"*64); store.provision_voice(path,A,TOKEN)
    tls=tmp_path/"tls"; public=tmp_path/"ca.pem"; prepare(tls,"127.0.0.1",public)
    def start():
        sock=socket.socket(); sock.bind(("127.0.0.1",0)); port=sock.getsockname()[1]
        srv=uvicorn.Server(uvicorn.Config(app,log_level="critical",access_log=False,ssl_keyfile=str(tls/"server.key.pem"),ssl_certfile=str(tls/"server.crt.pem"),proxy_headers=False))
        thread=threading.Thread(target=srv.run,kwargs={"sockets":[sock]},daemon=True); thread.start()
        for _ in range(100):
            if srv.started: return srv,thread,port
            time.sleep(.01)
        raise AssertionError("TLS server not ready")
    srv,thread,port=start(); wav=synthetic_wav(); context=ssl.create_default_context(cafile=str(public))
    try:
        with httpx.Client(verify=context,trust_env=False) as c:
            base=f"https://127.0.0.1:{port}"
            first=c.post(base+"/api/v1/messages/upload",headers=headers(wav),content=(wav[i:i+1024] for i in range(0,len(wav),1024)))
            assert first.status_code==200
            mid=first.json()["id"]
            assert c.get(base+f"/api/v1/messages/{mid}/audio",headers=headers()).content==wav
        # A real TLS connection interrupted mid-body must not publish a message.
        truncated_local="000000000001-0000000000000002"
        with socket.create_connection(("127.0.0.1",port),timeout=3) as raw:
            with context.wrap_socket(raw,server_hostname="127.0.0.1") as tls_socket:
                h=headers(wav,local=truncated_local)
                request=("POST /api/v1/messages/upload HTTP/1.1\r\nHost: localhost\r\n"+
                    "".join(f"{k}: {v}\r\n" for k,v in h.items())+"Connection: close\r\n\r\n").encode()
                tls_socket.sendall(request+wav[:1024])
        time.sleep(.05)
        with closing(store.connect(path)) as check:
            assert check.execute("SELECT count(*) FROM voice_messages WHERE local_id=?",(truncated_local,)).fetchone()[0]==0
        with socket.create_connection(("127.0.0.1",port),timeout=3) as raw:
            with pytest.raises(ssl.SSLCertVerificationError): context.wrap_socket(raw,server_hostname="wrong.invalid")
        with pytest.raises(httpx.ConnectError): httpx.get(base+"/health",trust_env=False)
    finally: srv.should_exit=True; thread.join(5); assert not thread.is_alive()
    srv,thread,port=start()
    try:
        with httpx.Client(verify=context,trust_env=False) as c:
            again=c.post(f"https://127.0.0.1:{port}/api/v1/messages/upload",headers=headers(wav),content=wav)
            assert again.status_code==200 and again.json()["id"]==mid
    finally: srv.should_exit=True; thread.join(5); assert not thread.is_alive()
