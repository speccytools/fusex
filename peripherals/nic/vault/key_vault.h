#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../spectranext_controller_layout.h"

#define VAULT_SLOT_SIZE 4096u
#define VAULT_COMMIT_OFFSET 3840u
#define VAULT_MODULE_SIZE 4096u
#define VAULT_SIGNATURE_SIZE 64u
#define VAULT_PAYLOAD_SIZE (VAULT_MODULE_SIZE - VAULT_SIGNATURE_SIZE)

typedef struct {
    void *context;
    bool (*read)(void *, unsigned slot, uint8_t out[VAULT_SLOT_SIZE]);
    bool (*erase)(void *, unsigned slot);
    /* Each call is durable on success. */
    bool (*program)(void *, unsigned slot, unsigned offset, const uint8_t *, size_t);
    bool (*key)(void *, uint8_t out[32]);
    bool (*random)(void *, uint8_t *, size_t);
} vault_backend_t;

/* Storage transaction and result used by the session and backend. */
#pragma pack(push, 1)
typedef struct {
    uint8_t operation;
    char name[SPECTRANEXT_KEY_NAME_MAX + 1u];
    uint16_t address; /* Guest buffer, little endian. */
    union { uint16_t length; uint16_t index; };
} spectranext_key_request_t;

typedef struct {
    uint8_t result;
    union { uint16_t length; uint16_t count; int16_t index; };
    char name[SPECTRANEXT_KEY_NAME_MAX + 1u]; /* GET_KEY_NAME */
} spectranext_key_response_t;
#pragma pack(pop)

bool vault_request_valid(const spectranext_key_request_t *request);
bool vault_module_verify(const uint8_t image[VAULT_MODULE_SIZE],
                         const uint8_t public_key[32]);
/* Backend owner serializes the whole transaction, including other processes. */
void vault_access(const vault_backend_t *, const spectranext_key_request_t *,
                  spectranext_key_response_t *, uint8_t *value, size_t capacity);

#define VAULT_BLOB_MAX (SPECTRANEXT_KEY_VALUE_MAX + 8u)
bool vault_modifies(const spectranext_key_request_t *);
void vault_blob_access(uint8_t blob[VAULT_BLOB_MAX], size_t *length, bool missing,
                       const spectranext_key_request_t *, spectranext_key_response_t *,
                       uint8_t *value, size_t capacity);
bool vault_export_blob(const vault_backend_t *, uint8_t blob[VAULT_BLOB_MAX], size_t *length);
