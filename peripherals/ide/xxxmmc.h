/* xxxmmc.h: Shared MMC card handling routines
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

#ifndef FUSE_XXXMMC_H
#define FUSE_XXXMMC_H

#include "libspectrum.h"
#include "ui/ui.h"

enum xxxmmc_card_id {
  MMC_CARD_NONE = 0,
  MMC_CARD_1 = 1,
  MMC_CARD_2 = 2,
};

typedef struct xxxmmc_t xxxmmc_t;

/* Common init-time work: clear the eject menu item and insert the card
   given by *file_setting if one is configured */
int
xxxmmc_init( xxxmmc_t **mmc, char **file_setting,
             ui_menu_item eject_menu_item );
void xxxmmc_reset( xxxmmc_t *mmc );
void xxxmmc_deselect( xxxmmc_t *mmc );
void xxxmmc_free( xxxmmc_t *mmc );

int xxxmmc_backing_attached( xxxmmc_t *mmc );
enum xxxmmc_card_id xxxmmc_card_id_decode( libspectrum_byte data );

/* Port handling */

void xxxmmc_card_select( xxxmmc_t *mmc, enum xxxmmc_card_id card, int power );
libspectrum_byte xxxmmc_mmc_read( xxxmmc_t *mmc, libspectrum_byte *attached );
void xxxmmc_mmc_write( xxxmmc_t *mmc, libspectrum_byte data );

/* Media menu actions */

int xxxmmc_insert( xxxmmc_t *mmc, char **file_setting, const char *filename );
void xxxmmc_commit( xxxmmc_t *mmc );
int xxxmmc_eject( xxxmmc_t *mmc, char **file_setting, const ui_confirm_save_t *choice );
int xxxmmc_has_dirty_media( xxxmmc_t *mmc );
int xxxmmc_eject_authorized( xxxmmc_t *mmc, char **file_setting, int save );

#endif			/* #ifndef FUSE_XXXMMC_H */
