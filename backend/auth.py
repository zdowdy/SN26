import os

from fastapi import HTTPException, Request
import hashlib
import hmac
import logging

SIGNATURE_HEADER = "X-Signature"

# Shared secret, set per terminal like the Telegram variables, e.g.
#   $env:NODE_HMAC_SECRET = "<hex string>"
# Never hard-code it: the repo is public.
NODE_HMAC_SECRET = os.environ.get("NODE_HMAC_SECRET")
logger = logging.getLogger(__name__)


async def verify_signature(request: Request) -> None:
    """Reject any request whose body wasn't signed with the shared secret.

    The signature is computed over the exact bytes the node sent, so it is
    checked against the raw body before anything parses it. The code travels
    in the X-Signature header as lowercase hex.
    """
    if not NODE_HMAC_SECRET:
        logger.warning("The NODE_HMAC_SECRET is unset/empty: Address:%s | Path:%s ", request.client.host ,request.url.path)
        raise HTTPException(status_code=503, detail="NODE_HMAC_SECRET is unset")

    
    header = request.headers.get(SIGNATURE_HEADER)
    if not header:
        logger.warning("The SIGNATURE_HEADER is missing: Address:%s | Path:%s ", request.client.host ,request.url.path)
        raise HTTPException(status_code=401, detail="X-Signature header missing")

    body = await request.body()

    h = hmac.new(key=NODE_HMAC_SECRET.encode('utf-8'), msg=body, digestmod=hashlib.sha256)
    expected=h.hexdigest()

    # Compared as bytes: compare_digest raises TypeError on a str containing
    # non-ASCII characters, which would turn a bad header into a 500.
    if not hmac.compare_digest(expected.encode(), header.encode()):
        logger.warning("Signature mismatch (wrong key or altered body): Address:%s | Path:%s | Body_len:%d", request.client.host ,request.url.path, len(body))
        raise HTTPException(status_code=401, detail="X-Signature DOES NOT MATCH")
    return None
