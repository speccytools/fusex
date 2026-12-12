/* command.c: Parse a debugger command
   Copyright (c) 2002-2017 Philip Kendall
   Copyright (c) 2026 Fredrick Meunier

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License along
   with this program; if not, write to the Free Software Foundation, Inc.,
   51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.

   Author contact information:

   E-mail: philip-fuse@shadowmagic.org.uk

*/

#include "config.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "debugger.h"
#include "debugger_internals.h"
#include "mempool.h"
#include "ui/ui.h"
#include "utils.h"
#include "z80/z80.h"
#include "z80/z80_macros.h"

/* The last debugger command we were given to execute */
static char *command_buffer = NULL;

/* And a pointer as to how much we've parsed */
static char *command_ptr;
static int command_parse_error;

int yyparse( void );
int yywrap( void );
void debugger_command_lexer_reset( void );

/* Evaluate the debugger command given in 'command' */
int
debugger_command_evaluate( const char *command )
{
  static int parsing;
  int result;
  if( !command ) return 0;
  if( parsing ) return 1;
  parsing = 1;

  if( command_buffer ) libspectrum_free( command_buffer );

  command_buffer = utils_safe_strdup( command );

  /* Start parsing at the start of the given command */
  command_ptr = command_buffer;

  debugger_command_lexer_reset();

  /* Parse the command */
  command_parse_error = 0;
  result = yyparse();
  if( command_parse_error ) result = 1;

  /* And free any memory we allocated while parsing */
  mempool_free( debugger_memory_pool );

  parsing = 0;
  if( !debugger_host_context() ) ui_debugger_update();
  return result;
}

/* Called to get up to 'max_size' bytes of the command to be parsed */
int
debugger_command_input( char *buf, int *result, int max_size )
{
  size_t length = strlen( command_ptr );

  if( !length ) {
    return 0;
  } else if( length < (size_t)max_size ) {
    memcpy( buf, command_ptr, length );
    *result = length; command_ptr += length;
    return 1;
  } else {
    memcpy( buf, command_ptr, max_size );
    *result = max_size; command_ptr += max_size;
    return 1;
  }
}

/* Utility functions called by the bison parser */

/* The error callback if yyparse finds an error */
void
yyerror( const char *s )
{
  command_parse_error = 1;
  if( debugger_host_context() )
    ui_error_console( UI_ERROR_ERROR, "Invalid debugger command: %s", s );
  else
    ui_error( UI_ERROR_ERROR, "Invalid debugger command: %s", s );
}
