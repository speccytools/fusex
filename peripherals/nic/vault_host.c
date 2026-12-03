#include "config.h"
#include "vault_host.h"
#include "vault/vendor/monocypher.h"
#include "compat.h"
#include <string.h>

#if defined(HAVE_UNISTD_H) && !defined(WIN32)
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

struct profile { int dir, db; };

static bool transfer(int fd, void *buffer, size_t size, off_t offset, bool write_data) {
    uint8_t *p = buffer;
    while (size) {
        ssize_t n = write_data ? pwrite(fd,p,size,offset) : pread(fd,p,size,offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        size -= (size_t)n;
        p += n;
        offset += n;
    }
    return true;
}

static bool random_bytes(void *context, uint8_t *out, size_t n) {
    (void)context;
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    while (n) {
        ssize_t count = read(fd, out, n);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        out += count;
        n -= (size_t)count;
    }
    close(fd);
    return n == 0;
}

static int private_file(int dir, const char *name, int flags) {
    int fd = openat(dir,name,flags | O_CLOEXEC | O_NOFOLLOW,0600);
    if (fd < 0) return -1;
    struct stat st;
    if (!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
        !(st.st_mode & 0077) && st.st_nlink == 1) return fd;
    close(fd);
    errno = EACCES;
    return -1;
}

static bool device_key(void *ctx, uint8_t out[32]) {
    struct profile *p = ctx;
    int fd = private_file(p->dir,"device.key",O_RDONLY);
    if (fd >= 0) {
        struct stat st;
        bool ok = !fstat(fd,&st) && st.st_size == 32 && transfer(fd,out,32,0,false);
        close(fd);
        return ok;
    }
    struct stat db;
    if (errno != ENOENT || fstat(p->db,&db) || db.st_size || !random_bytes(ctx,out,32))
        return false;
    /* The DB lock serializes creators. A power cut while creating the root
     * key leaves only a disposable temporary file and an empty database. */
    if (unlinkat(p->dir,"device.key.new",0) && errno != ENOENT) return false;
    fd = private_file(p->dir,"device.key.new",O_CREAT | O_EXCL | O_WRONLY);
    if (fd < 0) return false;
    bool ok = transfer(fd,out,32,0,true) && !fsync(fd) &&
              !renameat(p->dir,"device.key.new",p->dir,"device.key") && !fsync(p->dir);
    close(fd);
    return ok;
}

static bool read_slot(void *ctx, unsigned slot, uint8_t out[VAULT_SLOT_SIZE]) {
    struct profile *p = ctx;
    struct stat st;
    if (fstat(p->db,&st)) return false;
    size_t off = slot * VAULT_SLOT_SIZE;
    memset(out,0xff,VAULT_SLOT_SIZE);
    if ((off_t)off >= st.st_size) return true;
    size_t n = (size_t)st.st_size-off;
    return transfer(p->db,out,n > VAULT_SLOT_SIZE ? VAULT_SLOT_SIZE : n,off,false);
}
static bool program(void *ctx, unsigned slot, unsigned off, const uint8_t *buf, size_t n) {
    struct profile *p = ctx;
    return slot < 2 && off <= VAULT_SLOT_SIZE && n <= VAULT_SLOT_SIZE-off &&
        transfer(p->db,(void *)buf,n,slot*VAULT_SLOT_SIZE+off,true) && !fsync(p->db);
}
static bool erase(void *ctx, unsigned slot) {
    uint8_t blank[VAULT_SLOT_SIZE];
    memset(blank,0xff,sizeof(blank));
    return program(ctx,slot,0,blank,sizeof(blank));
}
#endif

void vault_host_access(const spectranext_key_request_t *r, spectranext_key_response_t *out,
                       uint8_t *value, size_t capacity) {
    memset(out,0,sizeof(*out));
    out->result = SPECTRANEXT_KEY_STORAGE;
#if defined(HAVE_UNISTD_H) && !defined(WIN32)
    const char *path = compat_get_config_path();
    if (!path || path[0] != '/') return;
    int parent = open(path,O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent < 0) return;
    if (mkdirat(parent,"vault",0700) && errno != EEXIST) { close(parent); return; }
    struct profile p;
    p.dir = openat(parent,"vault",O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(parent);
    if (p.dir < 0) return;
    struct stat st;
    if (!fstat(p.dir,&st) && st.st_uid == geteuid() && !(st.st_mode & 0077)) {
        p.db = private_file(p.dir,"slots",O_RDWR | O_CREAT);
        if (p.db >= 0) {
            if (!flock(p.db,LOCK_EX)) {
                vault_backend_t backend = { &p, read_slot, erase, program, device_key, random_bytes };
                vault_access(&backend,r,out,value,capacity);
            }
            close(p.db);
        }
    }
    close(p.dir);
#else
    (void)r; (void)value; (void)capacity;
    out->result = SPECTRANEXT_KEY_UNAVAILABLE;
#endif
}
