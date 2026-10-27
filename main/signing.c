#include "signing.h"
#include "esp_log.h"
#include "psa/crypto.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "signing";


#define HMAC_SHA256_BYTES 32

bool signing_hmac_hex(const uint8_t *msg, size_t msg_len, char out_hex[SIGNATURE_HEX_LEN + 1]) {

    // TODO 1: refuse to sign if CONFIG_HMAC_SECRET is empty (log an error and
    //         return false). Why is an empty key worse than no signature at all?
    if (CONFIG_HMAC_SECRET[0]=='\0') {
        ESP_LOGE(TAG, "CONFIG_HMAC_SECRET is empty");
        return false;
    }
    if (psa_crypto_init()!=PSA_SUCCESS) {
        ESP_LOGE(TAG, "The library is not ready for use");
        return false;
    }
    //
    // TODO 2: get the SHA-256 descriptor with mbedtls_md_info_from_type(
    //         MBEDTLS_MD_SHA256). It returns NULL if the algorithm isn't built
    //         in -- check for that.
    
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attr, PSA_KEY_TYPE_HMAC);
    psa_set_key_algorithm(&attr, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_SIGN_MESSAGE);

    psa_algorithm_t alg=PSA_ALG_HMAC(PSA_ALG_SHA_256);

    mbedtls_svc_key_id_t key_id = PSA_KEY_ID_NULL;

    psa_status_t status=psa_import_key(&attr,(const uint8_t *)CONFIG_HMAC_SECRET,strlen(CONFIG_HMAC_SECRET),&key_id);

    if (status!=PSA_SUCCESS) {
        ESP_LOGE(TAG, "Key import unsuccessful: %d", status);
        return false;
    }

    uint8_t mac[HMAC_SHA256_BYTES];
    size_t mac_length=0;

    // TODO 3: compute the MAC in one call with mbedtls_md_hmac(md_info, key,
    //         key_len, msg, msg_len, mac), where mac is a HMAC_SHA256_BYTES
    //         array. Check the return value: 0 means success. The key is
    //         CONFIG_HMAC_SECRET as bytes -- which length do you pass, with or
    //         without the terminating NUL? It must match what the backend uses
    //         (NODE_HMAC_SECRET.encode()).
    status=psa_mac_compute(key_id, alg, msg, msg_len, mac, sizeof(mac), &mac_length);
    psa_destroy_key(key_id);
    if (status!=PSA_SUCCESS) {
        ESP_LOGE(TAG, "Error mac not computed PSA rejected call: %d", status);
        return false;
    }

    if (mac_length!=HMAC_SHA256_BYTES) {
        ESP_LOGE(TAG, "Mac length does not match check buffer and algorithm");
        return false;
    }
    // TODO 4: turn the 32 MAC bytes into 64 lowercase hex characters in
    //         out_hex (two per byte, "%02x"), and add the terminating NUL.
    //         Mind the buffer size: it is SIGNATURE_HEX_LEN + 1.
    for (int i=0,j=0;i<64;i+=2,j++) {
        snprintf(&out_hex[i], 3, "%02x", mac[j]);

    }

    return true;
}
