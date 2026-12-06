#include "key_vault.h"
#include "vendor/monocypher.h"
#include "vendor/monocypher-ed25519.h"
#include <stdlib.h>
#include <string.h>

/* All on-flash integer fields are little endian. The full fixed-size
 * plaintext is authenticated, including unused zero padding. */
enum { NONCE = 16, TAG = NONCE + 24, PAYLOAD = TAG + 16,
       CAPACITY = VAULT_COMMIT_OFFSET - PAYLOAD };
_Static_assert(SPECTRANEXT_KEY_VALUE_MAX == CAPACITY - 2 - 3 - 1, "empty vault capacity");
static const uint8_t magic[4] = {'S','V','K',1};
static const uint8_t commit[4] = {'D','O','N','E'};

static uint16_t get16(const uint8_t *p) { return p[0] | (uint16_t)p[1] << 8; }
static void put16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v >> 8; }

static bool valid_name(const char *s, size_t n) {
    if (!n || n > SPECTRANEXT_KEY_NAME_MAX) return false;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)s[i] < 32 || (unsigned char)s[i] > 126) return false;
    return true;
}

bool vault_request_valid(const spectranext_key_request_t *r) {
    const char *end = memchr(r->name, 0, sizeof(r->name));
    if (r->operation == SPECTRANEXT_CMD_ELEVATED_GET_KEY_NAME) return true;
    if (r->operation == SPECTRANEXT_CMD_ELEVATED_DELETE_KEY ||
        r->operation == SPECTRANEXT_CMD_ELEVATED_GET_KEY_INDEX)
        return end && valid_name(r->name, (size_t)(end - r->name));
    return end && valid_name(r->name, (size_t)(end - r->name)) &&
        (r->operation == SPECTRANEXT_CMD_ELEVATED_READ_KEY ||
         r->operation == SPECTRANEXT_CMD_ELEVATED_WRITE_KEY) &&
        r->address >= 0x4000 && (uint32_t)r->address + r->length <= 65536u;
}

bool vault_module_verify(const uint8_t image[VAULT_MODULE_SIZE], const uint8_t signature[64],
                         const uint8_t public_key[32]) {
    const size_t domain_size = sizeof(VAULT_SIGN_DOMAIN) - 1;
    uint8_t *message = malloc(domain_size + VAULT_MODULE_SIZE);
    if (!message) return false;
    memcpy(message, VAULT_SIGN_DOMAIN, domain_size);
    memcpy(message + domain_size, image, VAULT_MODULE_SIZE);
    int result = crypto_ed25519_check(signature, public_key, message, domain_size + VAULT_MODULE_SIZE);
    free(message);
    return result == 0;
}

struct records {
    uint8_t plain[CAPACITY];
    size_t used;
};

struct transaction {
    struct records records;
    uint8_t slot[VAULT_SLOT_SIZE], key[32];
    int active;
    uint64_t generation;
};

static bool load(const vault_backend_t *b, struct transaction *t) {
    bool found_commit = false;
    t->active = -1;
    for (unsigned i = 0; i < 2; i++) {
        uint8_t *s = t->slot;
        if (!b->read(b->context, i, s)) return false;
        if (memcmp(s + VAULT_COMMIT_OFFSET, commit, sizeof(commit))) continue;
        found_commit = true;
        if (memcmp(s, magic, 4)) continue;
        uint64_t gen = 0;
        for (unsigned j = 0; j < 8; j++) gen |= (uint64_t)s[4+j] << (8*j);
        if (t->active >= 0 && gen <= t->generation) continue;
        if (crypto_aead_unlock(s + PAYLOAD, s + TAG, t->key, s + NONCE,
                               s, NONCE, s + PAYLOAD, CAPACITY)) continue;
        size_t used = get16(s + PAYLOAD);
        if (used > CAPACITY - 2) continue;
        t->active = (int)i;
        t->generation = gen;
        t->records.used = used;
        memcpy(t->records.plain, s + PAYLOAD + 2, used);
    }
    return !found_commit || t->active >= 0;
}

