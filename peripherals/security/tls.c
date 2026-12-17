#include "config.h"

#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>

#include "mbedtls_config.h"

#include <mbedtls/ssl.h>
#include <mbedtls/error.h>
#include <mbedtls/debug.h>

#include "libspectrum.h"
#include "fuse.h"
#include "ui/ui.h"
#include "compat.h"
#include "tls.h"

/* Custom BIO read callback */
static int
tls_bio_read( void *ctx, unsigned char *buf, size_t len )
{
  compat_socket_t fd = *(compat_socket_t*)ctx;
  ssize_t ret;

  if( len > INT_MAX )
    len = INT_MAX;

  ret = recv( fd, (char*)buf, len, 0 );
  
  if( ret < 0 ) {
    if( compat_socket_get_error() == COMPAT_EWOULDBLOCK ||
        compat_socket_get_error() == COMPAT_EINPROGRESS )
      return MBEDTLS_ERR_SSL_WANT_READ;
    return -1; /* Network receive error */
  }

  if( ret == 0 )
    return MBEDTLS_ERR_SSL_CONN_EOF;

  return (int)ret;
}

/* Custom BIO write callback */
static int
tls_bio_write( void *ctx, const unsigned char *buf, size_t len )
{
  compat_socket_t fd = *(compat_socket_t*)ctx;
  ssize_t ret;

  if( len > INT_MAX )
    len = INT_MAX;

#ifdef MSG_NOSIGNAL
  ret = send( fd, (const char*)buf, len, MSG_NOSIGNAL );
#else
  ret = send( fd, (const char*)buf, len, 0 );
#endif
  
  if( ret < 0 ) {
    if( compat_socket_get_error() == COMPAT_EWOULDBLOCK ||
        compat_socket_get_error() == COMPAT_EINPROGRESS )
      return MBEDTLS_ERR_SSL_WANT_WRITE;
    return -1; /* Network send error */
  }

  return (int)ret;
}

/* mbedTLS 2.28 checks DNS names. For an IP literal require an exact iPAddress
 * SAN on the leaf. All chain, validity and signature checks remain in force. */
static int verify_ip( void *ctx, mbedtls_x509_crt *cert, int depth, uint32_t *flags )
{
  const tls_socket_t *tls = ctx;
  if( depth != 0 ) return 0;
  *flags |= MBEDTLS_X509_BADCERT_CN_MISMATCH;
  for( const mbedtls_x509_sequence *san = &cert->subject_alt_names; san; san = san->next ) {
    if( san->buf.tag == (MBEDTLS_ASN1_CONTEXT_SPECIFIC | 7) &&
        san->buf.len == tls->ip_length && !memcmp( san->buf.p, tls->ip, tls->ip_length ) ) {
      *flags &= ~MBEDTLS_X509_BADCERT_CN_MISMATCH;
      break;
    }
  }
  return 0;
}

static int configure_peer_verification( tls_socket_t *tls, const char *hostname )
{
  const char *path = getenv( "SSL_CERT_FILE" );
  /* VERIFY_REQUIRED needs a chain object even when the OS supplies the roots. */
  mbedtls_ssl_conf_ca_chain( &tls->conf, &tls->trust.roots, NULL );
  mbedtls_ssl_conf_authmode( &tls->conf, MBEDTLS_SSL_VERIFY_REQUIRED );
  if( path && *path ) {
    if( mbedtls_x509_crt_parse_file( &tls->trust.roots, path ) < 0 ||
        !tls->trust.roots.raw.p ) return 0;
  } else if( !compat_tls_set_system_trust( &tls->trust, &tls->conf, hostname ) ) {
    return 0;
  }
  /* Native verifiers handle IP literals as part of their server policy. */
  if( !tls->trust.roots.raw.p ) return 1;
  if( inet_pton( AF_INET, hostname, tls->ip ) == 1 ) tls->ip_length = 4;
  else if( inet_pton( AF_INET6, hostname, tls->ip ) == 1 ) tls->ip_length = 16;
  else tls->ip_length = 0;
  if( tls->ip_length ) mbedtls_ssl_conf_verify( &tls->conf, verify_ip, tls );
  return 1;
}

tls_socket_t*
tls_socket_alloc( compat_socket_t fd, const char *hostname )
{
#ifdef SO_NOSIGPIPE
  int no_sigpipe = 1;
  if( setsockopt( fd, SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof no_sigpipe ) < 0 )
    return NULL;
#endif
  int ret;
  tls_socket_t *tls;

  if( !hostname || !*hostname ) return NULL;
  tls = libspectrum_new( tls_socket_t, 1 );
  if( !tls )
    return NULL;

  tls->fd = fd;
  tls->handshake_complete = 0;
  tls->has_pending_data = 0;
  tls->trust.native = NULL;

  mbedtls_x509_crt_init( &tls->trust.roots );
  mbedtls_ssl_init( &tls->ssl );
  mbedtls_ssl_config_init( &tls->conf );

  /* Configure SSL */
  ret = mbedtls_ssl_config_defaults( &tls->conf,
                                     MBEDTLS_SSL_IS_CLIENT,
                                     MBEDTLS_SSL_TRANSPORT_STREAM,
                                     MBEDTLS_SSL_PRESET_DEFAULT );
  if( ret != 0 ) {
    ui_error( UI_ERROR_ERROR, "tls: failed to configure SSL defaults: %d\n", ret );
    tls_socket_free( tls );
    return NULL;
  }

#ifndef MBEDTLS_HAVE_TIME_DATE
#error "TLS requires certificate validity date checks"
#endif
  if( !configure_peer_verification( tls, hostname ) ) {
    ui_error( UI_ERROR_ERROR, "tls: cannot configure certificate verification" );
    tls_socket_free( tls );
    return NULL;
  }

  /* Set RNG callback using platform RNG */
  mbedtls_ssl_conf_rng( &tls->conf, compat_tls_random, NULL );

  /* Set up SSL context */
  ret = mbedtls_ssl_setup( &tls->ssl, &tls->conf );
  if( ret != 0 ) {
    ui_error( UI_ERROR_ERROR, "tls: failed to setup SSL context: %d\n", ret );
    tls_socket_free( tls );
    return NULL;
  }

  if( mbedtls_ssl_set_hostname( &tls->ssl, hostname ) != 0 ) {
    tls_socket_free( tls );
    return NULL;
  }

  /* Set custom BIO callbacks */
  mbedtls_ssl_set_bio( &tls->ssl, &tls->fd, tls_bio_write, tls_bio_read, NULL );

  return tls;
}

