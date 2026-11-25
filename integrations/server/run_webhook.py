"""Local webhook-only listener; public HTTPS proxy requires separate approval."""
import argparse
import uvicorn
from wa_worker import load_env
from webhook_app import create_webhook_app

if __name__=="__main__":
    parser=argparse.ArgumentParser(); parser.add_argument("--env-file"); parser.add_argument("--port",type=int,default=9001)
    args=parser.parse_args(); load_env(args.env_file)
    if not 1<=args.port<=65535: parser.error("Invalid port")
    uvicorn.run(create_webhook_app(),host="127.0.0.1",port=args.port,access_log=False,log_level="warning",proxy_headers=False)
