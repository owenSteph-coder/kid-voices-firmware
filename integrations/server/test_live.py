"""Real TCP tests on loopback only, using temporary DB and synthetic credentials."""
from contextlib import contextmanager
import socket
import threading
import time

import httpx
import pytest
import uvicorn
from app import create_app, provision


@contextmanager
def running(path, port=0):
    sock=socket.socket()
    sock.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1)
    sock.bind(("127.0.0.1",port))
    assigned=sock.getsockname()[1]
    server=uvicorn.Server(uvicorn.Config(create_app(path),host="127.0.0.1",port=assigned,
        log_level="error",access_log=False,lifespan="off"))
    thread=threading.Thread(target=lambda:server.run(sockets=[sock]),daemon=True)
    thread.start()
    deadline=time.monotonic()+5
    while not server.started and thread.is_alive() and time.monotonic()<deadline:
        time.sleep(0.01)
    assert server.started
    try:
        yield "http://127.0.0.1:"+str(assigned),assigned
    finally:
        server.should_exit=True
        thread.join(5)
        sock.close()
        assert not thread.is_alive()


def test_tcp_register_heartbeat_unavailable_restart(tmp_path):
    path=tmp_path/"live.sqlite3"
    device="kv-020000000001"; token="a"*64  # explicitly synthetic, local test only
    provision(path,device,token)
    headers={"Authorization":"Bearer "+token}
    body={"device_id":device,"uptime_s":1,"heartbeat_s":30}
    with httpx.Client(trust_env=False,timeout=1) as client:
        with running(path) as (url,port):
            assert client.get(url+"/health").json()["service"]=="kid-voices"
            assert client.post(url+"/api/v1/devices/register",json=dict(body,firmware="wifi-connectivity-v1"),headers=headers).status_code==200
            assert client.post(url+"/api/v1/devices/heartbeat",json=body,headers=headers).json()=={"ok":True,"device_id":device}
            assert client.post(url+"/api/v1/devices/heartbeat",json=body).status_code==401
        with pytest.raises(httpx.TransportError):
            client.get(url+"/health")
        with running(path,port) as (restarted,_):
            assert client.get(restarted+"/health").status_code==200
            assert client.post(restarted+"/api/v1/devices/heartbeat",json=body,headers=headers).status_code==200
