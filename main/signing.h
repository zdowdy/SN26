#ifndef SIGNING_H
#define SIGNING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// HMAC-SHA256 produces 32 bytes, written as 64 lowercase hex characters.
#define SIGNATURE_HEX_LEN 64

// Computes HMAC-SHA256 of msg[0..msg_len) keyed with CONFIG_HMAC_SECRET and
// writes it to out_hex as lowercase hex plus a terminating NUL. Returns false
// (leaving out_hex untouched) if no secret is configured or the computation
// fails -- the caller must then not send the request unsigned.
bool signing_hmac_hex(const uint8_t *msg, size_t msg_len, char out_hex[SIGNATURE_HEX_LEN + 1]);

#endif
