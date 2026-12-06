#ifndef FUSE_COMPAT_VAULT_H
#define FUSE_COMPAT_VAULT_H
#include "../peripherals/nic/vault/key_vault.h"

/* open/close bracket one serialized profile transaction. Only an approved
   write can create a store. load must never request interactive OS access. */
typedef struct compat_vault compat_vault;
unsigned compat_vault_open(bool create, compat_vault **store);
unsigned compat_vault_load(compat_vault *store, uint8_t blob[VAULT_BLOB_MAX], size_t *length);
unsigned compat_vault_replace(compat_vault *store, const uint8_t *blob, size_t length);
void compat_vault_close(compat_vault *store);
#endif
