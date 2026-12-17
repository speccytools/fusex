#pragma once
#include "vault/key_vault.h"
void vault_host_access(const spectranext_key_request_t *, spectranext_key_response_t *,
                       uint8_t *value, size_t capacity);