static bool save(const vault_backend_t *b, struct transaction *t) {
    uint8_t *s = t->slot;
    unsigned target = t->active == 0 ? 1 : 0;
    memset(s, 0, VAULT_SLOT_SIZE);
    memcpy(s, magic, 4);
    if (++t->generation == 0) return false;
    for (unsigned i = 0; i < 8; i++) s[4+i] = t->generation >> (8*i);
    put16(s + PAYLOAD, (uint16_t)t->records.used);
    memcpy(s + PAYLOAD + 2, t->records.plain, t->records.used);
    if (!b->random(b->context, s + NONCE, 24)) return false;
    crypto_aead_lock(s + PAYLOAD, s + TAG, t->key, s + NONCE, s, NONCE, s + PAYLOAD, CAPACITY);
    if (!b->erase(b->context, target) ||
        !b->program(b->context, target, 0, s, VAULT_COMMIT_OFFSET)) return false;
    return b->program(b->context, target, VAULT_COMMIT_OFFSET, commit, sizeof(commit));
}

static size_t record_size(const uint8_t *p, size_t remaining) {
    if (remaining < 3) return 0;
    size_t size = 3u + p[0] + get16(p + 1);
    return size <= remaining && valid_name((const char *)p + 3, p[0]) ? size : 0;
}

static int name_order(const uint8_t *a, size_t an, const uint8_t *b, size_t bn) {
    int order = memcmp(a, b, an < bn ? an : bn);
    return order ? order : (int)an - (int)bn;
}

static int compare_names(const void *a, const void *b) {
    const uint8_t *left = *(const uint8_t *const *)a;
    const uint8_t *right = *(const uint8_t *const *)b;
    return name_order(left + 3, left[0], right + 3, right[0]);
}

static unsigned get_key_index(const struct records *t, const char *name,
                              spectranext_key_response_t *out) {
    size_t length = strlen(name);
    int16_t index = 0;
    bool found = false;
    /* Records are stored in insertion order. The listing index is the number
     * of names that sort before this one, even if they occur after the match. */
    for (size_t offset = 0; offset < t->used;) {
        const uint8_t *p = t->plain + offset;
        size_t size = record_size(p, t->used - offset);
        if (!size) return SPECTRANEXT_KEY_STORAGE;
        int order = name_order(p + 3, p[0], (const uint8_t *)name, length);
        if (order < 0) ++index;
        if (order == 0) found = true;
        offset += size;
    }
    out->index = found ? index : SPECTRANEXT_KEY_INDEX_MISSING;
    return found ? SPECTRANEXT_KEY_OK : SPECTRANEXT_KEY_MISSING;
}

static unsigned get_key_name(const struct records *t, uint16_t index,
                             spectranext_key_response_t *out) {
    if (!t->used) return SPECTRANEXT_KEY_MISSING;
    /* The shortest legal record occupies four bytes. Sort references only. */
    const uint8_t **records = calloc(t->used / 4 + 1, sizeof(*records));
    if (!records) return SPECTRANEXT_KEY_STORAGE;
    unsigned result = SPECTRANEXT_KEY_MISSING;
    size_t count = 0;
    for (size_t offset = 0; offset < t->used;) {
        const uint8_t *p = t->plain + offset;
        size_t size = record_size(p, t->used - offset);
        if (!size) { free(records); return SPECTRANEXT_KEY_STORAGE; }
        records[count++] = p;
        offset += size;
    }
    out->count = (uint16_t)count;
    if (index < count) {
        qsort(records, count, sizeof(*records), compare_names);
        const uint8_t *p = records[index];
        memcpy(out->name, p + 3, p[0]); /* response is zero-initialized */
        result = SPECTRANEXT_KEY_OK;
    }
    free(records);
    return result;
}

static unsigned process(struct records *t,
                        const spectranext_key_request_t *r, spectranext_key_response_t *out,
                        uint8_t *value, size_t capacity) {
    if (r->operation == SPECTRANEXT_CMD_ELEVATED_GET_KEY_NAME)
        return get_key_name(t, r->index, out);
    if (r->operation == SPECTRANEXT_CMD_ELEVATED_GET_KEY_INDEX)
        return get_key_index(t, r->name, out);
    size_t name_len = strlen(r->name), offset = 0, previous = 0, location = t->used;
    while (offset < t->used) {
        uint8_t *p = t->plain + offset;
        size_t size = record_size(p, t->used - offset);
        if (!size) return SPECTRANEXT_KEY_STORAGE;
        unsigned n = p[0], v = get16(p+1);
        if (n == name_len && !memcmp(r->name, p + 3, n)) {
            location = offset;
            previous = size;
            if (r->operation == SPECTRANEXT_CMD_ELEVATED_READ_KEY) {
                if (r->length < v || capacity < v) return SPECTRANEXT_KEY_CAPACITY;
                if (v) memcpy(value, p + 3 + n, v);
                out->length = v;
                return SPECTRANEXT_KEY_OK;
            }
            if (r->operation == SPECTRANEXT_CMD_ELEVATED_DELETE_KEY) {
                t->used -= size;
                memmove(p, p + size, t->used - offset);
                return SPECTRANEXT_KEY_OK;
            }
            break;
        }
        offset += size;
    }
    if (r->operation != SPECTRANEXT_CMD_ELEVATED_WRITE_KEY) return SPECTRANEXT_KEY_MISSING;
    size_t size = 3 + name_len + r->length;
    size_t used = t->used - previous + size;
    if (used > CAPACITY - 2) return SPECTRANEXT_KEY_FULL;
    if (r->length > capacity) return SPECTRANEXT_KEY_INVALID;
    uint8_t *p = t->plain + location;
    memmove(p + size, p + previous, t->used - location - previous);
    p[0] = (uint8_t)name_len;
    put16(p+1, r->length);
    memcpy(p+3, r->name, name_len);
    if (r->length) memcpy(p+3+name_len, value, r->length);
    memset(t->plain + used, 0, CAPACITY - used);
    t->used = used;
    return SPECTRANEXT_KEY_OK;
}

