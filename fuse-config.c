/* fuse-config.c: engine-owned opaque configuration and defaults
   Copyright (c) 1999-2026 Philip Kendall and others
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
*/

#include "config.h"

#include <string.h>

#include "fuse-engine.h"
#include "fuse-host-settings.h"
#include "fuse.h"
#include "machine.h"
#include "periph.h"
#include "peripherals/printer.h"
#include "settings.h"
#include "utils.h"

struct fuse_host_config {
  char *machine;
  int sound;
  int auto_load;
  int tape_traps;
  int divmmc_enabled;
  int interface1;
  joystick_type_t joystick_output[3];
  int mouse_swap_buttons;
  fuse_host_diagnostic_fn diagnostic;
  void *diagnostic_context;
};

static fuse_host_diagnostic_fn host_diagnostic;
static void *host_diagnostic_context;

int
fuse_host_config_set_diagnostics( fuse_host_config *config,
                                  fuse_host_diagnostic_fn notify,
                                  void *context )
{
  if( !config ) return 1;
  config->diagnostic = notify;
  config->diagnostic_context = context;
  return 0;
}

void
fuse_engine_set_host_diagnostics( const fuse_host_config *config )
{
  host_diagnostic = config ? config->diagnostic : NULL;
  host_diagnostic_context = config ? config->diagnostic_context : NULL;
}

void
fuse_engine_notify_diagnostic( fuse_diagnostic_level level,
                               const char *message )
{
  if( host_diagnostic ) host_diagnostic( host_diagnostic_context, level,
                                         message );
}

fuse_host_config *
fuse_host_config_alloc( void )
{
  settings_info defaults = { 0 };
  fuse_host_config *config = libspectrum_new0( fuse_host_config, 1 );
  settings_defaults( &defaults );
  config->machine = utils_safe_strdup( defaults.start_machine );
  config->sound = defaults.sound;
  config->auto_load = defaults.auto_load;
  config->tape_traps = defaults.tape_traps;
  config->divmmc_enabled = defaults.divmmc_enabled;
  config->interface1 = defaults.interface1;
  config->joystick_output[0] = defaults.joystick_1_output;
  config->joystick_output[1] = defaults.joystick_2_output;
  config->joystick_output[2] = defaults.joystick_keyboard_output;
  config->mouse_swap_buttons = defaults.mouse_swap_buttons;
  settings_free( &defaults );
  return config;
}

void
fuse_host_config_free( fuse_host_config *config )
{
  if( !config ) return;
  libspectrum_free( config->machine );
  libspectrum_free( config );
}

int
fuse_host_config_set_machine( fuse_host_config *config, const char *id )
{
  if( !config || !id || !*id ) return 1;
  settings_set_string( &config->machine, id );
  return 0;
}

int
fuse_host_config_set_sound( fuse_host_config *config, int enabled )
{
  if( !config || ( enabled != 0 && enabled != 1 ) ) return 1;
  config->sound = enabled;
  return 0;
}

int
fuse_host_config_set_auto_load( fuse_host_config *config, int enabled )
{
  if( !config || ( enabled != 0 && enabled != 1 ) ) return 1;
  config->auto_load = enabled;
  return 0;
}

int
fuse_host_config_set_tape_traps( fuse_host_config *config, int enabled )
{
  if( !config || ( enabled != 0 && enabled != 1 ) ) return 1;
  config->tape_traps = enabled;
  return 0;
}

int
fuse_host_config_set_divmmc( fuse_host_config *config, int enabled )
{
  if( !config || ( enabled != 0 && enabled != 1 ) ) return 1;
  config->divmmc_enabled = enabled;
  return 0;
}

int
fuse_host_config_set_interface1( fuse_host_config *config, int enabled )
{
  if( !config || ( enabled != 0 && enabled != 1 ) ) return 1;
  config->interface1 = enabled;
  return 0;
}

int
fuse_host_config_set_joystick( fuse_host_config *config,
  fuse_host_joystick slot, joystick_type_t output )
{
  if( !config || slot < FUSE_HOST_JOYSTICK_1 || slot > FUSE_HOST_JOYSTICK_KEYBOARD ||
      output < JOYSTICK_TYPE_NONE || output >= JOYSTICK_TYPE_COUNT )
    return 1;
  config->joystick_output[slot] = output;
  return 0;
}

int
fuse_host_config_set_mouse_swap_buttons( fuse_host_config *config, int swap )
{
  if( !config || ( swap != 0 && swap != 1 ) ) return 1;
  config->mouse_swap_buttons = swap;
  return 0;
}

