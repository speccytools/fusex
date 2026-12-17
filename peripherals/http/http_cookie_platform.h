#pragma once
#include <pthread.h>
#include <stdlib.h>
typedef pthread_mutex_t http_cookie_mutex_t;
static inline int http_cookie_mutex_init(http_cookie_mutex_t *m) { return pthread_mutex_init(m,NULL); }
#define http_cookie_mutex_lock pthread_mutex_lock
#define http_cookie_mutex_unlock pthread_mutex_unlock
#define http_cookie_mutex_destroy pthread_mutex_destroy
static inline void *http_cookie_alloc(size_t n) { return calloc(1,n); }
#define http_cookie_free free