/* The native credential store protects this versioned record stream at rest. */
static const uint8_t blob_magic[4] = { 'S', 'V', 'B', 1 };
_Static_assert(VAULT_BLOB_MAX == sizeof(blob_magic) + CAPACITY - 2, "native vault capacity");

static void encode_records(const struct records *t, uint8_t *blob, size_t *length)
{
    memcpy(blob, blob_magic, sizeof(blob_magic));
    memcpy(blob + sizeof(blob_magic), t->plain, t->used);
    *length = sizeof(blob_magic) + t->used;
}

bool vault_modifies(const spectranext_key_request_t *r)
{
    return r->operation == SPECTRANEXT_CMD_ELEVATED_DELETE_KEY ||
           r->operation == SPECTRANEXT_CMD_ELEVATED_WRITE_KEY;
}

void vault_blob_access(uint8_t blob[VAULT_BLOB_MAX], size_t *length, bool missing,
                       const spectranext_key_request_t *r, spectranext_key_response_t *out,
                       uint8_t *value, size_t capacity)
{
    memset(out, 0, sizeof(*out));
    out->result = SPECTRANEXT_KEY_INVALID;
    if (!vault_request_valid(r)) return;
    out->result = SPECTRANEXT_KEY_STORAGE;
    struct records t = {0};
    if (!missing) {
        if (*length < sizeof(blob_magic) || *length > VAULT_BLOB_MAX ||
            memcmp(blob, blob_magic, sizeof(blob_magic))) return;
        t.used = *length - sizeof(blob_magic);
        memcpy(t.plain, blob + sizeof(blob_magic), t.used);
        for (size_t offset = 0; offset < t.used;) {
            size_t size = record_size(t.plain + offset, t.used - offset);
            if (!size) goto done;
            offset += size;
        }
    }
    out->result = process(&t, r, out, value, capacity);
    if (!out->result && vault_modifies(r)) {
        encode_records(&t, blob, length);
        if (!t.used) *length = 0; /* remove the single native item */
    }
done:
    crypto_wipe(&t, sizeof(t));
}

/* Read-only import of a profile written by an older POSIX FuseX. */
bool vault_export_blob(const vault_backend_t *b, uint8_t blob[VAULT_BLOB_MAX], size_t *length)
{
    struct transaction *t = calloc(1, sizeof(*t));
    if (!t) return false;
    bool ok = b->key(b->context, t->key) && load(b, t);
    if (ok) encode_records(&t->records, blob, length);
    crypto_wipe(t, sizeof(*t));
    free(t);
    return ok;
}

void vault_access(const vault_backend_t *b, const spectranext_key_request_t *r,
                  spectranext_key_response_t *out, uint8_t *value, size_t capacity) {
    memset(out, 0, sizeof(*out));
    out->result = SPECTRANEXT_KEY_INVALID;
    if (!vault_request_valid(r)) return;
    struct transaction *t = calloc(1, sizeof(*t));
    if (!t) { out->result = SPECTRANEXT_KEY_STORAGE; return; }
    out->result = SPECTRANEXT_KEY_STORAGE;
    if (b->key(b->context, t->key) && load(b, t)) {
        out->result = process(&t->records, r, out, value, capacity);
        if (!out->result && vault_modifies(r) && !save(b, t)) out->result = SPECTRANEXT_KEY_STORAGE;
    }
    crypto_wipe(t, sizeof(*t));
    free(t);
}
