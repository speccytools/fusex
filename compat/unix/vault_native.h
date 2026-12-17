#pragma once
#include "../vault.h"
/* The identifier contains no Spectrum names or values. The caller holds the profile lock. */
unsigned compat_vault_native_load(const char *id, uint8_t *blob, size_t *length);
unsigned compat_vault_native_replace(const char *id, const uint8_t *blob, size_t length);
