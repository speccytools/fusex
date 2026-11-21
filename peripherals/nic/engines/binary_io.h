#pragma once
/* Bounded file buffers shared by the generic image and ZIP engines. */
#include "engine_fs.h"
#include "engine_compat.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define BINARY_LIMIT (4u * 1024u * 1024u)

struct binary_buffer
{
    uint8_t* data;
    size_t size, capacity, limit;
};
static inline int append(struct binary_buffer* b, const void* data, size_t n)
{
    if (n > b->limit - b->size)
        return -1;
    if (b->size + n + 1 > b->capacity)
    {
        size_t cap = b->capacity ? b->capacity * 2 : 4096;
        if (cap < b->size + n + 1)
            cap = b->size + n + 1;
        if (cap > b->limit + 1)
            cap = b->limit + 1;
        void* p = engine_binary_realloc(b->data, cap);
        if (!p && cap > b->size + n + 1) {
            cap=b->size+n+1;
            p=engine_binary_realloc(b->data,cap);
        }
        if (!p)
            return -1;
        b->data = p;
        b->capacity = cap;
    }
    memcpy(b->data + b->size, data, n);
    b->size += n;
    b->data[b->size] = 0;
    return 0;
}
static inline int read_file(const char* spec, struct binary_buffer* b)
{
    int index;
    const char* path;
    struct xfs_handle_t h = { 0 };
    struct xfs_engine_mount_t* m = NULL;
    if (engine_fs_parse_mount_spec(spec, &index, &path))return -2;
    int opened = engine_fs_open_read(index, path, &h, &m);
    if (opened)return opened == ENGINE_FS_RATE_LIMIT ? opened : -2;
    uint8_t* buf = engine_read_buffer();
    int rc = 0;
    for (;;)
    {
        int32_t n = m->engine->read(m, &h, buf, 4096);
        if (n < 0)
        {
            rc = n == -429 ? ENGINE_FS_RATE_LIMIT : -2;
            break;
        }
        if (!n)
            break;
        if (append(b, buf, (size_t)n))
        {
            rc = -2;
            break;
        }
    }
    engine_fs_close(m, &h);
    return rc;
}

static inline int write_file(const char* name, const void* data, size_t size)
{
    struct xfs_engine_mount_t m = { 0 };
    struct xfs_handle_t h = { 0 };
    int rc = -2;
    if (!name || !*name || strchr(name, ':'))
        return -3;
    if (engine_fs_ram_mount(&m))
        return -2;
    rc = -2;
    if (!engine_fs_ram_open_write(&m, &h, name))
    {
        rc = m.engine->write(&m, &h, data, (uint32_t)size) == (int32_t)size ? 0 : -2;
        if (m.engine->close(&m, &h) != XFS_ERR_OK)
            rc = -2;
        m.engine->free_handle(&m, &h);
        if (rc)
            m.engine->unlink(&m, name);
    }
    m.engine->unmount(m.engine, &m);
    return rc;
}
