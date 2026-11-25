"""Separate public surface: ONLY Meta verification/event routes, no device API."""
import asyncio
import hmac
import json
from fastapi import FastAPI,Request,HTTPException
from fastapi.responses import PlainTextResponse
from app import initialize,database_path
import voice_store
from whatsapp import Settings,settings_from_env,signature_valid,process_webhook

def create_webhook_app(path=None,settings=None):
    path=path or database_path(); settings=settings or settings_from_env(); settings.validate()
    initialize(path); voice_store.initialize(path)
    app=FastAPI(docs_url=None,redoc_url=None,openapi_url=None)
    @app.get("/webhooks/whatsapp")
    def verify(request:Request):
        token=request.query_params.get("hub.verify_token","")
        challenge=request.query_params.get("hub.challenge","")
        if not settings.verify_token or request.query_params.get("hub.mode")!="subscribe" or not hmac.compare_digest(token,settings.verify_token) or not challenge.isdecimal() or len(challenge)>128:
            raise HTTPException(403,"Verification rejected")
        return PlainTextResponse(challenge,headers={"Cache-Control":"no-store"})
    @app.post("/webhooks/whatsapp")
    async def events(request:Request):
        body=bytearray()
        try:
            async with asyncio.timeout(10):
                async for block in request.stream():
                    if len(body)+len(block)>65536: raise HTTPException(413,"Webhook too large")
                    body.extend(block)
        except TimeoutError: raise HTTPException(408,"Webhook timeout")
        if not signature_valid(body,request.headers.get("x-hub-signature-256",""),settings.app_secret): raise HTTPException(403,"Signature rejected")
        try:
            data=json.loads(body)
            if not isinstance(data,dict): raise ValueError()
            process_webhook(path,data,settings)
        except (ValueError,TypeError,KeyError,AttributeError): raise HTTPException(400,"Invalid webhook")
        return {"ok":True}
    return app
