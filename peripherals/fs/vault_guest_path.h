/* POSIX host operations for a vault-enabled profile. Resolve ordinary links
 * within the XFS mount, then pin each parent by descriptor so a concurrent
 * guest rename cannot redirect the operation into the sibling vault. */
struct guest_location {
    int parent;
    char leaf[NAME_MAX + 1];
};

static int guest_location(const char *path, bool follow, struct guest_location *where)
{
    char root[PATH_MAX], resolved[PATH_MAX], input[PATH_MAX];
    if (!realpath(xfs_base_path, root)) return -1;
    size_t root_len = strlen(root);
    /* A guest root can never be the host filesystem root. */
    if (root_len < 2) { errno = EACCES; return -1; }

    bool existing = follow && realpath(path, resolved);
    if (!existing) {
        if (follow && errno != ENOENT) return -1;
        size_t length = strlen(path);
        if (length >= sizeof(input)) { errno = ENAMETOOLONG; return -1; }
        memcpy(input, path, length + 1);
        while (length > 1 && input[length-1] == '/') input[--length] = 0;
        char *slash = strrchr(input, '/');
        if (!slash) { errno = EACCES; return -1; }
        *slash++ = 0;
        if (!*slash || !strcmp(slash, "..") || !strcmp(slash, ".")) {
            errno = EACCES; return -1;
        }
        if (!realpath(input, resolved)) return -1;
        size_t parent_len = strlen(resolved);
        if (strlen(slash) + parent_len + 2 > sizeof(resolved)) { errno = ENAMETOOLONG; return -1; }
        resolved[parent_len++] = '/';
        strcpy(resolved + parent_len, slash);
    }
    if (strncmp(resolved, root, root_len) || (resolved[root_len] && resolved[root_len] != '/')) {
        errno = EACCES; return -1;
    }
    int fd = open(xfs_base_path, O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    char *part = resolved + root_len;
    if (*part == '/') ++part;
    char *end;
    while ((end = strchr(part, '/'))) {
        *end = 0;
        int next = openat(fd, part, O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        int error = errno;
        close(fd);
        if (next < 0) { errno = error; return -1; }
        fd = next;
        part = end + 1;
    }
    if (strlen(part) > NAME_MAX) { close(fd); errno = ENAMETOOLONG; return -1; }
    strcpy(where->leaf, *part ? part : ".");
    where->parent = fd;
    return 0;
}

static int guest_finish(const struct guest_location *where, int result)
{
    int error = errno;
    close(where->parent);
    errno = error;
    return result;
}

static int guest_open(const char *path, int flags, mode_t mode)
{
    struct guest_location location;
    if (guest_location(path, true, &location)) return -1;
    return guest_finish(&location,openat(location.parent,location.leaf,flags | O_NOFOLLOW | O_CLOEXEC,mode));
}

static DIR *guest_opendir(const char *path)
{
    int fd = guest_open(path,O_RDONLY | O_DIRECTORY,0);
    if (fd < 0) return NULL;
    DIR *dir = fdopendir(fd);
    if (!dir) close(fd);
    return dir;
}

static int guest_mkdir(const char *path, mode_t mode)
{
    struct guest_location location;
    if (guest_location(path,false,&location)) return -1;
    return guest_finish(&location,mkdirat(location.parent,location.leaf,mode));
}

static int guest_unlink(const char *path, int flags)
{
    struct guest_location location;
    if (guest_location(path,false,&location)) return -1;
    return guest_finish(&location,unlinkat(location.parent,location.leaf,flags));
}

static int guest_rename(const char *from, const char *to)
{
    struct guest_location source, target;
    if (guest_location(from,false,&source)) return -1;
    if (guest_location(to,false,&target)) return guest_finish(&source,-1);
    int rc = renameat(source.parent,source.leaf,target.parent,target.leaf);
    guest_finish(&source,rc);
    return guest_finish(&target,rc);
}

static int guest_stat(const char *path, struct stat *info)
{
    struct guest_location location;
    if (guest_location(path,true,&location)) return -1;
    return guest_finish(&location,fstatat(location.parent,location.leaf,info,AT_SYMLINK_NOFOLLOW));
}

static int guest_chdir(const char *path)
{
    int fd = guest_open(path,O_RDONLY | O_DIRECTORY,0);
    if (fd < 0) return -1;
    int result = fchdir(fd);
    int error = errno;
    close(fd);
    errno = error;
    return result;
}
