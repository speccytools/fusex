#pragma once

#include "http_cookie.h"
#include "httpc.h"

/* At most one idle connection across ALL mounts. Entries and origin strings
 * live in PSRAM on RP2350. Active leases are never shared or evicted. */
#define HTTP_CONNECTION_IDLE_MAX 1
#define HTTP_CONNECTION_IDLE_SECONDS 15
struct http_connection {
    struct http_cookie_jar *owner;
    void *socket;
    uint32_t idle_since;
    unsigned short port;
    int tls;
    char host[256];
};
static struct http_connection *http_idle[HTTP_CONNECTION_IDLE_MAX];
#ifdef PICO_ON_DEVICE
static http_cookie_mutex_t http_pool_mutex;
static void http_pool_lock(void) {
    taskENTER_CRITICAL();
    if (!http_pool_mutex.handle) http_cookie_mutex_init(&http_pool_mutex);
    taskEXIT_CRITICAL();
    http_cookie_mutex_lock(&http_pool_mutex);
}
#else
static http_cookie_mutex_t http_pool_mutex = PTHREAD_MUTEX_INITIALIZER;
static void http_pool_lock(void) { http_cookie_mutex_lock(&http_pool_mutex); }
#endif
static uint32_t http_connection_now(void) {
#ifdef PICO_ON_DEVICE
    return (uint32_t)pdTICKS_TO_MS(xTaskGetTickCount());
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
#endif
}
static void http_pool_unlock(void) { http_cookie_mutex_unlock(&http_pool_mutex); }
static void http_connection_destroy(struct http_connection *c) {
    if (!c) return;
    if (c->socket) sck_http_close(NULL, c->socket);
    http_cookie_free(c);
}
/* Detach under the lock, close outside it. Checkout and unmount cannot race
 * an expired socket back into use. Never close an active lease. */
static void http_connection_expire(void) {
    struct http_connection *old = NULL;
    http_pool_lock();
    if (http_idle[0] && (uint32_t)(http_connection_now() - http_idle[0]->idle_since)
            >= HTTP_CONNECTION_IDLE_SECONDS * 1000u) {
        old = http_idle[0];
        http_idle[0] = NULL;
    }
    http_pool_unlock();
    http_connection_destroy(old);
}
#ifdef PICO_ON_DEVICE
static void http_connection_reaper(void *unused) {
    (void)unused;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(250));
        http_connection_expire();
    }
}
#else
static void *http_connection_reaper(void *unused) {
    (void)unused;
    for (;;) {
        struct timespec delay = {0, 250000000};
        nanosleep(&delay, NULL);
        http_connection_expire();
    }
    return NULL;
}
#endif
/* Called with the pool lock held. If a worker cannot be created, disable
 * retention for this return rather than leaving an unbounded idle socket. */
static int http_connection_start_reaper(void) {
    static int started;
    if (started) return 1;
#ifdef PICO_ON_DEVICE
    /* Stacks must be SRAM. Allocate on first use rather than consume the
     * firmware's small static RAM margin; FreeRTOS uses static task creation. */
    struct task_memory { StaticTask_t task; StackType_t stack[512]; };
    struct task_memory *memory = malloc(sizeof *memory);
    if (!memory) return 0;
    started = xTaskCreateStatic(http_connection_reaper, "http_idle", 512, NULL,
                                tskIDLE_PRIORITY + 1, memory->stack, &memory->task) != NULL;
    if (!started) free(memory);
#else
    pthread_t thread;
    pthread_attr_t attr;
    if (pthread_attr_init(&attr)) return 0;
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    started = pthread_create(&thread, &attr, http_connection_reaper, NULL) == 0;
    pthread_attr_destroy(&attr);
#endif
    return started;
}
static void http_connection_forget(struct http_cookie_jar *owner) {
    struct http_connection *old[HTTP_CONNECTION_IDLE_MAX] = {0};
    http_pool_lock();
    for (unsigned i=0;i<HTTP_CONNECTION_IDLE_MAX;i++)
        if (http_idle[i] && http_idle[i]->owner==owner) {
            old[i]=http_idle[i];http_idle[i]=NULL;
        }
    http_pool_unlock();
    for (unsigned i=0;i<HTTP_CONNECTION_IDLE_MAX;i++) http_connection_destroy(old[i]);
}
static void *http_connection_checkout(httpc_options_t *o, const char *host,
                                     unsigned short port, int tls) {
    o->connection_reusable=0;o->connection_reused=0;o->connection_lease=NULL;
    if (!o->keepalive || !o->cookies || strlen(host)>=256) return NULL;
    struct http_connection *c=NULL, *old[HTTP_CONNECTION_IDLE_MAX]={0};
    uint32_t now=http_connection_now();
    http_pool_lock();
    for (unsigned i=0;i<HTTP_CONNECTION_IDLE_MAX;i++) {
        struct http_connection *e=http_idle[i];
        if (!e) continue;
        if ((uint32_t)(now-e->idle_since)>=HTTP_CONNECTION_IDLE_SECONDS*1000u) {
            old[i]=e;http_idle[i]=NULL;
        } else if (!c && e->owner==o->cookies && e->port==port && e->tls==tls && !strcasecmp(e->host,host)) {
            c=e;http_idle[i]=NULL;
        }
    }
    /* Reserve room for a fresh transport before opening it: RP socket slots
     * are scarce. Evict an idle socket, never somebody else's active lease. */
    if (!c && http_idle[0]) {
        old[0]=http_idle[0];http_idle[0]=NULL;
    }
    http_pool_unlock();
    for (unsigned i=0;i<HTTP_CONNECTION_IDLE_MAX;i++) http_connection_destroy(old[i]);
    if (c) o->connection_reused=1;
    else {
        c=http_cookie_alloc(sizeof *c);
        if (!c) return NULL; /* Pool allocation is optional. */
        c->owner=o->cookies;c->port=port;c->tls=tls;strcpy(c->host,host);
    }
    http_cookie_mutex_lock(&o->cookies->lock);
    o->cookies->transport_cleanup=http_connection_forget;
    http_cookie_mutex_unlock(&o->cookies->lock);
    o->connection_lease=c;
    return c->socket;
}
/* Returns true when this function consumed ownership, including failed opens. */
static int http_connection_return(httpc_options_t *o, void *socket) {
    struct http_connection *c=o ? o->connection_lease : NULL;
    if (!c) return 0;
    o->connection_lease=NULL;c->socket=socket;
    if (!socket || !o->connection_reusable) { http_connection_destroy(c);return 1; }
    c->idle_since=http_connection_now();
    http_pool_lock();
    if (!http_connection_start_reaper()) {
        http_pool_unlock();
        http_connection_destroy(c);
        return 1;
    }
    unsigned slot=0;
    for (unsigned i=0;i<HTTP_CONNECTION_IDLE_MAX;i++) {
        if (!http_idle[i]) {slot=i;break;}
        if (http_idle[i]->idle_since<http_idle[slot]->idle_since) slot=i;
    }
    struct http_connection *old=http_idle[slot];http_idle[slot]=c;
    http_pool_unlock();
    http_connection_destroy(old);
    return 1;
}
