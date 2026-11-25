"""Only synthetic identities/tokens and temporary databases, never real credentials."""
import hashlib
import sqlite3
from fastapi.testclient import TestClient
import pytest
from app import create_app, provision, devices
from run_server import allowed_host

DEVICE="kv-020000000001"
TOKEN="a"*64  # SYNTHETIC TEST TOKEN, never provisioned on a real device
HEADERS={"Authorization": "Bearer "+TOKEN}
PAYLOAD={"device_id":DEVICE,"uptime_s":10,"heartbeat_s":30}


@pytest.fixture
def setup(tmp_path):
    path=tmp_path/"test.sqlite3"
    provision(path,DEVICE,TOKEN)
    return path,TestClient(create_app(path))


def test_health(setup):
    _,client=setup
    assert client.get("/health").json()=={"ok":True,"service":"kid-voices","protocol":1}


def test_registration_heartbeat_restart(setup):
    path,client=setup
    assert client.post("/api/v1/devices/heartbeat",json=PAYLOAD,headers=HEADERS).status_code==409
    for _ in range(2):
        result=client.post("/api/v1/devices/register",json=dict(PAYLOAD,firmware="wifi-connectivity-v1"),headers=HEADERS)
        assert result.status_code==200 and result.json()=={"ok":True,"device_id":DEVICE}
    result=client.post("/api/v1/devices/heartbeat",json=PAYLOAD,headers=HEADERS)
    assert result.status_code==200
    records=devices(path)
    assert len(records)==1 and records[0]["registrations"]==2 and records[0]["heartbeats"]==1 and records[0]["connected"]
    assert "token_hash" not in records[0]
    with TestClient(create_app(path)) as restarted:
        assert restarted.post("/api/v1/devices/heartbeat",json=PAYLOAD,headers=HEADERS).status_code==200
    with sqlite3.connect(path) as db:
        digest=db.execute("SELECT token_hash FROM devices").fetchone()[0]
    assert digest==hashlib.sha256(TOKEN.encode()).digest() and TOKEN.encode() not in path.read_bytes()


@pytest.mark.parametrize("headers",[{}, {"Authorization":"Bearer "+"b"*64}, {"Authorization":"Basic test"}])
def test_bad_token(setup,headers):
    _,client=setup
    for endpoint in ("register","heartbeat"):
        data=dict(PAYLOAD,firmware="wifi-connectivity-v1") if endpoint=="register" else PAYLOAD
        response=client.post("/api/v1/devices/"+endpoint,json=data,headers=headers)
        assert response.status_code==401 and TOKEN not in response.text


@pytest.mark.parametrize("changes",[{"device_id":"../other"},{"uptime_s":-1},{"uptime_s":"1"},
    {"heartbeat_s":9},{"heartbeat_s":3601},{"password":"synthetic-secret"}])
def test_invalid_body_not_echoed(setup,changes):
    _,client=setup
    response=client.post("/api/v1/devices/heartbeat",json=dict(PAYLOAD,**changes),headers=HEADERS)
    assert response.status_code==422 and response.json()=={"detail":"Invalid request"}


def test_large_body_and_no_audio_route(setup):
    _,client=setup
    assert client.post("/api/v1/devices/register",content=b"x"*1025).status_code==413
    assert client.post("/api/v1/messages",content=b"RIFF").status_code==404
    assert client.get("/docs").status_code==404


def test_token_bound_to_device(setup):
    path,client=setup
    other="kv-020000000002"
    provision(path,other,"b"*64)
    response=client.post("/api/v1/devices/register",json=dict(PAYLOAD,device_id=other,firmware="wifi-connectivity-v1"),headers=HEADERS)
    assert response.status_code==401


@pytest.mark.parametrize("host,ok",[("127.0.0.1",True),("192.168.1.2",True),("10.1.1.1",True),
    ("172.16.1.1",True),("0.0.0.0",False),("8.8.8.8",False),("::",False),("172.32.1.1",False)])
def test_no_public_bind(host,ok):
    assert allowed_host(host)==ok
