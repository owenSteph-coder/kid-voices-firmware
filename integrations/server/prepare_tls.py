"""Generate a private prototype CA and LAN certificate; never print private keys."""
from pathlib import Path
import argparse
import datetime as dt
import hashlib
import ipaddress
import json
from cryptography import x509
from cryptography.x509.oid import NameOID,ExtendedKeyUsageOID
from cryptography.hazmat.primitives import hashes,serialization
from cryptography.hazmat.primitives.asymmetric import ec

def prepare(folder,lan_ip,public_ca):
    address=ipaddress.IPv4Address(lan_ip)
    if not any(address in ipaddress.IPv4Network(n) for n in ("10.0.0.0/8","172.16.0.0/12","192.168.0.0/16","127.0.0.0/8")):
        raise ValueError("Only private LAN/loopback certificate")
    folder=Path(folder); folder.mkdir(parents=True,exist_ok=True)
    now=dt.datetime.now(dt.timezone.utc)
    key_path=folder/"ca.key.pem"; cert_path=folder/"ca.crt.pem"
    if key_path.exists()!=cert_path.exists(): raise ValueError("Partial CA; investigate before modifying")
    if key_path.exists():
        ca_key=serialization.load_pem_private_key(key_path.read_bytes(),password=None)
        ca=x509.load_pem_x509_certificate(cert_path.read_bytes())
    else:
        ca_key=ec.generate_private_key(ec.SECP256R1())
        subject=x509.Name([x509.NameAttribute(NameOID.COMMON_NAME,"Kid Voices prototype private CA")])
        ca=(x509.CertificateBuilder().subject_name(subject).issuer_name(subject).public_key(ca_key.public_key()).serial_number(x509.random_serial_number())
            .not_valid_before(now-dt.timedelta(days=1)).not_valid_after(now+dt.timedelta(days=365))
            .add_extension(x509.BasicConstraints(ca=True,path_length=0),critical=True)
            .add_extension(x509.SubjectKeyIdentifier.from_public_key(ca_key.public_key()),critical=False)
            .add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(ca_key.public_key()),critical=False)
            .add_extension(x509.KeyUsage(digital_signature=True,key_cert_sign=True,crl_sign=True,content_commitment=False,key_encipherment=False,data_encipherment=False,key_agreement=False,encipher_only=False,decipher_only=False),critical=True)
            .sign(ca_key,hashes.SHA256()))
        with key_path.open("xb") as out: out.write(ca_key.private_bytes(serialization.Encoding.PEM,serialization.PrivateFormat.PKCS8,serialization.NoEncryption()))
        with cert_path.open("xb") as out: out.write(ca.public_bytes(serialization.Encoding.PEM))
    try: ca.extensions.get_extension_for_class(x509.SubjectKeyIdentifier)
    except x509.ExtensionNotFound:
        # Upgrade this phase's not-yet-deployed CA metadata; retain original.
        previous=folder/"ca.initial-without-ski.crt.pem"
        if not previous.exists(): previous.write_bytes(cert_path.read_bytes())
        ca=(x509.CertificateBuilder().subject_name(ca.subject).issuer_name(ca.issuer).public_key(ca_key.public_key()).serial_number(x509.random_serial_number())
            .not_valid_before(now-dt.timedelta(days=1)).not_valid_after(now+dt.timedelta(days=365))
            .add_extension(x509.BasicConstraints(ca=True,path_length=0),critical=True)
            .add_extension(x509.SubjectKeyIdentifier.from_public_key(ca_key.public_key()),critical=False)
            .add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(ca_key.public_key()),critical=False)
            .add_extension(x509.KeyUsage(digital_signature=True,key_cert_sign=True,crl_sign=True,content_commitment=False,key_encipherment=False,data_encipherment=False,key_agreement=False,encipher_only=False,decipher_only=False),critical=True)
            .sign(ca_key,hashes.SHA256()))
        cert_path.write_bytes(ca.public_bytes(serialization.Encoding.PEM))
    leaf_key=ec.generate_private_key(ec.SECP256R1())
    subject=x509.Name([x509.NameAttribute(NameOID.COMMON_NAME,"kid-voices.local")])
    leaf=(x509.CertificateBuilder().subject_name(subject).issuer_name(ca.subject).public_key(leaf_key.public_key()).serial_number(x509.random_serial_number())
        .not_valid_before(now-dt.timedelta(days=1)).not_valid_after(now+dt.timedelta(days=180))
        .add_extension(x509.BasicConstraints(ca=False,path_length=None),critical=True)
        .add_extension(x509.SubjectKeyIdentifier.from_public_key(leaf_key.public_key()),critical=False)
        .add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(ca_key.public_key()),critical=False)
        .add_extension(x509.KeyUsage(digital_signature=True,key_cert_sign=False,crl_sign=False,content_commitment=False,key_encipherment=False,data_encipherment=False,key_agreement=False,encipher_only=False,decipher_only=False),critical=True)
        .add_extension(x509.SubjectAlternativeName([x509.DNSName("kid-voices.local"),x509.DNSName("localhost"),x509.IPAddress(address),x509.IPAddress(ipaddress.IPv4Address("127.0.0.1"))]),critical=False)
        .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]),critical=False)
        .sign(ca_key,hashes.SHA256()))
    (folder/"server.key.pem").write_bytes(leaf_key.private_bytes(serialization.Encoding.PEM,serialization.PrivateFormat.PKCS8,serialization.NoEncryption()))
    (folder/"server.crt.pem").write_bytes(leaf.public_bytes(serialization.Encoding.PEM))
    public_ca=Path(public_ca); public_ca.parent.mkdir(parents=True,exist_ok=True)
    public_ca.write_bytes(ca.public_bytes(serialization.Encoding.PEM))
    return dict(ca_sha256=hashlib.sha256(public_ca.read_bytes()).hexdigest(),identity="kid-voices.local",lan_ip=lan_ip,valid_days=180,private_keys_logged=False)

if __name__=="__main__":
    parser=argparse.ArgumentParser(); parser.add_argument("--lan-ip",required=True)
    parser.add_argument("--directory",default=str(Path(__file__).parent/"private/tls"))
    parser.add_argument("--public-ca",default=str(Path(__file__).resolve().parents[2]/"main/assets/kid_voices_test_ca.pem"))
    args=parser.parse_args(); print(json.dumps(prepare(args.directory,args.lan_ip,args.public_ca),indent=2))
