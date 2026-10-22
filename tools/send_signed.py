"""Send one signed (or deliberately broken) batch to the backend.

Usage, with NODE_HMAC_SECRET set to the same value the backend uses:

    python tools/send_signed.py                # valid signature
    python tools/send_signed.py --tamper       # body changed after signing
    python tools/send_signed.py --no-signature # header missing
    python tools/send_signed.py --wrong-secret # signed with a different key
"""
import argparse
import hashlib
import hmac
import json
import os
import time

import httpx

parser = argparse.ArgumentParser()
parser.add_argument("--url", default="http://192.168.1.4:8000/events/batch")
parser.add_argument("--tamper", action="store_true")
parser.add_argument("--no-signature", action="store_true")
parser.add_argument("--wrong-secret", action="store_true")
args = parser.parse_args()

secret = os.environ["NODE_HMAC_SECRET"]
if args.wrong_secret:
    secret += "x"

# A fresh seq each run, so the backend's dedup doesn't hide the result.
batch = {
    "backlog_depth": 1,
    "events": [
        {
            "device_id": "SIGTEST",
            "seq": int(time.time()),
            "seq_valid": True,
            "sensor_type": "test",
            "timestamp": int(time.time()),
        }
    ],
}

body = json.dumps(batch).encode()
signature = hmac.new(secret.encode(), body, hashlib.sha256).hexdigest()

if args.tamper:
    body = body.replace(b'"test"', b'"pir"')

headers = {"Content-Type": "application/json"}
if not args.no_signature:
    headers["X-Signature"] = signature

response = httpx.post(args.url, content=body, headers=headers, timeout=10)
print(response.status_code, response.text)
