/* ZIP list/extract using the existing zlib dependency. */
#include "engine.h"
#include "binary_io.h"
#include <stdio.h>


static int field(struct binary_buffer* b, const char* s)
{
    size_t n = strlen(s) + 1;
    if (n > 65535)
        return -1;
    uint8_t len[2] = { (uint8_t)n, (uint8_t)(n >> 8) };
    return append(b, len, 2) || append(b, s, n) ? -1 : 0;
}
static uint16_t u16(const uint8_t* p) { return p[0] | ((uint16_t)p[1] << 8); }
static uint32_t u32(const uint8_t* p) { return u16(p) | ((uint32_t)u16(p + 2) << 16); }
static uint32_t crc32_bytes(const uint8_t* p, size_t n)
{
    uint32_t c = ~0u;
    while (n--)
    {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ ((0u - (c & 1u)) & 0xedb88320u);
    }
    return ~c;
}
/* ZIP list: LE strings [count, name, size, ...]. Extract by exact member name.
 * ZIP64, spanning, encryption and methods other than STORE/DEFLATE are rejected.
 * Caller controls destination; archive names are never used as output paths. */
int engine_zip_call(const char* input, const char* output, int argc, char* argv[])
{
    struct binary_buffer b = { .limit = BINARY_LIMIT }, out = { .limit = (1024u * 1024u) };
    int rc = -3;
    if (argc < 2 || argc > 3
        || (!strcmp(argv[1], "extract") ? argc != 3 : strcmp(argv[1], "list") || argc != 2))
        return -3;
    if ((rc = read_file(input, &b)))goto done;
    rc = -3;
    if (b.size < 22)
        goto done;
    size_t e = b.size - 22, low = b.size > 65557 ? b.size - 65557 : 0;
    for (;;)
    {
        if (u32(b.data + e) == 0x06054b50 && e + 22 + u16(b.data + e + 20) == b.size)
            break;
        if (e == low)
            goto done;
        --e;
    }
    uint8_t* end = b.data + e;
    uint16_t count = u16(end + 10);
    size_t pos = u32(end + 16), cdsize = u32(end + 12);
    if (u16(end + 4) || u16(end + 6) || u16(end + 8) != count || count == 65535 || pos > e
        || cdsize > e - pos)
        goto done;
    size_t cdend = pos + cdsize;
    char number[24];
    snprintf(number, sizeof number, "%u", count);
    if (field(&out, number))
        goto done;
    int found = 0;
    for (unsigned i = 0; i < count; i++)
    {
        if (pos > cdend || cdend - pos < 46 || u32(b.data + pos) != 0x02014b50)
            goto done;
        uint8_t* p = b.data + pos;
        size_t nl = u16(p + 28), extra = u16(p + 30), comment = u16(p + 32);
        uint32_t packed = u32(p + 20), size = u32(p + 24), offset = u32(p + 42);
        uint16_t flags = u16(p + 8), method = u16(p + 10);
        if (!nl || nl > 1023 || nl + extra + comment > cdend - pos - 46 || u16(p + 34)
            || memchr(p + 46, 0, nl))
            goto done;
        char name[1024];
        memcpy(name, p + 46, nl);
        name[nl] = 0;
        if (argc == 2)
        {
            snprintf(number, sizeof number, "%lu", (unsigned long)size);
            if (field(&out, name) || field(&out, number))
                goto done;
        }
        else if (!strcmp(name, argv[2]))
        {
            if (found++ || (flags & 1) || size > BINARY_LIMIT || packed > BINARY_LIMIT
                || (method != 0 && method != 8) || offset > b.size || b.size - offset < 30)
                goto done;
            uint8_t* local = b.data + offset;
            if (u32(local) != 0x04034b50 || u16(local + 8) != method || u16(local + 6) != flags)
                goto done;
            size_t header = 30u + u16(local + 26) + u16(local + 28);
            if (header > b.size - offset || packed > b.size - offset - header || u16(local + 26) != nl
                || memcmp(local + 30, name, nl))
                goto done;
            uint8_t* decoded = engine_binary_alloc(size ? size : 1);
            if (!decoded)
            {
                rc = -2;
                goto done;
            }
            int ok = 0;
            if (method == 0)
            {
                if (packed == size)
                {
                    memcpy(decoded, local + header, size);
                    ok = 1;
                }
            }
            else {
                ok = engine_binary_inflate(decoded, size, local + header, packed);
            }
            if (ok)
                ok = crc32_bytes(decoded, size) == u32(p + 16);
            if (ok)
            {
                engine_binary_free(out.data);
                out.data=decoded;out.size=size;out.capacity=size;out.limit=BINARY_LIMIT;
                decoded=NULL;
            }
            engine_binary_free(decoded);
            if (!ok)
                goto done;
        }
        pos += 46 + nl + extra + comment;
    }
    if (pos != cdend || (argc == 3 && !found))
        goto done;
    rc = write_file(output, out.data, out.size);
done:
    engine_binary_free(b.data);
    engine_binary_free(out.data);
    return rc;
}
