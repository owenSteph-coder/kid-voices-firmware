"""Generate local-only TLS material required by the firmware's existing CMake.
Does not access a board, generate an API token, or contact WhatsApp.
"""
from pathlib import Path
import argparse
import os
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "integrations/server"))
from prepare_tls import prepare

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lan-ip", default="127.0.0.1", help="127.0.0.1 is sufficient for build-only verification")
    args = parser.parse_args()
    private = ROOT / "integrations/server/private"
    private.mkdir(parents=True, exist_ok=True)
    if os.name == "nt":
        account = subprocess.check_output(["whoami"], text=True).strip()
        subprocess.run(["icacls", str(private), "/inheritance:r", "/grant:r",
                        account + ":(OI)(CI)F", "SYSTEM:(OI)(CI)F"],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    prepare(private / "tls", args.lan_ip, ROOT / "main/assets/kid_voices_test_ca.pem")
    print("Local TLS prepared. Certificates and private keys are ignored by Git; no board accessed.")
