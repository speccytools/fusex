#include "config.h"

#include <sys/random.h>
#include <unistd.h>

#include "compat/tls.h"

int
compat_tls_set_system_trust( compat_tls_trust *trust, mbedtls_ssl_config *config,
                             const char *hostname )
{
  (void)config;
  (void)hostname;
  static const char * const paths[] = {
    "/etc/ssl/cert.pem", "/etc/ssl/certs/ca-certificates.crt",
    "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem",
    "/usr/local/share/certs/ca-root-nss.crt"
  };
  for( size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i ) {
    if( access( paths[i], R_OK ) == 0 )
      return mbedtls_x509_crt_parse_file( &trust->roots, paths[i] ) >= 0 && trust->roots.raw.p;
  }
  return 0;
}

void compat_tls_free_system_trust( void *native )
{
  (void)native;
}

int compat_tls_random( void *ctx, unsigned char *buf, size_t len )
{
  (void)ctx;
  ssize_t received = getrandom( buf, len, 0 );
  return received >= 0 && (size_t)received == len ? 0 : -1;
}
