"""One durable worker for official API jobs; lock prevents concurrent send loops."""
import argparse
from pathlib import Path
import time
from app import database_path,initialize
import voice_store
from whatsapp import GraphClient,settings_from_env,work_once

def load_env(path):
    if path is None: return
    import os
    for line in Path(path).read_text(encoding="utf-8-sig").splitlines():
        if not line.strip() or line.lstrip().startswith("#"): continue
        key,sep,value=line.partition("=")
        if not sep or not key.startswith("WHATSAPP_"): raise ValueError("Only WHATSAPP_ keys allowed; no shell evaluation")
        os.environ.setdefault(key.strip(),value.strip().strip('"').strip("'"))

if __name__=="__main__":
    parser=argparse.ArgumentParser(); parser.add_argument("--once",action="store_true"); parser.add_argument("--env-file")
    args=parser.parse_args(); load_env(args.env_file)
    path=database_path(); initialize(path); voice_store.initialize(path)
    lock_path=Path(path).with_suffix(".worker.lock")
    lock=lock_path.open("a+b"); lock.seek(0); lock.write(b"0"); lock.flush(); lock.seek(0)
    if __import__("sys").platform=="win32":
        import msvcrt
        msvcrt.locking(lock.fileno(),msvcrt.LK_NBLCK,1)
    else:
        import fcntl
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
    client=GraphClient(settings_from_env())
    try:
        while True:
            result=work_once(path,client)
            if args.once or result["disabled"]: print("WhatsApp worker disabled" if result["disabled"] else "Worker iteration complete"); break
            time.sleep(2)
    finally: client.close(); lock.close()
