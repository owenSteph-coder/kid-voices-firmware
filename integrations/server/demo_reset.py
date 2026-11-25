"""Explicit local demo cleanup. Stop bridge/ESP transfers before invoking it."""
import argparse
from contextlib import closing
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import time
from app import database_path
import voice_store as store
from openwa_bridge import ROOT,DIRECT_RE

TABLES=("voice_messages","openwa_out","openwa_in","wa_jobs","wa_events")

def sha256(path):
    digest=hashlib.sha256()
    with Path(path).open("rb") as source:
        for block in iter(lambda:source.read(1024*1024),b""): digest.update(block)
    return digest.hexdigest()

def reset_device(path,device,backup_directory,*,confirmed=False,config_path=None,epoch=None):
    if not confirmed: raise PermissionError("Explicit --confirmed-only required")
    if not store.DEVICE_RE.fullmatch(device): raise ValueError("Invalid device")
    path=Path(path); backup_directory=Path(backup_directory)
    if not path.is_file() or not backup_directory.is_dir(): raise ValueError("Existing database and phase backup directory required")
    config=None
    if epoch is not None:
        if isinstance(epoch,bool) or not isinstance(epoch,(float,int)) or not 0<epoch<=time.time()+300: raise ValueError("Invalid reset epoch")
        if config_path is None: raise ValueError("Config required for epoch update")
        config_path=Path(config_path); config=json.loads(config_path.read_text(encoding="utf-8-sig"))
        if config.get("device")!=device or not DIRECT_RE.fullmatch(config.get("contact","")): raise ValueError("Config identity mismatch")
        if epoch<=config.get("enabled_at",0): raise ValueError("Reset epoch must advance")
    backup=backup_directory/"server_before_demo_reset.sqlite3"
    if backup.exists(): raise FileExistsError("Preserve existing database snapshot; do not overwrite")
    with closing(sqlite3.connect(path.as_uri()+"?mode=ro",uri=True)) as source,closing(sqlite3.connect(backup)) as copy:
        source.backup(copy)
        if copy.execute("PRAGMA integrity_check").fetchone()[0]!="ok": raise ValueError("Snapshot integrity failed")
    first_hash=sha256(backup)
    if sha256(backup)!=first_hash: raise ValueError("Snapshot read comparison failed")
    if config is not None:
        config_backup=backup_directory/"openwa_config_before_demo_reset.json"
        with config_backup.open("xb") as out: out.write(config_path.read_bytes())
    with closing(store.connect(path)) as db:
        try:
            db.execute("BEGIN IMMEDIATE")
            if db.execute("PRAGMA integrity_check").fetchone()[0]!="ok": raise ValueError("Live integrity failed")
            before={table:db.execute("SELECT * FROM "+table+" ORDER BY 1").fetchall() for table in ("devices","voice_devices","family_links")}
            if not db.execute("SELECT 1 FROM devices WHERE device_id=?",(device,)).fetchone(): raise ValueError("Unknown configured device")
            removed={}
            removed["wa_jobs"]=db.execute("DELETE FROM wa_jobs WHERE message_id IN (SELECT id FROM voice_messages WHERE device_id=?) OR phone IN (SELECT phone FROM family_links WHERE device_id=?)",(device,device)).rowcount
            for table in ("openwa_out","openwa_in","wa_events","voice_messages"):
                removed[table]=db.execute("DELETE FROM "+table+" WHERE device_id=?",(device,)).rowcount
            after={table:db.execute("SELECT * FROM "+table+" ORDER BY 1").fetchall() for table in before}
            if before!=after: raise ValueError("Protected credentials/configuration changed")
            remaining={table:db.execute("SELECT count(*) FROM "+table+" WHERE device_id=?",(device,)).fetchone()[0] for table in ("voice_messages","openwa_out","openwa_in","wa_events")}
            remaining["wa_jobs"]=db.execute("SELECT count(*) FROM wa_jobs WHERE message_id IN (SELECT id FROM voice_messages WHERE device_id=?) OR phone IN (SELECT phone FROM family_links WHERE device_id=?)",(device,device)).fetchone()[0]
            if any(remaining.values()): raise ValueError("Device queues not empty")
            db.commit()
        except BaseException:
            db.rollback(); raise
    if config is not None:
        config["enabled_at"]=float(epoch)
        temp=config_path.with_name(config_path.name+".reset.tmp")
        with temp.open("x",encoding="utf-8") as out:
            json.dump(config,out,indent=2); out.write("\n"); out.flush(); os.fsync(out.fileno())
        os.replace(temp,config_path)
    inbox=store.inbox(path,device)
    if inbox!={"ok":True,"message":None}: raise ValueError("Inbox not empty")
    with closing(store.connect(path)) as db:
        if db.execute("PRAGMA integrity_check").fetchone()[0]!="ok": raise ValueError("Post-reset integrity failed")
    result=dict(status="PASS",removed=removed,remaining=remaining,inbox_empty=True,protected_tables_unchanged=True,
                backup=str(backup),backup_sha256=first_hash,backup_integrity="ok",epoch_updated=config is not None,
                reset_epoch=float(epoch) if epoch is not None else None)
    (backup_directory/"server_demo_reset_result.json").write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
    return result

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--confirmed-only",action="store_true",required=True)
    parser.add_argument("--backup-directory",type=Path,required=True)
    parser.add_argument("--config",type=Path,default=ROOT/"openwa/private/mvp.json")
    parser.add_argument("--epoch",type=float,help="Optional new catch-up lower bound; otherwise ROOT must advance it before restarting the worker")
    args=parser.parse_args()
    try:
        config=json.loads(args.config.read_text(encoding="utf-8-sig"))
        result=reset_device(database_path(),config["device"],args.backup_directory,confirmed=args.confirmed_only,config_path=args.config,epoch=args.epoch)
        print(json.dumps(result,indent=2))
    except Exception as error:
        # Never echo connection/config values, phone numbers, keys or raw SQL.
        print("Demo reset stopped:",type(error).__name__)
        raise SystemExit(1)

if __name__=="__main__": main()
