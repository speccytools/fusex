#pragma once
#include <stdint.h>
#include "../spectranext_controller_layout.h"

/* SPI only. The Spectrum and the web/debugger channels never own this ID. */
#pragma pack(push,1)
struct vault_request_open {
    uint64_t owner;
    uint16_t capacity;
    char name[SPECTRANEXT_KEY_NAME_MAX+1], description[SPECTRANEXT_VAULT_DESCRIPTION_MAX+1];
};
struct vault_request_display {
    uint64_t owner;
    uint8_t ok, matrix[SPECTRANEXT_VAULT_QR_BYTES];
    char url[256];
};
struct vault_request_read { uint64_t owner; uint16_t offset; };
struct vault_request_chunk {
    struct vault_request_read request;
    int16_t total; /* -1 closed, 0 waiting, positive total value bytes */
    uint8_t bytes[512];
};
#pragma pack(pop)
