/* Platform trust configuration and entropy for FuseX TLS clients. */
#ifndef FUSE_COMPAT_TLS_H
#define FUSE_COMPAT_TLS_H

#include <mbedtls/ssl.h>

typedef struct compat_tls_trust {
  mbedtls_x509_crt roots;
  void *native;
} compat_tls_trust;

/* Return 1 after loading system roots or installing a native verifier.
 * The caller initializes roots and sets native to NULL before configuration. */
int compat_tls_set_system_trust( compat_tls_trust *trust, mbedtls_ssl_config *config,
                                 const char *hostname );
/* Release backend-owned state. NULL is valid, including after failed setup. */
void compat_tls_free_system_trust( void *native );
int compat_tls_random( void *ctx, unsigned char *buf, size_t len );

#endif
