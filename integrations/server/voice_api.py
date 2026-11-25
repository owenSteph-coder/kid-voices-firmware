"""Authenticated HTTPS-only voice routes; absent from the public webhook app."""
import asyncio
import hashlib
import re
from fastapi import APIRouter,HTTPException,Request
from fastapi.responses import StreamingResponse
from starlette.requests import ClientDisconnect
import voice_store as store
from voice_audio import MAX_WAV,AudioError

def router(path):
    api=APIRouter(prefix="/api/v1/messages")
    def identity(request):
        if request.scope.get("scheme")!="https": raise HTTPException(426,"HTTPS required for voice")
        header=request.headers.get("authorization","")
        device=request.headers.get("x-kid-device","")
        if not header.startswith("Bearer ") or not store.authorized(path,device,header[7:]): raise HTTPException(401,"Unauthorized")
        return device
    def owned(device,mid):
        row=store.find(path,device,mid)
        if not row: raise HTTPException(404,"Not found")
        return row

    @api.post("/upload")
    async def upload(request:Request):
        device=identity(request)
        if request.headers.get("x-authorized-test")!="1": raise HTTPException(403,"Authorized test audio only")
        if request.headers.get("content-type","").split(";")[0]!="audio/wav": raise HTTPException(415,"Require audio/wav")
        mid=request.headers.get("x-message-id",""); digest=request.headers.get("x-content-sha256","")
        length=request.headers.get("content-length","")
        if not re.fullmatch(r"[0-9a-f]{64}",digest) or not length.isdecimal() or not 46<=int(length)<=MAX_WAV:
            raise HTTPException(400,"Invalid size/hash")
        # Max160044 bytes on PC; ESP32 always streams in1024-byte blocks.
        body=bytearray(); sha=hashlib.sha256()
        try:
            async with asyncio.timeout(20):
                async for block in request.stream():
                    if len(body)+len(block)>int(length): raise HTTPException(413,"Body exceeds declared size")
                    body.extend(block); sha.update(block)
        except TimeoutError: raise HTTPException(408,"Upload timeout")
        except ClientDisconnect: raise HTTPException(400,"Upload interrupted; not committed")
        if len(body)!=int(length) or sha.hexdigest()!=digest: raise HTTPException(400,"Integrity mismatch")
        try:
            receipt=store.commit_message(path,device,mid,"OUT",bytes(body),authorized_test=True)
            from openwa_bridge import enqueue_uploaded
            enqueue_uploaded(path,device,receipt["id"])
            return receipt
        except (AudioError,ValueError): raise HTTPException(422,"Invalid WAV or identity")
        except FileExistsError: raise HTTPException(409,"ID/content conflict")
        except OverflowError: raise HTTPException(507,"Storage quota reached")

    @api.get("/inbox")
    def inbox(request:Request): return store.inbox(path,identity(request))

    @api.get("/{mid}/audio")
    def audio(mid:str,request:Request):
        row=owned(identity(request),mid)
        if len(row["wav"])!=row["bytes"] or hashlib.sha256(row["wav"]).hexdigest()!=row["sha256"]:
            raise HTTPException(409,"Stored audio integrity failure")
        if request.headers.get("range"): raise HTTPException(416,"Restart bounded download; ranges unsupported")
        def blocks():
            for offset in range(0,len(row["wav"]),1024): yield row["wav"][offset:offset+1024]
        return StreamingResponse(blocks(),media_type="audio/wav",headers={"Content-Length":str(row["bytes"]),"X-Content-SHA256":row["sha256"],"Cache-Control":"no-store"})

    @api.post("/{mid}/ack")
    async def ack(mid:str,request:Request):
        device=identity(request)
        try:
            data=await request.json()
            if set(data)!={"sha256","local_id"} or not all(isinstance(v,str) for v in data.values()): raise ValueError()
            return store.ack(path,device,mid,data["sha256"],data["local_id"])
        except LookupError: raise HTTPException(404,"Not found")
        except FileExistsError: raise HTTPException(409,"ACK conflict")
        except (ValueError,TypeError): raise HTTPException(422,"Invalid ACK")

    @api.get("/{mid}/status")
    def status(mid:str,request:Request):
        row=owned(identity(request),mid)
        from contextlib import closing
        with closing(store.connect(path)) as db:
            jobs=[dict(item) for item in db.execute("SELECT state,wamid,error FROM wa_jobs WHERE message_id=?",(mid,)).fetchall()]
            local_jobs=[dict(item) for item in db.execute("SELECT state,waid,error FROM openwa_out WHERE message_id=?",(mid,)).fetchall()]
        return dict(ok=True,id=mid,sha256=row["sha256"],bytes=row["bytes"],direction=row["direction"],
                    state="acknowledged" if row["acked_at"] else "received",whatsapp=jobs,openwa=local_jobs)
    return api
