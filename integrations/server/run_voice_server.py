"""HTTPS device API on one explicit private address; no public webhook routes."""
import argparse
from pathlib import Path
import ssl
import uvicorn
from app import create_app
from run_server import allowed_host

if __name__=="__main__":
    parser=argparse.ArgumentParser(); parser.add_argument("--host",default="127.0.0.1"); parser.add_argument("--port",type=int,default=8443)
    parser.add_argument("--tls-directory",type=Path,default=Path(__file__).parent/"private/tls")
    args=parser.parse_args()
    if not allowed_host(args.host) or not 1<=args.port<=65535: parser.error("Specific RFC1918 or loopback bind required")
    uvicorn.run(create_app(),host=args.host,port=args.port,ssl_keyfile=str(args.tls_directory/"server.key.pem"),
        ssl_certfile=str(args.tls_directory/"server.crt.pem"),ssl_version=ssl.PROTOCOL_TLS_SERVER,
        access_log=False,log_level="warning",proxy_headers=False)
