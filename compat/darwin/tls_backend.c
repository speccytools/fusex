#include "config.h"

#include <stdlib.h>
#include <Security/SecCertificate.h>
#include <Security/SecPolicy.h>
#include <Security/SecTrust.h>

#include "compat/tls.h"

static int verify_macos( void *ctx, mbedtls_x509_crt *cert, int depth, uint32_t *flags )
{
  SecPolicyRef policy = ctx;
  /* mbedTLS calls back from root to leaf. At the leaf, SecTrust evaluates
   * the whole presented chain and expected host in a single decision. */
  if( depth != 0 ) {
    *flags = 0;
    return 0;
  }

  *flags = MBEDTLS_X509_BADCERT_NOT_TRUSTED;
  CFMutableArrayRef chain = CFArrayCreateMutable( NULL, 0, &kCFTypeArrayCallBacks );
  if( !chain ) return 0;
  SecTrustRef trust = NULL;
  for( ; cert; cert = cert->next ) {
    CFDataRef der = CFDataCreate( NULL, cert->raw.p, cert->raw.len );
    if( !der ) goto done;
    SecCertificateRef peer = SecCertificateCreateWithData( NULL, der );
    CFRelease( der );
    if( !peer ) goto done;
    CFArrayAppendValue( chain, peer );
    CFRelease( peer );
  }
  if( SecTrustCreateWithCertificates( chain, policy, &trust ) == errSecSuccess &&
      SecTrustEvaluateWithError( trust, NULL ) )
    *flags = 0;

done:
  if( trust ) CFRelease( trust );
  CFRelease( chain );
  return 0;
}

int
compat_tls_set_system_trust( compat_tls_trust *trust, mbedtls_ssl_config *config,
                             const char *hostname )
{
  CFStringRef host = CFStringCreateWithCString( NULL, hostname, kCFStringEncodingUTF8 );
  if( !host ) return 0;
  trust->native = SecPolicyCreateSSL( true, host );
  CFRelease( host );
  if( !trust->native ) return 0;
  mbedtls_ssl_conf_verify( config, verify_macos, trust->native );
  return 1;
}

void compat_tls_free_system_trust( void *native )
{
  if( native ) CFRelease( native );
}

int compat_tls_random( void *ctx, unsigned char *buf, size_t len )
{
  (void)ctx;
  arc4random_buf( buf, len );
  return 0;
}
