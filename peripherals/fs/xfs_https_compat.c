#include "config.h"

#include "xfs_https_compat.h"

#include <string.h>

#include "libspectrum.h"
#include "../http/httpc.h"
#include "../http/http_sck.h"

void* xfs_https_alloc(size_t size) { return libspectrum_malloc(size); }

void* xfs_https_calloc(size_t count, size_t size)
{
    void *ptr = libspectrum_malloc(count * size);
    if (ptr) memset(ptr, 0, count * size);
    return ptr;
}

void* xfs_https_realloc(void* ptr, size_t size) { return libspectrum_realloc(ptr, size); }
void xfs_https_free(void* ptr) { libspectrum_free(ptr); }

char* xfs_https_index_buffer_acquire(size_t* out_size)
{
    if (!out_size) return NULL;
    *out_size = 2048;
    return libspectrum_malloc(*out_size);
}

void xfs_https_index_buffer_release(char* buffer) { libspectrum_free(buffer); }

static _Thread_local int last_response;

int xfs_https_http_get_buffer(struct http_cookie_jar* cookies, const char* url, char* buffer, size_t* length)
{
    httpc_options_t options;
    sck_http_options_init(&options);options.cookies=cookies;options.keepalive=cookies!=NULL;
    int rc=httpc_get_buffer(&options,url,buffer,length);
    last_response=options.response;return rc;
}

int xfs_https_http_head(struct http_cookie_jar* cookies, const char* url) {
    httpc_options_t options;
    sck_http_options_init(&options);options.cookies=cookies;options.keepalive=cookies!=NULL;
    int rc=httpc_head(&options,url);last_response=options.response;return rc;
}
int xfs_https_http_response(void) { return last_response; }

#include "xfs.h"

#define POST_RESPONSE_LIMIT (256u * 1024u)
struct post_exchange {
    const unsigned char* body;
    size_t size, used;
    unsigned char* response;
    int discard, error;
};
static int post_send(void* context, unsigned char* buffer, size_t size, size_t pos, size_t total)
{
    (void)total;
    struct post_exchange* p = context;
    if (pos >= p->size) return 0;
    if (size > p->size - pos) size = p->size - pos;
    memcpy(buffer, p->body + pos, size);
    return (int)size;
}
static int post_receive(void* context, unsigned char* buffer, size_t size, size_t pos, size_t total)
{
    (void)pos; (void)total;
    struct post_exchange* p = context;
    if (p->discard) return -1; /* Headers suffice for close; do not drain the body. */
    if (size > POST_RESPONSE_LIMIT - p->used) {p->error=XFS_ERR_FBIG;return -1;}
    unsigned char* data=xfs_https_realloc(p->response,p->used+size);
    if (!data && size) {p->error=XFS_ERR_NOMEM;return -1;}
    p->response=data;
    if(size)memcpy(data+p->used,buffer,size);
    p->used+=size;
    return 0;
}
int xfs_https_http_exchange(int get, struct http_cookie_jar* cookies, const char* url, char** headers, int count,
    const unsigned char* body, size_t size, unsigned char** response,
    size_t* response_size, int discard)
{
    struct post_exchange p={.body=body,.size=size,.discard=discard};
    httpc_options_t options;
    sck_http_options_init(&options);
    options.cookies=cookies;options.keepalive=cookies!=NULL;
    options.open=sck_http_open_bounded;
    options.context=&p; /* Enables bounded send/receive as well as connect/TLS. */
    options.argc=count;options.argv=headers;options.receive_buffer_size=4096;
    int rc=get ? httpc_get_exchange(&options,url,post_receive,&p) :
                 httpc_post_exchange(&options,url,post_send,&p,post_receive,&p);
    if(options.response>=300 && options.response<=599)rc=-options.response;
    else if(options.response>=200 && options.response<300 && discard)rc=0;
    else if(p.error)rc=p.error;
    else if(rc || options.response<200 || options.response>=300)rc=XFS_ERR_IO;
    if(rc)xfs_https_free(p.response);
    else {*response=p.response;*response_size=p.used;}
    return rc;
}
