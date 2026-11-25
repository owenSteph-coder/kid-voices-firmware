"""LAN-only prototype registry. Never accepts audio or stores raw device tokens."""
from contextlib import closing
import hashlib
import os
from pathlib import Path
import re
import secrets
import sqlite3
import time

from fastapi import Depends, FastAPI, HTTPException
from fastapi.exceptions import RequestValidationError
from fastapi.responses import JSONResponse
from fastapi.security import HTTPAuthorizationCredentials, HTTPBearer
from pydantic import BaseModel, ConfigDict, Field

DEVICE_RE = re.compile(r"kv-[0-9a-f]{12}\Z")
TOKEN_RE = re.compile(r"[0-9a-f]{64}\Z")


def database_path():
    return Path(os.environ.get("KV_SERVER_DB", Path(__file__).parent / "data/devices.sqlite3"))


def initialize(path):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with closing(sqlite3.connect(path, timeout=2)) as db:
        db.execute("PRAGMA journal_mode=WAL")
        db.execute("""CREATE TABLE IF NOT EXISTS devices (
            device_id TEXT PRIMARY KEY, token_hash BLOB NOT NULL,
            registered_at REAL, last_seen REAL, firmware TEXT,
            uptime_s INTEGER NOT NULL DEFAULT 0, heartbeat_s INTEGER NOT NULL DEFAULT 30,
            registrations INTEGER NOT NULL DEFAULT 0, heartbeats INTEGER NOT NULL DEFAULT 0)""")
        db.commit()


def provision(path, device_id, token):
    """Local administrator action, not a remotely callable provisioning route."""
    if not DEVICE_RE.fullmatch(device_id) or not TOKEN_RE.fullmatch(token):
        raise ValueError("Expected device kv-12lowerhex and token 64lowerhex")
    initialize(path)
    digest = hashlib.sha256(token.encode("ascii")).digest()
    with closing(sqlite3.connect(path, timeout=2)) as db:
        with db:
            db.execute("""INSERT INTO devices(device_id,token_hash) VALUES(?,?)
                ON CONFLICT(device_id) DO UPDATE SET token_hash=excluded.token_hash""", (device_id, digest))


def devices(path):
    initialize(path)
    with closing(sqlite3.connect(path, timeout=2)) as db:
        db.row_factory = sqlite3.Row
        rows = db.execute("""SELECT device_id,registered_at,last_seen,firmware,uptime_s,
            heartbeat_s,registrations,heartbeats FROM devices ORDER BY device_id""").fetchall()
    return [dict(row, connected=bool(row["last_seen"] and time.time()-row["last_seen"] <= max(90, 3*row["heartbeat_s"]))) for row in rows]


class Heartbeat(BaseModel):
    model_config = ConfigDict(extra="forbid", str_max_length=64)
    device_id: str = Field(pattern=r"^kv-[0-9a-f]{12}$", min_length=15, max_length=15)
    uptime_s: int = Field(ge=0, le=2**63-1, strict=True)
    heartbeat_s: int = Field(default=30, ge=10, le=3600, strict=True)


class Registration(Heartbeat):
    firmware: str = Field(pattern=r"^[A-Za-z0-9._-]+$", min_length=1, max_length=40)


class SmallBody:
    def __init__(self, app):
        self.app = app

    async def __call__(self, scope, receive, send):
        if scope["type"] != "http" or scope["method"] != "POST" or scope.get("path")=="/api/v1/messages/upload":
            return await self.app(scope, receive, send)
        data = bytearray()
        while True:
            message = await receive()
            if message["type"] == "http.disconnect":
                return
            block = message.get("body", b"")
            if len(data) + len(block) > 1024:
                return await JSONResponse({"detail": "Body too large"}, status_code=413)(scope, receive, send)
            data.extend(block)
            if not message.get("more_body", False):
                break
        sent = False

        async def replay():
            nonlocal sent
            if sent:
                return {"type": "http.disconnect"}
            sent = True
            return {"type": "http.request", "body": bytes(data), "more_body": False}

        return await self.app(scope, replay, send)


def create_app(path=None):
    path = Path(path) if path is not None else database_path()
    initialize(path)
    import voice_store
    from voice_api import router
    voice_store.initialize(path)
    import openwa_bridge
    openwa_bridge.initialize(path)
    api = FastAPI(title="Kid Voices LAN prototype", docs_url=None, redoc_url=None, openapi_url=None)
    api.add_middleware(SmallBody)
    bearer = HTTPBearer(auto_error=False)

    @api.exception_handler(RequestValidationError)
    async def invalid_request(request, exc):
        # Do not echo input values, unexpected token fields or personal data.
        return JSONResponse({"detail": "Invalid request"}, status_code=422)

    def authorized(device_id, credentials):
        if not credentials or credentials.scheme.lower() != "bearer" or not TOKEN_RE.fullmatch(credentials.credentials):
            raise HTTPException(401, "Unauthorized", headers={"WWW-Authenticate": "Bearer"})
        with closing(sqlite3.connect(path, timeout=2)) as db:
            row = db.execute("SELECT token_hash,registered_at FROM devices WHERE device_id=?", (device_id,)).fetchone()
        actual = hashlib.sha256(credentials.credentials.encode("ascii")).digest()
        expected = row[0] if row else b"\0"*32
        if not secrets.compare_digest(actual, expected) or row is None:
            raise HTTPException(401, "Unauthorized", headers={"WWW-Authenticate": "Bearer"})
        return row

    @api.get("/health")
    def health():
        return {"ok": True, "service": "kid-voices", "protocol": 1}

    @api.post("/api/v1/devices/register")
    def register(body: Registration, credentials: HTTPAuthorizationCredentials | None = Depends(bearer)):
        authorized(body.device_id, credentials)
        now = time.time()
        with closing(sqlite3.connect(path, timeout=2)) as db:
            with db:
                db.execute("""UPDATE devices SET registered_at=COALESCE(registered_at,?),last_seen=?,
                    firmware=?,uptime_s=?,heartbeat_s=?,registrations=registrations+1 WHERE device_id=?""",
                    (now, now, body.firmware, body.uptime_s, body.heartbeat_s, body.device_id))
        return {"ok": True, "device_id": body.device_id}

    @api.post("/api/v1/devices/heartbeat")
    def heartbeat(body: Heartbeat, credentials: HTTPAuthorizationCredentials | None = Depends(bearer)):
        row = authorized(body.device_id, credentials)
        if row[1] is None:
            raise HTTPException(409, "Register first")
        with closing(sqlite3.connect(path, timeout=2)) as db:
            with db:
                db.execute("""UPDATE devices SET last_seen=?,uptime_s=?,heartbeat_s=?,heartbeats=heartbeats+1
                    WHERE device_id=?""", (time.time(), body.uptime_s, body.heartbeat_s, body.device_id))
        return {"ok": True, "device_id": body.device_id}

    api.include_router(router(path))
    return api
