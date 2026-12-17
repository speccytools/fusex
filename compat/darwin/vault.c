#include "../unix/vault_native.h"
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <string.h>

static CFMutableDictionaryRef query_for(const char *id) CF_RETURNS_RETAINED
{
    CFMutableDictionaryRef q =
        CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef account = CFStringCreateWithCString(NULL, id, kCFStringEncodingUTF8);
    if (!q || !account) {
        if (q)
            CFRelease(q);
        if (account)
            CFRelease(account);
        return NULL;
    }
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q, kSecAttrService, CFSTR("Spectranext FuseX vault"));
    CFDictionarySetValue(q, kSecAttrAccount, account);
    CFDictionarySetValue(q, kSecAttrSynchronizable, kCFBooleanFalse);
    /* Both the Cocoa application and the headless build use the local Keychain. */
    CFDictionarySetValue(q, kSecUseAuthenticationUI, kSecUseAuthenticationUIFail);
    CFRelease(account);
    return q;
}

static unsigned keychain_status(OSStatus status)
{
    switch (status) {
    case errSecSuccess:
        return SPECTRANEXT_KEY_OK;
    case errSecItemNotFound:
        return SPECTRANEXT_KEY_MISSING;
    case errSecInteractionNotAllowed:
    case errSecAuthFailed:
    case errSecUserCanceled:
    case errSecNotAvailable:
    case errSecNoDefaultKeychain:
    case errSecMissingEntitlement:
        return SPECTRANEXT_KEY_UNAVAILABLE;
    default:
        return SPECTRANEXT_KEY_STORAGE;
    }
}

unsigned compat_vault_native_load(const char *id, uint8_t *blob, size_t *length)
{
    CFMutableDictionaryRef q = query_for(id);
    if (!q)
        return SPECTRANEXT_KEY_STORAGE;
    CFDictionarySetValue(q, kSecReturnData, kCFBooleanTrue);
    CFTypeRef data = NULL;
    unsigned status = keychain_status(SecItemCopyMatching(q, &data));
    if (status == SPECTRANEXT_KEY_OK) {
        if (!data || CFGetTypeID(data) != CFDataGetTypeID() || CFDataGetLength(data) > VAULT_BLOB_MAX) {
            status = SPECTRANEXT_KEY_STORAGE;
        } else {
            *length = (size_t)CFDataGetLength(data);
            CFDataGetBytes(data, CFRangeMake(0, *length), blob);
        }
    }
    if (data)
        CFRelease(data);
    CFRelease(q);
    return status;
}

unsigned compat_vault_native_replace(const char *id, const uint8_t *blob, size_t length)
{
    CFMutableDictionaryRef q = query_for(id);
    if (!q)
        return SPECTRANEXT_KEY_STORAGE;
    if (!length) {
        unsigned status = keychain_status(SecItemDelete(q));
        CFRelease(q);
        return status == SPECTRANEXT_KEY_MISSING ? SPECTRANEXT_KEY_OK : status;
    }
    CFDataRef data = CFDataCreate(NULL, blob, length);
    if (!data) {
        CFRelease(q);
        return SPECTRANEXT_KEY_STORAGE;
    }
    const void *keys[] = {kSecValueData}, *values[] = {data};
    CFDictionaryRef changes = CFDictionaryCreate(NULL, keys, values, 1, &kCFTypeDictionaryKeyCallBacks,
                                                 &kCFTypeDictionaryValueCallBacks);
    OSStatus status = changes ? SecItemUpdate(q, changes) : errSecAllocate;
    if (status == errSecItemNotFound) {
        CFDictionarySetValue(q, kSecValueData, data);
        CFDictionarySetValue(q, kSecAttrLabel, CFSTR("FuseX vault"));
        status = SecItemAdd(q, NULL);
    }
    if (changes)
        CFRelease(changes);
    CFRelease(data);
    CFRelease(q);
    return keychain_status(status);
}
