#include "vault.h"
unsigned compat_vault_open(bool create, compat_vault **store)
{
    (void)create;
    (void)store;
    return SPECTRANEXT_KEY_UNAVAILABLE;
}
unsigned compat_vault_load(compat_vault *store, uint8_t blob[VAULT_BLOB_MAX], size_t *length)
{
    (void)store;
    (void)blob;
    (void)length;
    return SPECTRANEXT_KEY_UNAVAILABLE;
}
unsigned compat_vault_replace(compat_vault *store, const uint8_t *blob, size_t length)
{
    (void)store;
    (void)blob;
    (void)length;
    return SPECTRANEXT_KEY_UNAVAILABLE;
}
void compat_vault_close(compat_vault *store) { (void)store; }
