/* zxmmc.c: ZXMMC interface routines
   Copyright (c) 2017 Philip Kendall, Sergio Baldoví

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

   E-mail: Philip Kendall <philip-fuse@shadowmagic.org.uk>

*/

#include "config.h"

#include "libspectrum.h"

#include "infrastructure/startup_manager.h"
#include "machine.h"
#include "module.h"
#include "periph.h"
#include "settings.h"
#include "ui/ui.h"
#include "xxxmmc.h"
#include "zxmmc.h"

/* Private function prototypes */

static void zxmmc_card_select( libspectrum_word port, libspectrum_byte data );
static libspectrum_byte zxmmc_mmc_read( libspectrum_word port,
                                        libspectrum_byte *attached );
static void zxmmc_mmc_write( libspectrum_word port, libspectrum_byte data );

/* Data */

static const periph_port_t zxmmc_ports[] = {
  { 0x00ff, 0x001f, NULL, zxmmc_card_select },
  { 0x00ff, 0x003f, zxmmc_mmc_read, zxmmc_mmc_write },
  { 0, 0, NULL, NULL }
};

static const periph_t zxmmc_periph = {
  /* .option = */ &settings_current.zxmmc_enabled,
  /* .ports = */ zxmmc_ports,
  /* .hard_reset = */ 1,
  /* .activate = */ NULL,
};

/* The MMC card handling state */
static xxxmmc_t *mmc_state;

static void zxmmc_reset( int hard_reset );
static void zxmmc_enabled_snapshot( libspectrum_snap *snap );
static void zxmmc_to_snapshot( libspectrum_snap *snap );

static module_info_t zxmmc_module_info = {

  /* .reset = */ zxmmc_reset,
  /* .romcs = */ NULL,
  /* .snapshot_enabled = */ zxmmc_enabled_snapshot,
  /* .snapshot_from = */ NULL,
  /* .snapshot_to = */ zxmmc_to_snapshot,

};

/* Eject menu item */
static const ui_menu_item eject_menu_item = UI_MENU_ITEM_MEDIA_IDE_ZXMMC_EJECT;

int
zxmmc_backing_attached( void )
{
  return xxxmmc_backing_attached( mmc_state );
}

int
zxmmc_has_dirty_media( void )
{
  return xxxmmc_has_dirty_media( mmc_state );
}

static int
zxmmc_init( void *context )
{
  int error;

  error = xxxmmc_init( &mmc_state, &settings_current.zxmmc_file,
                       eject_menu_item );
  if( error ) return error;

  module_register( &zxmmc_module_info );

  periph_register( PERIPH_TYPE_ZXMMC, &zxmmc_periph );

  return 0;
}

static void
zxmmc_end( void )
{
  xxxmmc_free( mmc_state );
}

void
zxmmc_register_startup( void )
{
  startup_manager_module dependencies[] = {
    STARTUP_MANAGER_MODULE_DEBUGGER,
    STARTUP_MANAGER_MODULE_DISPLAY,
    STARTUP_MANAGER_MODULE_SETUID,
  };
  startup_manager_register( STARTUP_MANAGER_MODULE_ZXMMC, dependencies,
                            ARRAY_SIZE( dependencies ), zxmmc_init, NULL,
                            zxmmc_end );
}

static void
zxmmc_reset( int hard_reset )
{
  if( hard_reset )
    xxxmmc_reset( mmc_state );
  else
    xxxmmc_deselect( mmc_state );
}

int
zxmmc_insert( const char *filename )
{
  return xxxmmc_insert( mmc_state, &settings_current.zxmmc_file, filename );
}

void
zxmmc_commit( void )
{
  xxxmmc_commit( mmc_state );
}

int
zxmmc_eject( void )
{
  return xxxmmc_eject( mmc_state, &settings_current.zxmmc_file, NULL );
}

int
zxmmc_eject_authorized( int save )
{
  return xxxmmc_eject_authorized( mmc_state, &settings_current.zxmmc_file, save );
}

/* Port read/writes */

static void
zxmmc_card_select( libspectrum_word port GCC_UNUSED, libspectrum_byte data )
{
  xxxmmc_card_select( mmc_state, xxxmmc_card_id_decode( data ), 1 );
}

static libspectrum_byte
zxmmc_mmc_read( libspectrum_word port GCC_UNUSED, libspectrum_byte *attached )
{
  return xxxmmc_mmc_read( mmc_state, attached );
}

static void
zxmmc_mmc_write( libspectrum_word port GCC_UNUSED, libspectrum_byte data )
{
  xxxmmc_mmc_write( mmc_state, data );
}

static void
zxmmc_enabled_snapshot( libspectrum_snap *snap )
{
  if( libspectrum_snap_zxmmc_active( snap ) )
    settings_current.zxmmc_enabled = 1;
}

static void
zxmmc_to_snapshot( libspectrum_snap *snap )
{
  if( !settings_current.zxmmc_enabled ) return;
  libspectrum_snap_set_zxmmc_active( snap, 1 );
}
