#ifndef FUSEX_LIFECYCLE_H
#define FUSEX_LIFECYCLE_H

/* Boot with the FuseX command line, ignoring the user's configuration file.
   Returns 0 when the emulator is ready to run; help, version and failure
   return nonzero. Once per process. argv need not be NULL-terminated, but its
   strings must outlive fuse_end(). */
int fuse_init( int argc, char **argv );

/* Tear down the emulator booted by fuse_init(). Returns 0. */
int fuse_end( void );

#endif
