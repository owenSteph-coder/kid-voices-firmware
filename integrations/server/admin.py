import argparse
import getpass
import json
import secrets
from app import database_path, devices, provision

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)
    setup = sub.add_parser("provision")
    setup.add_argument("device_id")
    setup.add_argument("--generate", action="store_true", help="Generate and display a new device token ONCE")
    sub.add_parser("list")
    args = parser.parse_args()
    if args.command == "list":
        print(json.dumps(devices(database_path()), indent=2))
    else:
        token = secrets.token_hex(32) if args.generate else getpass.getpass("Device token (64 lowercase hex, hidden): ")
        provision(database_path(), args.device_id, token)
        print("Provisioned device; database stores only the token hash.")
        if args.generate:
            print("Copy this token into the device's hidden server config prompt; do not save in logs:")
            print(token)
