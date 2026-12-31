/* xxxmmc.c: Shared MMC card handling routines
   Copyright (c) 2005-2017 Matthew Westcott, Philip Kendall
   Copyright (c) 2017 Sergio Baldoví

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

#include "ide.h"
#include "settings.h"
#include "ui/ui.h"
#include "xxxmmc.h"

/* Type definition */

struct xxxmmc_t {

  /* The card inserted into the device. For now, we emulate only one card */
  libspectrum_mmc_card *card;

  /* The card currently selected via the "card select" call */
  libspectrum_mmc_card *current_card;

  /* The menu item used to eject the card */
  ui_menu_item eject_menu_item;

  /* A configured filename can survive a failed insert. Track the outcome of
     the backing operation, not the presence of that preference. */
  int backing_attached;
};

/* Private function prototypes */

static int dirty_fn_wrapper( void *context );
static libspectrum_error commit_fn_wrapper( void *context );
static libspectrum_error eject_fn_wrapper( void *context );


/* _alloc called internally by _init */
static xxxmmc_t *
xxxmmc_alloc( ui_menu_item eject_menu_item )
{
  xxxmmc_t *mmc = libspectrum_new( xxxmmc_t, 1 );

  if( mmc ) {
    mmc->card = libspectrum_mmc_alloc(); /* TODO: libspectrum_mmc_alloc has no "out of mem" code path */
    mmc->current_card = NULL;
    mmc->eject_menu_item = eject_menu_item;
    mmc->backing_attached = 0;
  }

  return mmc;
}

void
xxxmmc_free( xxxmmc_t *mmc )
{
  if( !mmc ) return;

  libspectrum_mmc_free( mmc->card );
  mmc->backing_attached = 0;
  libspectrum_free( mmc );
}

static int
insert_backing( xxxmmc_t *mmc, const char *filename )
{
  int error = libspectrum_mmc_insert( mmc->card, filename );
  mmc->backing_attached = !error && filename != NULL;
  return error;
}

int
xxxmmc_backing_attached( xxxmmc_t *mmc )
{
  return mmc->backing_attached;
}

int
xxxmmc_has_dirty_media( xxxmmc_t *mmc )
{
  return mmc->backing_attached && libspectrum_mmc_dirty( mmc->card );
}

int
xxxmmc_init( xxxmmc_t **mmc, char **file_setting,
             ui_menu_item eject_menu_item )
{
  int error;

  *mmc = xxxmmc_alloc( eject_menu_item );
  if( !*mmc )
    return LIBSPECTRUM_ERROR_MEMORY;

  ui_menu_activate( eject_menu_item, 0 );

  if( *file_setting ) {
    error = insert_backing( *mmc, *file_setting );
    if( !error ) error = ui_menu_activate( eject_menu_item, 1 );
    if( error ) {
      xxxmmc_free( *mmc );
      *mmc = NULL;
      return error;
    }
  }

  return 0;
}

void
xxxmmc_reset( xxxmmc_t *mmc )
{
  libspectrum_mmc_reset( mmc->card );
  mmc->current_card = NULL;
}

void
xxxmmc_deselect( xxxmmc_t *mmc )
{
  libspectrum_mmc_deselect( mmc->card );
  mmc->current_card = NULL;
}

/* Media menu actions */

static int
dirty_fn_wrapper( void *context )
{
  return libspectrum_mmc_dirty( ((xxxmmc_t*)context)->card );
}

static libspectrum_error
commit_fn_wrapper( void *context )
{
  libspectrum_mmc_commit( ((xxxmmc_t*)context)->card );
  return LIBSPECTRUM_ERROR_NONE;
}

static libspectrum_error
eject_fn_wrapper( void *context )
{
  xxxmmc_t *mmc = (xxxmmc_t *) context;
  libspectrum_mmc_eject( mmc->card );
  mmc->backing_attached = 0;
  return LIBSPECTRUM_ERROR_NONE;
}

int
xxxmmc_insert( xxxmmc_t *mmc, char **file_setting, const char *filename )
{
  int error;

  /* Remove any currently inserted card; abort if we want to keep the current
     card */
  if( *file_setting )
    if( xxxmmc_eject( mmc, file_setting, NULL ) )
      return 0;

  settings_set_string( file_setting, filename );

  error = insert_backing( mmc, filename );
  if( error ) return error;
  return ui_menu_activate( mmc->eject_menu_item, 1 );
}

void
xxxmmc_commit( xxxmmc_t *mmc )
{
  libspectrum_mmc_commit( mmc->card );
}

int
xxxmmc_eject( xxxmmc_t *mmc, char **file_setting, const ui_confirm_save_t *choice )
{
  return ide_eject_mass_storage( dirty_fn_wrapper, commit_fn_wrapper,
      eject_fn_wrapper, mmc,
      "Card has been modified.\nDo you want to save it?",
      file_setting, mmc->eject_menu_item, choice );
}

int
xxxmmc_eject_authorized( xxxmmc_t *mmc, char **file_setting, int save )
{
  ui_confirm_save_t choice =
    save ? UI_CONFIRM_SAVE_SAVE : UI_CONFIRM_SAVE_DONTSAVE;
  return xxxmmc_eject( mmc, file_setting, &choice );
}

/* Port read/writes */

/* decode ZXMMC/DivMMC card selection */
enum xxxmmc_card_id
xxxmmc_card_id_decode( libspectrum_byte data )
{
  /* D0 = MMC0, D1 = MMC1, active LOW
     somehow logic prevents enabling both cards at the same time */
  enum xxxmmc_card_id card;
  switch( data & 0x03 ) {
    case 0x02:
      card = MMC_CARD_1;
      break;
    case 0x01:
      card = MMC_CARD_2;
      break;
    default:
      card = MMC_CARD_NONE;
      break;
  }
  return card;
}

/* device-independent card selection API */
void
xxxmmc_card_select( xxxmmc_t *mmc, enum xxxmmc_card_id card, int power )
{
  if( power ) {
    switch( card ) {
      case MMC_CARD_1:
        mmc->current_card = mmc->card;
        break;
      case MMC_CARD_2:
        /* TODO: select second card */
        mmc->current_card = NULL;
        break;
      case MMC_CARD_NONE:
        /* intentional fall-through */
      default:
        mmc->current_card = NULL;
        break;
    }
  } else {
    xxxmmc_reset( mmc );
    mmc->current_card = NULL;
  }
}

libspectrum_byte
xxxmmc_mmc_read( xxxmmc_t *mmc, libspectrum_byte *attached )
{
  *attached = 0xff;

  return mmc->current_card ? libspectrum_mmc_read( mmc->card ) : 0xff;
}

void
xxxmmc_mmc_write( xxxmmc_t *mmc, libspectrum_byte data )
{
  if( mmc->current_card ) libspectrum_mmc_write( mmc->card, data );
}
