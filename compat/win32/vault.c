#include "../vault.h"
#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

struct compat_vault {
    wchar_t *dir;
    HANDLE directory, lock;
};

static wchar_t *child(const wchar_t *parent, const wchar_t *name)
{
    size_t n = wcslen(parent) + wcslen(name) + 2;
    wchar_t *path = calloc(n, sizeof(*path));
    if (path)
        swprintf(path, n, L"%ls\\%ls", parent, name);
    return path;
}

static unsigned file_status(DWORD err)
{
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
        return SPECTRANEXT_KEY_MISSING;
    if (err == ERROR_ACCESS_DENIED || err == ERROR_NO_SUCH_LOGON_SESSION)
        return SPECTRANEXT_KEY_UNAVAILABLE;
    return SPECTRANEXT_KEY_STORAGE;
}

static HANDLE open_file(const compat_vault *v, const wchar_t *name, DWORD access, DWORD mode, DWORD share)
{
    wchar_t *path = child(v->dir, name);
    if (!path) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_HANDLE_VALUE;
    }
    HANDLE file = CreateFileW(path, access, share, NULL, mode, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    DWORD error = GetLastError();
    free(path);
    if (file != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION info;
        if (!GetFileInformationByHandle(file, &info) || info.nNumberOfLinks != 1 ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
            CloseHandle(file);
            file = INVALID_HANDLE_VALUE;
            error = ERROR_ACCESS_DENIED;
        }
    }
    SetLastError(error);
    return file;
}

unsigned compat_vault_open(bool create, compat_vault **out)
{
    const wchar_t *root = _wgetenv(L"LOCALAPPDATA");
    if (!root || !*root)
        return SPECTRANEXT_KEY_UNAVAILABLE;
    compat_vault *v = calloc(1, sizeof(*v));
    if (!v)
        return SPECTRANEXT_KEY_STORAGE;
    v->directory = v->lock = INVALID_HANDLE_VALUE;
    v->dir = child(root, L"FuseX-Vault");
    unsigned status = SPECTRANEXT_KEY_STORAGE;
    if (!v->dir)
        goto fail;
    if (create && !CreateDirectoryW(v->dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        goto fail;
    v->directory =
        CreateFileW(v->dir, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (v->directory == INVALID_HANDLE_VALUE) {
        status = file_status(GetLastError());
        goto fail;
    }
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(v->directory, &info) ||
        !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        goto fail;
    v->lock =
        open_file(v, L"lock", GENERIC_READ | GENERIC_WRITE, OPEN_ALWAYS, FILE_SHARE_READ | FILE_SHARE_WRITE);
    if (v->lock == INVALID_HANDLE_VALUE)
        goto fail;
    OVERLAPPED range = {0};
    if (!LockFileEx(v->lock, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &range))
        goto fail;
    *out = v;
    return SPECTRANEXT_KEY_OK;
fail:
    compat_vault_close(v);
    return status;
}

void compat_vault_close(compat_vault *v)
{
    if (v->lock != INVALID_HANDLE_VALUE)
        CloseHandle(v->lock);
    if (v->directory != INVALID_HANDLE_VALUE)
        CloseHandle(v->directory);
    free(v->dir);
    free(v);
}

unsigned compat_vault_load(compat_vault *v, uint8_t blob[VAULT_BLOB_MAX], size_t *length)
{
    HANDLE file = open_file(v, L"vault.dat", GENERIC_READ, OPEN_EXISTING, FILE_SHARE_READ);
    if (file == INVALID_HANDLE_VALUE)
        return file_status(GetLastError());
    unsigned status = SPECTRANEXT_KEY_STORAGE;
    LARGE_INTEGER size;
    DATA_BLOB encoded = {0}, decoded = {0};
    DWORD n;
    /* DPAPI adds provider metadata. Bound untrusted input before allocation. */
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > VAULT_BLOB_MAX + 65536)
        goto done;
    encoded.cbData = (DWORD)size.QuadPart;
    encoded.pbData = malloc(encoded.cbData);
    if (!encoded.pbData || !ReadFile(file, encoded.pbData, encoded.cbData, &n, NULL) || n != encoded.cbData)
        goto done;
    if (!CryptUnprotectData(&encoded, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &decoded))
        goto done;
    if (decoded.cbData <= VAULT_BLOB_MAX) {
        memcpy(blob, decoded.pbData, decoded.cbData);
        *length = decoded.cbData;
        status = SPECTRANEXT_KEY_OK;
    }
    SecureZeroMemory(decoded.pbData, decoded.cbData);
    LocalFree(decoded.pbData);
done:
    free(encoded.pbData);
    CloseHandle(file);
    return status;
}

unsigned compat_vault_replace(compat_vault *v, const uint8_t *blob, size_t length)
{
    unsigned status = SPECTRANEXT_KEY_STORAGE;
    wchar_t *dest = child(v->dir, L"vault.dat"), *tmp = child(v->dir, L"pending");
    DATA_BLOB input = {(DWORD)length, (BYTE *)blob}, output = {0};
    if (!dest || !tmp)
        goto done;
    if (!length) {
        if (DeleteFileW(dest) || GetLastError() == ERROR_FILE_NOT_FOUND)
            status = SPECTRANEXT_KEY_OK;
        goto done;
    }
    if (!CryptProtectData(&input, L"FuseX vault", NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &output))
        goto done;
    if (!DeleteFileW(tmp) && GetLastError() != ERROR_FILE_NOT_FOUND)
        goto done;
    HANDLE file = open_file(v, L"pending", GENERIC_WRITE, CREATE_NEW, 0);
    if (file == INVALID_HANDLE_VALUE)
        goto done;
    DWORD n;
    bool ok = WriteFile(file, output.pbData, output.cbData, &n, NULL) && n == output.cbData &&
              FlushFileBuffers(file);
    CloseHandle(file);
    if (ok && MoveFileExW(tmp, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        status = SPECTRANEXT_KEY_OK;
    else
        DeleteFileW(tmp);
done:
    if (output.pbData)
        LocalFree(output.pbData);
    free(tmp);
    free(dest);
    return status;
}
