#pragma once

#include <stddef.h>
#include <stdint.h>

#define XFS_HTTPS_HTTP_OK 0
struct http_cookie_jar;

void* xfs_https_alloc(size_t size);
void* xfs_https_calloc(size_t count, size_t size);
void* xfs_https_realloc(void* ptr, size_t size);
void xfs_https_free(void* ptr);

char* xfs_https_index_buffer_acquire(size_t* out_size);
void xfs_https_index_buffer_release(char* buffer);

int xfs_https_http_get_buffer(struct http_cookie_jar* cookies, const char* url, char* buffer, size_t* length);
int xfs_https_http_head(struct http_cookie_jar* cookies, const char* url);
int xfs_https_http_response(void);

/* Blocking, single-attempt HTTP request. The caller supplies parsed header lines and
 * body bytes; response ownership transfers to the caller on success.
 * HTTP failures are -status; local failures use XFS_ERR_* codes. */
int xfs_https_http_exchange(int get, struct http_cookie_jar* cookies, const char* url, char** headers, int count,
    const unsigned char* body, size_t size, unsigned char** response,
    size_t* response_size, int discard);
