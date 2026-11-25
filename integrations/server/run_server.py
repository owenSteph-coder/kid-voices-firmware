"""No public bind, no firewall/router changes, no token in the command line."""
import argparse
import ipaddress
import uvicorn
from app import create_app


def allowed_host(host):
    try:
        address = ipaddress.IPv4Address(host)
    except ipaddress.AddressValueError:
        return False
    return address.is_loopback or any(address in ipaddress.IPv4Network(network)
        for network in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8000)
    args = parser.parse_args()
    if not allowed_host(args.host) or not 1 <= args.port <= 65535:
        parser.error("Bind only to loopback or a specific RFC1918 IPv4 address; port1..65535")
    uvicorn.run(create_app(), host=args.host, port=args.port, access_log=False, log_level="warning",proxy_headers=False)
