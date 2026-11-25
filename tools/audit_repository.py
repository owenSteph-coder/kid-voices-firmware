"""Read-only audit of files selected by Git. Never prints matched secret values."""
from pathlib import Path
import hashlib
import json
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
FORBIDDEN = {'build', 'managed_components', 'node_modules', '.venv', '__pycache__',
             'private', 'profile', 'sessions', 'backups', 'validation_logs', '.local'}
SUFFIXES = {'.bin', '.elf', '.map', '.exe', '.o', '.obj', '.a', '.dll', '.pem',
            '.key', '.crt', '.cer', '.der', '.p12', '.pfx', '.sqlite3', '.db', '.log'}
PATTERNS = {
    'GitHub/API credential': re.compile(rb'\b(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,}|AKIA[0-9A-Z]{16})\b'),
    'private key material': re.compile(rb'-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----\s+[A-Za-z0-9+/]{30,}'),
}

def audit():
    names = subprocess.check_output(['git', 'ls-files', '-z'], cwd=ROOT).decode('utf8').split('\0')
    paths = sorted(name for name in names if name)
    failures = []
    for name in paths:
        p = Path(name)
        if any(part in FORBIDDEN or part.startswith('build-') for part in p.parts) or p.name == 'sdkconfig' or (p.name.startswith('.env') and p.name != '.env.example'):
            failures.append({'path': name, 'reason': 'forbidden local/generated path'})
        if p.suffix.lower() in SUFFIXES or '.data.json' in p.name:
            failures.append({'path': name, 'reason': 'credential/binary/runtime artifact'})
        data = subprocess.check_output(['git', 'show', ':' + name], cwd=ROOT)
        if p.suffix == '.wav':
            if name != 'main/assets/voice_sample.wav' or hashlib.sha256(data).hexdigest() != '8f3cf570a72d85d5e163dd275c00002d57d0146776f508588526a0e2542bd9e1':
                failures.append({'path': name, 'reason': 'unapproved audio asset'})
            continue
        for label, pattern in PATTERNS.items():
            found = pattern.search(data)
            if found:
                failures.append({'path': name, 'reason': label, 'line': data[:found.start()].count(b'\n') + 1})
    return {'status': 'PASS' if not failures else 'FAIL', 'tracked_files': len(paths), 'findings': failures}

if __name__ == '__main__':
    result = audit()
    print(json.dumps(result, indent=2))
    sys.exit(0 if result['status'] == 'PASS' else 1)
