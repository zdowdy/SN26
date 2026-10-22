import os

from fastapi import HTTPException, Request
import hashlib
import hmac

SIGNATURE_HEADER = "X-Signature"

# Shared secret, set per terminal like the Telegram variables, e.g.
#   $env:NODE_HMAC_SECRET = "<hex string>"
# Never hard-code it: the repo is public.
NODE_HMAC_SECRET = os.environ.get("NODE_HMAC_SECRET")


async def verify_signature(request: Request) -> None:
    """Reject any request whose body wasn't signed with the shared secret.

    The signature is computed over the exact bytes the node sent, so it is
    checked against the raw body before anything parses it. The code travels
    in the X-Signature header as lowercase hex.
    """
    # TODO 1: if NODE_HMAC_SECRET is unset, refuse the request (HTTP 503)
    #         instead of skipping the check. Why is failing closed right
    #         here, when a missing Telegram token only logs a warning?
    if not NODE_HMAC_SECRET:
        raise HTTPException(status_code=503, detail="NODE_HMAC_SECRET is unset")
    #
    # TODO 2: read the X-Signature header (request.headers.get). If it is
    #         missing, raise HTTPException(status_code=401).
    header = request.headers.get(SIGNATURE_HEADER)
    if not header:
        raise HTTPException(status_code=401, detail="X-Signature header missing")
    #
    # TODO 3: read the raw body bytes (await request.body()).
    body = await request.body()
    #
    # TODO 4: compute the expected code: HMAC-SHA256 of the body using the
    #         secret as the key, as a hex string. Look at Python's `hmac`
    #         and `hashlib` modules. The key has to be bytes.
    h = hmac.new(key=NODE_HMAC_SECRET.encode('utf-8'), msg=body, digestmod=hashlib.sha256)
    expected=h.hexdigest()
    #
    # TODO 5: compare expected with the header value using a constant-time
    #         comparison (hmac.compare_digest), not ==. On a mismatch raise
    #         HTTPException(status_code=401).
    # Compared as bytes: compare_digest raises TypeError on a str containing
    # non-ASCII characters, which would turn a bad header into a 500.
    if not hmac.compare_digest(expected.encode(), header.encode()):
        raise HTTPException(status_code=401, detail="X-Signature DOES NOT MATCH")
    return None
