"""Local administration, never an HTTP route; tokens prompted without echo."""
import argparse
import getpass
import json
import uuid
from app import database_path,initialize
import voice_store as store
from voice_audio import synthetic_wav
from whatsapp import link_family,queue_outgoing,revoke_family

if __name__=="__main__":
    parser=argparse.ArgumentParser(); sub=parser.add_subparsers(dest="command",required=True)
    p=sub.add_parser("provision-voice"); p.add_argument("device")
    p=sub.add_parser("seed-test"); p.add_argument("device")
    p=sub.add_parser("link-family"); p.add_argument("device"); p.add_argument("--consent",action="store_true"); p.add_argument("--authorized-test",action="store_true")
    p=sub.add_parser("queue"); p.add_argument("message"); p.add_argument("--authorized-test",action="store_true")
    sub.add_parser("revoke-family")
    args=parser.parse_args(); path=database_path(); initialize(path); store.initialize(path)
    if args.command=="provision-voice":
        token=getpass.getpass("Dedicated voice token (64lowerhex, hidden; not the HTTP heartbeat token): ")
        store.provision_voice(path,args.device,token); token=""; print("Voice token hash provisioned; no network I/O")
    elif args.command=="seed-test":
        print(json.dumps(store.commit_message(path,args.device,"synthetic-"+uuid.uuid4().hex,"IN",synthetic_wav(),authorized_test=True,source="synthetic")))
    elif args.command=="link-family":
        phone=getpass.getpass("Authorized test family phone, E164 digits (hidden): ")
        link_family(path,args.device,phone,consent=args.consent,authorized_test=args.authorized_test); print("Authorized mapping saved locally")
    elif args.command=="revoke-family":
        phone=getpass.getpass("Family phone to revoke (hidden): ")
        revoke_family(path,phone); print("Revoked future/pending work; local/server messages retained")
    else:
        phone=getpass.getpass("Authorized family phone (hidden): ")
        queue_outgoing(path,args.message,phone,authorized_test=args.authorized_test); print("Job queued; I/O requires explicit WhatsApp configuration/window")
