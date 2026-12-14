#include "config.h"

#include <stdlib.h>

#include "fuse-engine.h"
#include "fuse-host.h"
#include "settings.h"

#include "fusex_lifecycle.h"

/* Callers need not terminate argv; the engine borrows this copy until
   shutdown. */
static char **startup_argv;

int
fuse_init( int argc, char **argv )
{
  int i;

  if( argc < 0 || startup_argv ) return 1;

  startup_argv = calloc( argc + 1, sizeof( *startup_argv ) );
  if( !startup_argv ) return 1;
  for( i = 0; i < argc; i++ ) startup_argv[i] = argv[i];

  /* A library host has no user, so the user's preferences do not apply. */
  return fuse_engine_prepare_legacy( argc, startup_argv,
                                     settings_init_without_config,
                                     settings_write_config, 0 ) ==
         FUSE_INIT_READY ? 0 : 1;
}

int
fuse_end( void )
{
  fuse_shutdown();
  return 0;
}
