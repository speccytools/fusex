#include "../unix/vault_native.h"
#include <libsecret/secret.h>
#include <string.h>

static const SecretSchema schema = {.name = "net.spectranext.FuseX.Vault",
                                    .attributes = {{"profile", SECRET_SCHEMA_ATTRIBUTE_STRING}, {NULL, 0}}};

static unsigned service_error(GError *error)
{
    if (error && (error->domain == G_DBUS_ERROR || error->domain == G_IO_ERROR ||
                  g_error_matches(error, SECRET_ERROR, SECRET_ERROR_IS_LOCKED)))
        return SPECTRANEXT_KEY_UNAVAILABLE;
    return SPECTRANEXT_KEY_STORAGE;
}

static unsigned access_blob(const char *id, uint8_t *out, size_t *size, const uint8_t *in, size_t length)
{
    GError *error = NULL;
    GHashTable *attrs = secret_attributes_build(&schema, "profile", id, NULL);
    SecretService *service = secret_service_get_sync(SECRET_SERVICE_OPEN_SESSION, NULL, &error);
    SecretCollection *collection = NULL;
    SecretValue *value = NULL;
    GList *items = NULL;
    unsigned result = SPECTRANEXT_KEY_UNAVAILABLE;
    if (!service)
        goto done;
    /* Omit SECRET_SEARCH_UNLOCK. A lookup can run before the Spectrum prompt. */
    items = secret_service_search_sync(service, &schema, attrs, SECRET_SEARCH_ALL, NULL, &error);
    if (error)
        goto done;
    if (items && items->next) {
        result = SPECTRANEXT_KEY_STORAGE;
        goto done;
    }
    SecretItem *item = items ? items->data : NULL;
    if (item && secret_item_get_locked(item))
        goto done;
    if (!item) {
        collection = secret_collection_for_alias_sync(service, SECRET_COLLECTION_DEFAULT,
                                                      SECRET_COLLECTION_NONE, NULL, &error);
        if (!collection || secret_collection_get_locked(collection))
            goto done;
    }
    if (out) {
        if (!item) {
            result = SPECTRANEXT_KEY_MISSING;
            goto done;
        }
        if (!secret_item_load_secret_sync(item, NULL, &error))
            goto done;
        value = secret_item_get_secret(item);
        if (!value)
            goto done;
        gsize n;
        const gchar *bytes = secret_value_get(value, &n);
        if (!bytes || n > VAULT_BLOB_MAX) {
            result = SPECTRANEXT_KEY_STORAGE;
            goto done;
        }
        memcpy(out, bytes, n);
        *size = n;
    } else if (!length) {
        if (item && !secret_item_delete_sync(item, NULL, &error))
            goto done;
    } else {
        value = secret_value_new((const gchar *)in, length, "application/octet-stream");
        if (item) {
            if (!secret_item_set_secret_sync(item, value, NULL, &error))
                goto done;
        } else {
            SecretItem *created = secret_item_create_sync(collection, &schema, attrs, "FuseX vault", value,
                                                          SECRET_ITEM_CREATE_NONE, NULL, &error);
            if (!created)
                goto done;
            g_object_unref(created);
        }
    }
    result = SPECTRANEXT_KEY_OK;
done:
    if (error) {
        result = service_error(error);
        g_error_free(error);
    }
    if (value)
        secret_value_unref(value);
    g_list_free_full(items, g_object_unref);
    g_clear_object(&collection);
    g_clear_object(&service);
    g_hash_table_unref(attrs);
    return result;
}

unsigned compat_vault_native_load(const char *id, uint8_t *out, size_t *size)
{
    return access_blob(id, out, size, NULL, 0);
}

unsigned compat_vault_native_replace(const char *id, const uint8_t *in, size_t size)
{
    return access_blob(id, NULL, NULL, in, size);
}
