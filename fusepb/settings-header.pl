#!/usr/bin/perl -w

# settings-header.pl: generate settings.h from settings.dat
# Copyright (c) 2002-2003 Philip Kendall, Fredrick Meunier

# $Id$

# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.

# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.

# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 49 Temple Place, Suite 330, Boston, MA 02111-1307 USA

# Author contact information:

# E-mail: pak21-fuse@srcf.ucam.org

use strict;

use lib 'perl';

use Fuse;

my %options;

while(<>) {

    next if /^\s*$/;
    next if /^\s*#/;

    chomp;

    my( $name, $type, $default, $short, $commandline, $configfile ) =
	split /\s*,\s*/;

    if( not defined $commandline ) {
	$commandline = $name;
	$commandline =~ s/_/-/g;
    }

    if( not defined $configfile ) {
	$configfile = $commandline;
	$configfile =~ s/-//g;
    }

    $options{$name} = { type => $type, default => $default, short => $short,
			commandline => $commandline,
			configfile => $configfile };
}

print Fuse::GPL( 'settings.h: Handling configuration settings',
		 'Copyright (c) 2001-2003 Philip Kendall, Fredrick Meunier' );

print << 'CODE';

#include <config.h>

#include <sys/types.h>

#ifndef FUSE_SETTINGS_H
#define FUSE_SETTINGS_H

typedef struct settings_cocoa settings_cocoa;

typedef struct settings_info {

CODE

foreach my $name ( sort keys %options ) {

    my $type = $options{$name}->{type};

    if( $type eq 'boolean' or $type eq 'numeric' ) {
	print "   int $name;\n";
    } elsif( $type eq 'string' ) {
	print "  char *$name;\n";
    } elsif( $type eq 'nsarray' ) {
	# Do nothing
    } elsif( $type eq 'null' ) {
	# Do nothing
    } else {
	die "Unknown setting type `$type'";
    }

}

print << 'CODE';

  settings_cocoa *cocoa;

  int show_help;
  int show_version;
  int no_banner;

} settings_info;

extern settings_info settings_current;
extern settings_info settings_default;

int settings_init( int *first_arg, int argc, char **argv );
/* As settings_init(), but leaves the user's configuration file unread. */
int settings_init_without_config( int *first_arg, int argc, char **argv );
void settings_init_defaults( void );
void settings_defaults( settings_info *settings );
void settings_copy( settings_info *dest, settings_info *src );
int settings_check_runtime( const settings_info *candidate, int legacy,
                            int *update_peripherals, int *rom_only );
int settings_equal( const settings_info *a, const settings_info *b );
/* Replace an initialized, owned destination. */
void settings_replace( settings_info *dest, const settings_info *src );

#define SETTINGS_ROM_COUNT 32
extern const char *settings_rom_name[ SETTINGS_ROM_COUNT ];
char **settings_get_rom_setting( settings_info *settings, size_t which,
				 int is_peripheral );

void settings_set_string( char **string_setting, const char *value );

/* Clear owned strings; safe to repeat on an initialized/zeroed object. */
int settings_free( settings_info *settings );

/* End current settings once. Saving requires explicit caller authorization;
   global XML lifetime belongs to the application, not the settings object. */
void settings_end( int save );
int settings_current_is_owned( void );
void settings_dispose_current( void );

int read_config_file( settings_info *settings );
int settings_write_config( settings_info *settings );
/* Write without the media files of the session that is ending */
int settings_write_config_on_exit( settings_info *settings );

/* Preserve settings' teardown position while the caller supplies policy. */
void settings_register_startup( void (*end_fn)( void ) );

#endif				/* #ifndef FUSE_SETTINGS_H */
CODE
