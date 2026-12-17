#include "key_request_web.h"
#include "vendor/qrcodegen.h"
#include <stdio.h>
#include <string.h>

void key_request_web_close(key_request_web *r)
{
    volatile uint8_t *byte = (volatile uint8_t *)r;
    for (size_t i = 0; i < sizeof(*r); ++i) byte[i] = 0;
}

static bool active(key_request_web *r, uint64_t now)
{
    if (r->deadline && now >= r->deadline) key_request_web_close(r);
    return r->deadline != 0;
}

bool key_request_web_open(key_request_web *r, const char *name, const char *description, unsigned capacity, uint64_t now)
{
    if (active(r, now) || !name || !*name || !capacity || capacity > sizeof(r->bytes)) return false;
    size_t n = 0;
    while (n < sizeof(r->name) && name[n]) ++n;
    if (n >= sizeof(r->name)) return false;
    for (size_t i = 0; i < n; ++i)
        if ((unsigned char)name[i] < 32 || (unsigned char)name[i] > 126) return false;
    if (!description) description = "";
    size_t m = 0;
    while (m < sizeof(r->description) && description[m]) {
        if ((unsigned char)description[m] < 32 || (unsigned char)description[m] > 126) return false;
        ++m;
    }
    if (m == sizeof(r->description)) return false;
    memcpy(r->description, description, m + 1);
    memcpy(r->name, name, n + 1);
    r->capacity = capacity;
    r->deadline = now + 300;
    return true;
}

bool key_request_web_url(const key_request_web *r, const char *origin, char *url, size_t capacity)
{
    if (!r->deadline || !origin || !url || !capacity) return false;
    const char *host;
    if (!strncmp(origin, "https://", 8)) host = origin + 8;
    else if (!strncmp(origin, "http://", 7)) {
        host = origin + 7;
        /* Physical web tools supply the numeric station IPv4 address. */
        if (strspn(host, "0123456789.") != strlen(host)) return false;
    } else return false;
    if (!*host || strpbrk(host, "/?#@ ")) return false;
    int length = snprintf(url, capacity, "%s/key", origin);
    return length >= 0 && (size_t)length < capacity;
}

bool key_request_web_qr(const key_request_web *r, const char *origin,
                        uint8_t matrix[SPECTRANEXT_VAULT_QR_BYTES])
{
    char url[256];
    if (!key_request_web_url(r, origin, url, sizeof(url))) return false;
    /* Version 9 leaves at least four white modules on all four sides. */
    uint8_t work[qrcodegen_BUFFER_LEN_FOR_VERSION(9)], qr[sizeof(work)];
    if (!qrcodegen_encodeText(url, work, qr, qrcodegen_Ecc_LOW, 1, 9,
                              qrcodegen_Mask_AUTO, true)) return false;
    int side = qrcodegen_getSize(qr), offset = (64 - side) / 2;
    memset(matrix, 0, SPECTRANEXT_VAULT_QR_BYTES);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            if (qrcodegen_getModule(qr, x, y))
                matrix[(y+offset)*8+(x+offset)/8] |= 0x80u >> ((x+offset)%8);
    return true;
}

bool key_request_web_pending(key_request_web *r, uint64_t now)
{
    return active(r, now) && !r->length;
}

bool key_request_web_submit(key_request_web *r, const uint8_t *bytes, unsigned length, uint64_t now)
{
    if (!key_request_web_pending(r, now) || !bytes || !length || length > r->capacity)
        return false;
    for (unsigned i = 0; i < length; ++i)
        if (bytes[i] < 32 || bytes[i] > 126) return false;
    memcpy(r->bytes, bytes, length);
    r->length = length;
    return true;
}

int key_request_web_take(key_request_web *r, uint8_t *out, unsigned capacity, uint64_t now)
{
    if (!active(r, now)) return -1;
    unsigned length = r->length;
    if (!length) return 0;
    if (!out || length > capacity) {
        key_request_web_close(r);
        return -1;
    }
    memcpy(out, r->bytes, length);
    key_request_web_close(r);
    return (int)length;
}
