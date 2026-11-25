"""Persistent local OpenWA worker; no public listener or Meta account required."""
import threading
import time
import sqlite3
from pathlib import Path
import httpx
from app import database_path,initialize
import voice_store
import openwa_bridge as bridge

def main():
    cfg=bridge.settings(with_key=True)
    if cfg is None:
        print("OpenWA bridge disabled: configure one authorized test contact locally.",flush=True)
        return
    path=database_path(); initialize(path); voice_store.initialize(path); bridge.initialize(path)
    lock=Path(path).with_suffix(".openwa.worker.lock").open("a+b")
    lock.seek(0); lock.write(b"0"); lock.flush(); lock.seek(0)
    if __import__("sys").platform=="win32":
        import msvcrt
        msvcrt.locking(lock.fileno(),msvcrt.LK_NBLCK,1)
    else:
        import fcntl
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
    bridge.recover_uncertain(path)
    stop=threading.Event(); aliases={cfg.contact}; alias_lock=threading.Lock()
    def events():
        while not stop.is_set():
            try:
                with httpx.Client(headers={"X-API-Key":cfg.api_key},timeout=httpx.Timeout(40,connect=5),trust_env=False,follow_redirects=False) as http:
                    with http.stream("GET","http://127.0.0.1:8080/api/events",params={"topics":"message.received"}) as response:
                        response.raise_for_status()
                        for message in bridge.sse_messages(response.iter_lines()):
                            if stop.is_set(): break
                            with alias_lock: allowed=set(aliases)
                            if bridge.receive(path,cfg,message,allowed): print("OPENWA incoming test voice queued",flush=True)
            except (httpx.HTTPError,ValueError,OverflowError,sqlite3.Error):
                if not stop.is_set(): stop.wait(2)
    thread=threading.Thread(target=events,name="openwa-events",daemon=True); thread.start()
    client=bridge.EasyAPI(cfg.api_key); next_catch=0; next_alias=0
    print("OPENWA worker ready; one authorized test contact, no historical upload scan",flush=True)
    try:
        while True:
            try:
                active=bridge.settings()
                if active is None or (active.device,active.contact,active.enabled_at)!=(cfg.device,cfg.contact,cfg.enabled_at):
                    print("OPENWA configuration changed/disabled; restart after local authorization",flush=True)
                    break
                if not client.health(): time.sleep(2); continue
                now=time.monotonic()
                if now>=next_alias:
                    next_alias=now+60
                    try:
                        resolved=client.aliases(cfg)
                        with alias_lock: aliases=resolved
                    except bridge.EasyError: pass
                if now>=next_catch:
                    next_catch=now+30
                    try:
                        with alias_lock: allowed=set(aliases)
                        for message in client.catch_up(cfg): bridge.receive(path,cfg,message,allowed)
                    except (bridge.EasyError,OverflowError): pass
                result=bridge.work_once(path,cfg,client)
                if result: print("OPENWA "+result,flush=True)
            except (bridge.EasyError,httpx.HTTPError,ValueError,OverflowError,sqlite3.Error):
                # Never log requests/exception repr: they can contain session/media data.
                print("OPENWA waiting for local session/media; messages retained",flush=True)
            time.sleep(1)
    except KeyboardInterrupt: pass
    finally:
        stop.set(); client.close(); lock.close()

if __name__=="__main__": main()
