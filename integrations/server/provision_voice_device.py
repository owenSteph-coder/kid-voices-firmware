"""Local-only provisioning after MANUAL flash. Generates token in RAM, no echo/log."""
import argparse
from pathlib import Path
import ipaddress
import secrets
import ssl
import time
import json
import re
import urllib.request
from urllib.parse import urlsplit
from app import database_path
from voice_store import provision_voice,DEVICE_RE
from device_console import Console

def endpoint(value):
    u=urlsplit(value)
    if u.scheme!="https" or u.username or u.password or u.path or u.query or u.fragment or u.port is None: raise ValueError("HTTPS private IPv4:port required")
    address=ipaddress.IPv4Address(u.hostname)
    if not any(address in ipaddress.IPv4Network(n) for n in ("10.0.0.0/8","172.16.0.0/12","192.168.0.0/16")): raise ValueError("Private LAN required")
    return value

if __name__=="__main__":
    parser=argparse.ArgumentParser(); parser.add_argument("--device",required=True); parser.add_argument("--url",required=True,type=endpoint)
    parser.add_argument("--port",default="COM6"); parser.add_argument("--enable-test",action="store_true")
    args=parser.parse_args()
    if not DEVICE_RE.fullmatch(args.device): parser.error("Invalid device ID")
    ca=Path(__file__).parent/"private/tls/ca.crt.pem"
    with urllib.request.urlopen(args.url+"/health",context=ssl.create_default_context(cafile=str(ca)),timeout=5) as response:
        if json.load(response).get("service")!="kid-voices": raise RuntimeError("Unexpected server")
    console=None; token=secrets.token_hex(32)
    try:
        console=Console(args.port); console.command("",r"kid> ")
        console.command("voice status",r"VOICE configured=\d+ enabled_test=\d+ outbox=\d+ ready=1 .*device="+re.escape(args.device))
        # Identity characters already constrained to ASCII kv-12hex.
        provision_voice(database_path(),args.device,token)
        console.send("voice time "+str(int(time.time())))
        console.command("",r"kid> ")
        start=console.send("voice config")
        console.wait(r"Voice HTTPS URL .*hidden; Enter accepts, Ctrl\+C cancels\): ",start)
        console.send(args.url)
        console.wait(r"DEDICATED voice token .*hidden; Enter accepts, Ctrl\+C cancels\): ",start)
        console.send(token)
        console.wait(r"Voice config result=ESP_OK",start)
        if args.enable_test: console.command("voice enable-test",r"Voice enable-test=1 rc=ESP_OK")
        print("Voice endpoint/token configured securely; no WAV queued or sent by this tool.")
    except Exception as error:
        print("Provisioning failed (secret data omitted):",type(error).__name__)
        raise SystemExit(1)
    finally:
        if console: console.close()
        token=""
