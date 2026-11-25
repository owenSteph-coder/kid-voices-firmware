"""Private SQLite message store: atomic BLOB+metadata commit and per-device scope."""
from contextlib import closing
import hashlib
import re
import secrets
import sqlite3
import time
import uuid
from voice_audio import validate_wav

ID_RE=re.compile(r"[0-9a-f]{32}\Z")
LOCAL_RE=re.compile(r"[0-9a-f]{12}-[0-9a-f]{16}\Z")
DEVICE_RE=re.compile(r"kv-[0-9a-f]{12}\Z")
TOKEN_RE=re.compile(r"[0-9a-f]{64}\Z")
MAX_DEVICE_MESSAGES=100

def connect(path):
    db=sqlite3.connect(path,timeout=3)
    db.row_factory=sqlite3.Row
    db.execute("PRAGMA foreign_keys=ON")
    return db

def initialize(path):
    with closing(connect(path)) as db, db:
        db.executescript("""
        CREATE TABLE IF NOT EXISTS voice_devices(device_id TEXT PRIMARY KEY REFERENCES devices(device_id),
            token_hash BLOB NOT NULL, enabled INTEGER NOT NULL DEFAULT 1);
        CREATE TABLE IF NOT EXISTS voice_messages(
            id TEXT PRIMARY KEY,device_id TEXT NOT NULL REFERENCES devices(device_id),
            local_id TEXT NOT NULL,direction TEXT NOT NULL CHECK(direction IN ('IN','OUT')),
            wav BLOB NOT NULL,sha256 TEXT NOT NULL,bytes INTEGER NOT NULL,samples INTEGER NOT NULL,
            authorized_test INTEGER NOT NULL,created_at REAL NOT NULL,acked_at REAL,ack_local_id TEXT,
            source TEXT NOT NULL DEFAULT 'device', UNIQUE(device_id,local_id,direction));
        CREATE TABLE IF NOT EXISTS family_links(
            phone TEXT PRIMARY KEY,device_id TEXT NOT NULL REFERENCES devices(device_id),
            authorized INTEGER NOT NULL,authorized_test INTEGER NOT NULL,consented_at REAL NOT NULL,last_user_ts INTEGER);
        CREATE TABLE IF NOT EXISTS wa_events(
            event_id TEXT PRIMARY KEY,kind TEXT NOT NULL,phone TEXT,device_id TEXT,media_id TEXT,mime TEXT,
            expected_sha TEXT,state TEXT NOT NULL DEFAULT 'PENDING',attempts INTEGER NOT NULL DEFAULT 0,
            due REAL NOT NULL DEFAULT 0,error TEXT,created_at REAL NOT NULL);
        CREATE TABLE IF NOT EXISTS wa_jobs(
            id TEXT PRIMARY KEY,message_id TEXT NOT NULL,phone TEXT NOT NULL,state TEXT NOT NULL,
            wamid TEXT UNIQUE,media_id TEXT,error TEXT,status_ts INTEGER NOT NULL DEFAULT 0,
            created_at REAL NOT NULL,attempts INTEGER NOT NULL DEFAULT 0,due REAL NOT NULL DEFAULT 0,UNIQUE(message_id,phone));
        """)

def provision_voice(path,device_id,token):
    if not DEVICE_RE.fullmatch(device_id) or not TOKEN_RE.fullmatch(token): raise ValueError("Invalid device/token")
    initialize(path)
    with closing(connect(path)) as db,db:
        if not db.execute("SELECT 1 FROM devices WHERE device_id=?",(device_id,)).fetchone(): raise ValueError("Provision base device first")
        db.execute("INSERT INTO voice_devices(device_id,token_hash) VALUES(?,?) ON CONFLICT(device_id) DO UPDATE SET token_hash=excluded.token_hash,enabled=1",
                   (device_id,hashlib.sha256(token.encode("ascii")).digest()))

def authorized(path,device,token):
    if not DEVICE_RE.fullmatch(device or "") or not TOKEN_RE.fullmatch(token or ""): return False
    with closing(connect(path)) as db:
        row=db.execute("SELECT token_hash FROM voice_devices WHERE device_id=? AND enabled=1",(device,)).fetchone()
    expected=row[0] if row else bytes(32)
    return bool(secrets.compare_digest(expected,hashlib.sha256(token.encode("ascii")).digest()) and row)

def commit_message(path,device,local_id,direction,wav,*,authorized_test,source="device"):
    if not authorized_test: raise PermissionError("Only authorized test audio in this phase")
    if not DEVICE_RE.fullmatch(device) or direction not in ("IN","OUT"): raise ValueError("Invalid identity")
    if direction=="OUT" and (not LOCAL_RE.fullmatch(local_id) or not local_id.startswith(device[3:]+"-") or int(local_id[13:],16)==0):
        raise ValueError("Source message does not belong to device")
    if not 1<=len(local_id)<=256: raise ValueError("Invalid source ID")
    info=validate_wav(wav)
    with closing(connect(path)) as db,db:
        db.execute("BEGIN IMMEDIATE")
        old=db.execute("SELECT * FROM voice_messages WHERE device_id=? AND local_id=? AND direction=?",(device,local_id,direction)).fetchone()
        if old:
            if old["sha256"]!=info["sha256"]: raise FileExistsError("ID exists with different content")
            return receipt(old)
        if db.execute("SELECT count(*) FROM voice_messages WHERE device_id=?",(device,)).fetchone()[0]>=MAX_DEVICE_MESSAGES:
            raise OverflowError("Server message quota reached; no eviction")
        mid=uuid.uuid4().hex
        db.execute("INSERT INTO voice_messages(id,device_id,local_id,direction,wav,sha256,bytes,samples,authorized_test,created_at,source) VALUES(?,?,?,?,?,?,?,?,?,?,?)",
            (mid,device,local_id,direction,wav,info["sha256"],info["bytes"],info["samples"],1,time.time(),source))
        return dict(ok=True,id=mid,sha256=info["sha256"],bytes=info["bytes"],state="received")

def receipt(row): return dict(ok=True,id=row["id"],sha256=row["sha256"],bytes=row["bytes"],state="received")

def find(path,device,mid):
    if not ID_RE.fullmatch(mid): return None
    with closing(connect(path)) as db:
        return db.execute("SELECT * FROM voice_messages WHERE id=? AND device_id=?",(mid,device)).fetchone()

def inbox(path,device):
    with closing(connect(path)) as db:
        row=db.execute("SELECT id,sha256,bytes,samples FROM voice_messages WHERE device_id=? AND direction='IN' AND acked_at IS NULL AND authorized_test=1 ORDER BY created_at,id LIMIT 1",(device,)).fetchone()
    return dict(ok=True,message=dict(row,authorized_test=True) if row else None)

def ack(path,device,mid,sha256,local_id):
    if not LOCAL_RE.fullmatch(local_id) or not local_id.startswith(device[3:]+"-") or int(local_id[13:],16)==0: raise ValueError("Invalid local ID")
    with closing(connect(path)) as db,db:
        db.execute("BEGIN IMMEDIATE")
        row=db.execute("SELECT * FROM voice_messages WHERE id=? AND device_id=? AND direction='IN'",(mid,device)).fetchone()
        if not row: raise LookupError("Not found")
        if row["sha256"]!=sha256 or (row["acked_at"] and row["ack_local_id"]!=local_id): raise FileExistsError("ACK mismatch")
        db.execute("UPDATE voice_messages SET acked_at=COALESCE(acked_at,?),ack_local_id=? WHERE id=?",(time.time(),local_id,mid))
    return dict(ok=True,id=mid,state="acknowledged")