void
tls_socket_free( tls_socket_t *tls )
{
  if( !tls )
    return;

  mbedtls_ssl_free( &tls->ssl );
  mbedtls_ssl_config_free( &tls->conf );
  mbedtls_x509_crt_free( &tls->trust.roots );
  compat_tls_free_system_trust( tls->trust.native );

  libspectrum_free( tls );
}

int
tls_connect( tls_socket_t *tls, unsigned timeout_seconds )
{
  int ret;
  int blocking_result;

  if( !tls )
    return -1;

  if( tls->handshake_complete )
    return 0;

  /* Use non-blocking I/O so select can enforce the handshake deadline. */
  blocking_result = compat_socket_blocking_mode( tls->fd, 1 );
  if( blocking_result != 0 ) {
    ui_error( UI_ERROR_ERROR, "tls: failed to set socket blocking mode\n" );
    return -1;
  }

  time_t deadline = time(NULL) + timeout_seconds;
  /* The caller supplies the handshake deadline independently of allocation. */
  do {
    if( time(NULL) >= deadline ) { ret = -1; break; }
    ret = mbedtls_ssl_handshake( &tls->ssl );
    
    if( ret == 0 ) {
      tls->handshake_complete = 1;
      break;
    }
    else if( ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE ) {
      /* Wait for socket to become ready */
      fd_set readfds, writefds;
      struct timeval timeout;
      int select_ret;
      
      FD_ZERO( &readfds );
      FD_ZERO( &writefds );
      
      if( ret == MBEDTLS_ERR_SSL_WANT_READ )
        FD_SET( tls->fd, &readfds );
      else
        FD_SET( tls->fd, &writefds );
      
      timeout.tv_sec = deadline-time(NULL);
      if(timeout.tv_sec < 0) timeout.tv_sec = 0;
      timeout.tv_usec = 0;
      
      select_ret = select( tls->fd + 1, &readfds, &writefds, NULL, &timeout );
      if( select_ret <= 0 ) {
        /* Timeout or error */
        ret = -1;
        break;
      }
      /* Continue loop to retry handshake */
    }
    else {
      /* Handshake failed */
      char error_buf[256];
      mbedtls_strerror( ret, error_buf, sizeof(error_buf) );
      ui_error( UI_ERROR_ERROR, "tls: handshake failed: %d (%s)\n", ret, error_buf );
      break;
    }
  } while( ret != 0 && ( ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE ) );

  /* Restore socket to blocking mode. */
  compat_socket_blocking_mode( tls->fd, 0 );

  if( ret == 0 ) {
    return 0;
  }
  else {
    return ret;
  }
}

ssize_t
tls_read( tls_socket_t *tls, void *buf, size_t len )
{
  int ret;

  if( !tls || !tls->handshake_complete )
    return -1;

  if( len > INT_MAX )
    len = INT_MAX;

  ret = mbedtls_ssl_read( &tls->ssl, (unsigned char*)buf, len );
  
  if( ret > 0 ) {
    /* Check if there's more data available */
    if( mbedtls_ssl_get_bytes_avail( &tls->ssl ) > 0 )
      tls->has_pending_data = 1;
    else
      tls->has_pending_data = 0;
    return ret;
  }
  else if( ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE ) {
    tls->has_pending_data = 0;
    return 0; /* Would block */
  }
  else if( ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY ) {
    /* Peer closed connection gracefully */
    tls->has_pending_data = 0;
    return 0;
  }
  else {
    tls->has_pending_data = 0;
    return -1;
  }
}

ssize_t
tls_write( tls_socket_t *tls, const void *buf, size_t len )
{
  int ret;

  if( !tls || !tls->handshake_complete )
    return -1;

  if( len > INT_MAX )
    len = INT_MAX;

  ret = mbedtls_ssl_write( &tls->ssl, (const unsigned char*)buf, len );
  
  if( ret >= 0 )
    return ret;
  else if( ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE )
    return 0; /* Would block */
  else
    return -1;
}

void
tls_close( tls_socket_t *tls )
{
  if( !tls )
    return;

  if( tls->handshake_complete ) {
    mbedtls_ssl_close_notify( &tls->ssl );
  }
}

