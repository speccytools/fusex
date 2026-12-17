#include "config.h"
#include "compat.h"
#include "vault_native.h"
#include "peripherals/nic/vault/vendor/monocypher.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

struct compat_vault {
    int dir, slots;
    char id[100];
};

static int open_private(int dir, const char *name, int flags)
{
    int fd = openat(dir, name, flags | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        return -1;
    struct stat s;
    if (!fstat(fd, &s) && S_ISREG(s.st_mode) && s.st_uid == geteuid() && !(s.st_mode & 0077) &&
        s.st_nlink == 1)
        return fd;
    close(fd);
    errno = EACCES;
    return -1;
}

static bool read_at(int fd, uint8_t *data, size_t size, off_t offset)
{
    while (size) {
        ssize_t n = pread(fd, data, size, offset);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        data += n;
        offset += n;
        size -= (size_t)n;
    }
    return true;
}

/* Salt prevents directory inode reuse from inheriting another profile's secrets.
   Binding it to the directory also keeps copied profiles and their locks independent. */
static bool profile_id(compat_vault *v, const struct stat *dir, bool create)
{
    uint8_t salt[16];
    int fd = open_private(v->dir, "profile-id", O_RDONLY);
    if (fd < 0) {
        if (errno != ENOENT)
            return false;
        if (!create)
            return true;
        fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd < 0)
            return false;
        ssize_t count;
        do {
            count = read(fd, salt, sizeof(salt));
        } while (count < 0 && errno == EINTR);
        close(fd);
        if (count != sizeof(salt))
            return false;
        if (unlinkat(v->dir, "profile-id.new", 0) && errno != ENOENT)
            return false;
        fd = open_private(v->dir, "profile-id.new", O_WRONLY | O_CREAT | O_EXCL);
        if (fd < 0)
            return false;
        bool saved = write(fd, salt, sizeof(salt)) == sizeof(salt) && !fsync(fd) &&
                     !renameat(v->dir, "profile-id.new", v->dir, "profile-id") && !fsync(v->dir);
        close(fd);
        if (!saved)
            return false;
    } else {
        struct stat st;
        bool valid = !fstat(fd, &st) && st.st_size == sizeof(salt) && read_at(fd, salt, sizeof(salt), 0);
        close(fd);
        if (!valid)
            return false;
    }
    /* dev_t can change when a volume is remounted. The random salt and inode
       are sufficient to distinguish separately created vaults. */
    size_t off = (size_t)snprintf(v->id, sizeof(v->id), "%jx-", (uintmax_t)dir->st_ino);
    for (unsigned i = 0; i < sizeof(salt); ++i)
        snprintf(v->id + off + 2 * i, 3, "%02x", salt[i]);
    return true;
}

unsigned compat_vault_open(bool create, compat_vault **out)
{
    const char *root = compat_get_config_path();
    if (!root || root[0] != '/')
        return SPECTRANEXT_KEY_STORAGE;
    int parent = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent < 0)
        return SPECTRANEXT_KEY_STORAGE;
    if (create && mkdirat(parent, "vault", 0700) && errno != EEXIST) {
        close(parent);
        return SPECTRANEXT_KEY_STORAGE;
    }
    int fd = openat(parent, "vault", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    int error = errno;
    close(parent);
    if (fd < 0)
        return !create && error == ENOENT ? SPECTRANEXT_KEY_MISSING : SPECTRANEXT_KEY_STORAGE;
    struct stat st;
    if (fstat(fd, &st) || st.st_uid != geteuid() || (st.st_mode & 0077) || flock(fd, LOCK_EX)) {
        close(fd);
        return SPECTRANEXT_KEY_STORAGE;
    }
    compat_vault *v = calloc(1, sizeof(*v));
    if (!v) {
        close(fd);
        return SPECTRANEXT_KEY_STORAGE;
    }
    v->dir = fd;
    v->slots = open_private(fd, "slots", O_RDONLY);
    if ((v->slots < 0 && errno != ENOENT) || (v->slots >= 0 && flock(v->slots, LOCK_EX)) ||
        !profile_id(v, &st, create)) {
        compat_vault_close(v);
        return SPECTRANEXT_KEY_STORAGE;
    }
    *out = v;
    return SPECTRANEXT_KEY_OK;
}

void compat_vault_close(compat_vault *v)
{
    if (v->slots >= 0)
        close(v->slots);
    close(v->dir);
    free(v);
}

static bool legacy_key(void *ctx, uint8_t out[32])
{
    compat_vault *v = ctx;
    int fd = open_private(v->dir, "device.key", O_RDONLY);
    if (fd < 0)
        return false;
    struct stat st;
    bool ok = !fstat(fd, &st) && st.st_size == 32 && read_at(fd, out, 32, 0);
    close(fd);
    return ok;
}

static bool legacy_read(void *ctx, unsigned slot, uint8_t out[VAULT_SLOT_SIZE])
{
    compat_vault *v = ctx;
    off_t offset = slot * VAULT_SLOT_SIZE;
    struct stat st;
    if (fstat(v->slots, &st) || st.st_size > 2 * VAULT_SLOT_SIZE)
        return false;
    memset(out, 255, VAULT_SLOT_SIZE);
    if (offset >= st.st_size)
        return true;
    size_t n = (size_t)(st.st_size - offset);
    return read_at(v->slots, out, n < VAULT_SLOT_SIZE ? n : VAULT_SLOT_SIZE, offset);
}

unsigned compat_vault_load(compat_vault *v, uint8_t blob[VAULT_BLOB_MAX], size_t *length)
{
    unsigned status = v->id[0] ? compat_vault_native_load(v->id, blob, length) : SPECTRANEXT_KEY_MISSING;
    if (status != SPECTRANEXT_KEY_MISSING || v->slots < 0)
        return status;
    struct stat st;
    if (fstat(v->slots, &st))
        return SPECTRANEXT_KEY_STORAGE;
    if (!st.st_size)
        return SPECTRANEXT_KEY_MISSING;
    vault_backend_t legacy = {.context = v, .read = legacy_read, .key = legacy_key};
    return vault_export_blob(&legacy, blob, length) ? SPECTRANEXT_KEY_OK : SPECTRANEXT_KEY_STORAGE;
}

unsigned compat_vault_replace(compat_vault *v, const uint8_t *blob, size_t length)
{
    if (!v->id[0]) {
        struct stat st;
        if (fstat(v->dir, &st) || !profile_id(v, &st, true))
            return SPECTRANEXT_KEY_STORAGE;
    }
    /* For a last-key deletion during import, first commit the encoded empty
       header so interruption cannot resurrect an old record. */
    bool retiring_empty = !length && v->slots >= 0;
    unsigned status = compat_vault_native_replace(v->id, blob, retiring_empty ? 4 : length);
    if (status == SPECTRANEXT_KEY_OK && v->slots >= 0) {
        if (unlinkat(v->dir, "device.key", 0) && errno != ENOENT)
            return SPECTRANEXT_KEY_STORAGE;
        if (unlinkat(v->dir, "slots", 0) || fsync(v->dir))
            return SPECTRANEXT_KEY_STORAGE;
        if (retiring_empty)
            status = compat_vault_native_replace(v->id, NULL, 0);
    }
    if (status == SPECTRANEXT_KEY_OK && !length && (unlinkat(v->dir, "profile-id", 0) || fsync(v->dir)))
        return SPECTRANEXT_KEY_STORAGE;
    return status;
}
