#include "vault_host.h"
#include "compat/vault.h"
#include "vault/vendor/monocypher.h"
#include <string.h>

void vault_host_access(const spectranext_key_request_t *r, spectranext_key_response_t *out, uint8_t *value,
                       size_t capacity)
{
    memset(out, 0, sizeof(*out));
    out->result = SPECTRANEXT_KEY_INVALID;
    if (!vault_request_valid(r))
        return;

    compat_vault *store = NULL;
    uint8_t blob[VAULT_BLOB_MAX];
    size_t length = 0;
    unsigned status = compat_vault_open(r->operation == SPECTRANEXT_CMD_ELEVATED_WRITE_KEY, &store);
    if (status == SPECTRANEXT_KEY_OK)
        status = compat_vault_load(store, blob, &length);
    if (status == SPECTRANEXT_KEY_OK || status == SPECTRANEXT_KEY_MISSING) {
        vault_blob_access(blob, &length, status == SPECTRANEXT_KEY_MISSING, r, out, value, capacity);
        if (!out->result && vault_modifies(r))
            out->result = store ? compat_vault_replace(store, blob, length) : SPECTRANEXT_KEY_STORAGE;
    } else {
        out->result = status;
    }
    crypto_wipe(blob, sizeof(blob));
    if (store)
        compat_vault_close(store);
}
