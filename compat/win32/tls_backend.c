#include "config.h"

#include <limits.h>
#define CERT_CHAIN_PARA_HAS_EXTRA_FIELDS
#include <windows.h>
#include <wincrypt.h>
#include <ntsecapi.h>

#include "libspectrum.h"
#include "compat/tls.h"

static int verify_windows( void *ctx, mbedtls_x509_crt *cert, int depth, uint32_t *flags )
{
  wchar_t *server_name = ctx;
  /* The leaf links to the presented intermediates. Windows checks them as
   * one chain using system trust, server-auth usage and the expected name. */
  if( depth != 0 ) {
    *flags = 0;
    return 0;
  }
  *flags = MBEDTLS_X509_BADCERT_NOT_TRUSTED;
  HCERTSTORE peers = CertOpenStore( CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL );
  if( !peers ) return 0;
  PCCERT_CONTEXT leaf = NULL;
  PCCERT_CHAIN_CONTEXT chain = NULL;
  for( ; cert; cert = cert->next ) {
    if( !CertAddEncodedCertificateToStore( peers, X509_ASN_ENCODING, cert->raw.p,
            (DWORD)cert->raw.len, CERT_STORE_ADD_ALWAYS, leaf ? NULL : &leaf ) )
      goto done;
  }

  char server_auth[] = szOID_PKIX_KP_SERVER_AUTH;
  LPSTR usage = server_auth;
  CERT_CHAIN_PARA params = { .cbSize = sizeof(params) };
  params.RequestedUsage.Usage.cUsageIdentifier = 1;
  params.RequestedUsage.Usage.rgpszUsageIdentifier = &usage;
  params.dwUrlRetrievalTimeout = 5000;
  DWORD options = CERT_CHAIN_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT |
                  CERT_CHAIN_REVOCATION_ACCUMULATIVE_TIMEOUT;
  if( !CertGetCertificateChain( NULL, leaf, NULL, peers, &params, options, NULL, &chain ) )
    goto done;

  SSL_EXTRA_CERT_CHAIN_POLICY_PARA ssl = { .cbSize = sizeof(ssl),
    .dwAuthType = AUTHTYPE_SERVER, .pwszServerName = server_name };
  /* Some issuers publish no revocation service. Check when available and
   * reject known revocations, following the Windows TLS client guidance. */
  CERT_CHAIN_POLICY_PARA policy = { .cbSize = sizeof(policy),
    .dwFlags = CERT_CHAIN_POLICY_IGNORE_ALL_REV_UNKNOWN_FLAGS, .pvExtraPolicyPara = &ssl };
  CERT_CHAIN_POLICY_STATUS status = { .cbSize = sizeof(status) };
  if( CertVerifyCertificateChainPolicy( CERT_CHAIN_POLICY_SSL, chain, &policy, &status ) &&
      status.dwError == 0 )
    *flags = 0;

done:
  if( chain ) CertFreeCertificateChain( chain );
  if( leaf ) CertFreeCertificateContext( leaf );
  CertCloseStore( peers, 0 );
  return 0;
}

int
compat_tls_set_system_trust( compat_tls_trust *trust, mbedtls_ssl_config *config,
                             const char *hostname )
{
  int count = MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, hostname, -1, NULL, 0 );
  if( !count ) return 0;
  trust->native = libspectrum_new( wchar_t, count );
  if( !trust->native || !MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS,
        hostname, -1, trust->native, count ) ) return 0;
  mbedtls_ssl_conf_verify( config, verify_windows, trust->native );
  return 1;
}

void compat_tls_free_system_trust( void *native )
{
  libspectrum_free( native );
}

int compat_tls_random( void *ctx, unsigned char *buf, size_t len )
{
  (void)ctx;
  return len <= ULONG_MAX && SystemFunction036( buf, (ULONG)len ) ? 0 : -1;
}