void
fuse_engine_apply_config( const fuse_host_config *config )
{
  settings_set_string( &settings_current.start_machine, config->machine );
  settings_current.sound = config->sound;
  settings_current.auto_load = config->auto_load;
  settings_current.tape_traps = config->tape_traps;
  settings_current.divmmc_enabled = config->divmmc_enabled;
  settings_current.interface1 = config->interface1;
  settings_current.joystick_1_output = config->joystick_output[0];
  settings_current.joystick_2_output = config->joystick_output[1];
  settings_current.joystick_keyboard_output = config->joystick_output[2];
  settings_current.mouse_swap_buttons = config->mouse_swap_buttons;
}

fuse_host_operation_result
fuse_settings_apply( const settings_info *candidate, int allow_reset,
                     int legacy, int *error )
{
  int update_peripherals, rom_only, needs_reset = 0, i;
  int graphics_changed, text_changed, printer_error = 0;
  const char *target = NULL;
  settings_info previous;
  *error = 0;
  if( !candidate || ( allow_reset != 0 && allow_reset != 1 ) ||
      !settings_check_runtime( candidate, legacy, &update_peripherals, &rom_only ) )
    return FUSE_HOST_OPERATION_INVALID_ARGUMENT;
  if( settings_equal( candidate, &settings_current ) )
    return FUSE_HOST_OPERATION_OK;

  if( !candidate->start_machine ) return FUSE_HOST_OPERATION_INVALID_ARGUMENT;
  if( strcmp( candidate->start_machine, machine_current->id ) ) {
    for( i = 0; i < machine_count; i++ ) {
      if( !strcmp( candidate->start_machine, machine_types[i]->id ) ) {
        target = machine_types[i]->id;
        break;
      }
    }
    if( !target ) return FUSE_HOST_OPERATION_INVALID_ARGUMENT;
  }

  if( update_peripherals && !target ) {
    /* The existing precheck reads the candidate without activating devices. */
    previous = settings_current;
    settings_current = *candidate;
    needs_reset = periph_postcheck();
    settings_current = previous;
    if( needs_reset && !allow_reset ) return FUSE_HOST_OPERATION_NEEDS_RESET;
  }

  graphics_changed =
    ( candidate->printer_graphics_filename == NULL ) !=
      ( settings_current.printer_graphics_filename == NULL ) ||
    ( candidate->printer_graphics_filename &&
      settings_current.printer_graphics_filename &&
      strcmp( candidate->printer_graphics_filename,
              settings_current.printer_graphics_filename ) );
  text_changed =
    ( candidate->printer_text_filename == NULL ) !=
      ( settings_current.printer_text_filename == NULL ) ||
    ( candidate->printer_text_filename &&
      settings_current.printer_text_filename &&
      strcmp( candidate->printer_text_filename,
              settings_current.printer_text_filename ) );

  if( !rom_only ) fuse_emulation_pause();
  /* Finalization must still see the old filenames. Only changed destinations
     are reopened; applying unchanged settings has no filesystem side effects. */
  if( graphics_changed ) printer_close_output( 1 );
  if( text_changed ) printer_close_output( 0 );
  settings_replace( &settings_current, candidate );
  if( target ) *error = machine_select_id( target );
  else if( update_peripherals && periph_update() ) *error = machine_reset( 1 );
  if( graphics_changed ) printer_error |= printer_open_output( 1 );
  if( text_changed ) printer_error |= printer_open_output( 0 );
  if( !rom_only && fuse_emulation_unpause() ) *error = 1;
  if( *error ) return FUSE_HOST_OPERATION_FAILED;
  return printer_error ? FUSE_HOST_OPERATION_MEDIA_ERROR :
                         FUSE_HOST_OPERATION_OK;
}

fuse_host_operation_result
fuse_host_copy_settings( settings_info **copy )
{
  fuse_host_operation_result result;
  if( !copy ) return FUSE_HOST_OPERATION_INVALID_ARGUMENT;
  *copy = NULL;
  result = fuse_engine_check_operation();
  if( result != FUSE_HOST_OPERATION_OK ) return result;
  *copy = libspectrum_new0( settings_info, 1 );
  settings_copy( *copy, &settings_current );
  return FUSE_HOST_OPERATION_OK;
}

void
fuse_host_free_settings( settings_info *copy )
{
  if( !copy ) return;
  settings_free( copy );
  libspectrum_free( copy );
}

fuse_host_operation_result
fuse_host_apply_settings( const settings_info *candidate, int allow_reset )
{
  int error;
  fuse_host_operation_result result = fuse_engine_check_operation();
  if( result != FUSE_HOST_OPERATION_OK ) return result;
  if( fuse_engine_pending_decision() != FUSE_DECISION_NONE )
    return FUSE_HOST_OPERATION_BUSY;
  fuse_engine_begin_operation();
  result = fuse_settings_apply( candidate, allow_reset, 0, &error );
  if( error || result == FUSE_HOST_OPERATION_OK )
    return fuse_engine_end_machine_operation( error );
  fuse_engine_end_operation();
  return result;
}
