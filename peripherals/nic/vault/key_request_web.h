#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../spectranext_controller_layout.h"

/* Owned by the controller. Serialize access across the HTTP and bus tasks.
 * A single request is open at a time. Time is monotonic seconds. */
typedef struct {
    char name[SPECTRANEXT_KEY_NAME_MAX + 1];
    char description[SPECTRANEXT_VAULT_DESCRIPTION_MAX + 1];
    uint64_t deadline;
    unsigned capacity, length;
    uint8_t bytes[SPECTRANEXT_KEY_VALUE_MAX];
} key_request_web;

bool key_request_web_open(key_request_web *r, const char *name, const char *description, unsigned capacity, uint64_t now);
bool key_request_web_url(const key_request_web *, const char *origin, char *url, size_t capacity);
/* Produces the controller's 64x64 QR bitmap including its quiet zone. */
bool key_request_web_qr(const key_request_web *r, const char *origin,
                        uint8_t matrix[SPECTRANEXT_VAULT_QR_BYTES]);
bool key_request_web_pending(key_request_web *r, uint64_t now);
bool key_request_web_submit(key_request_web *r, const uint8_t *bytes, unsigned length, uint64_t now);
/* Called only by the controller's private request owner. Zero means waiting,
 * a positive result consumes the candidate, and negative means closed. */
int key_request_web_take(key_request_web *r, uint8_t *out, unsigned capacity, uint64_t now);
void key_request_web_close(key_request_web *r);
