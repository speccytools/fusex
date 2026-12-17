/* spectranet.c: Spectranet emulation
   Copyright (c) 2011-2016 Philip Kendall
   Copyright (c) 2015 Stuart Brady
   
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

#include <stddef.h>
#include <string.h>

#include "compat.h"
#include "libspectrum.h"
#include "peripherals/spectranet.h"

#ifdef BUILD_SPECTRANET

#include "debugger/debugger.h"
#include "event.h"
#include "fuse.h"
#include "flash/am29f010.h"
#include "infrastructure/startup_manager.h"
#include "machine.h"
#include "memory_pages.h"
#include "module.h"
#include "nic/w5100.h"
#include "nic/match.h"
#include "nic/vault_gate.h"
#include "rzx.h"
#include "periph.h"
#include "peripherals/expansion_bus.h"
#include "peripherals/spectranext_esxdos.h"
#include "peripherals/ula.h"
#include "peripherals/nic/dns_resolver.h"
#include "peripherals/fs/xfs.h"
#include "peripherals/fs/xfs_worker.h"
#include "peripherals/nic/spectranext_controller.h"
#include "peripherals/nic/controller_job.h"
#include "peripherals/nic/spectranext_stdout.h"
#include "settings.h"
#include "utils.h"
#include "ui/ui.h"
#include "z80/z80.h"

#define SPECTRANET_PAGES 256
#define SPECTRANET_PAGE_LENGTH 0x1000

#define SPECTRANET_ROM_LENGTH 0x20000
#define SPECTRANET_ROM_BASE 0
#define SPECTRANET_LOCAL_ROM_HEADER_LENGTH 16
#define SPECTRANET_LOCAL_ROM_LENGTH \
  ( SPECTRANET_LOCAL_ROM_HEADER_LENGTH + SPECTRANET_ROM_LENGTH )

#define SPECTRANET_BUFFER_LENGTH 0x8000
#define SPECTRANET_BUFFER_BASE 0x40

#define SPECTRANET_RAM_LENGTH 0x20000
#define SPECTRANET_RAM_BASE 0xc0

static const int SPECTRANET_CPLD_VERSION = 0x03;

static memory_page spectranet_full_map[SPECTRANET_PAGES * MEMORY_PAGES_IN_4K];
static memory_page spectranet_current_map[MEMORY_PAGES_IN_16K];
static int spectranet_memory_allocated = 0;
static int spectranet_rom_loaded = 0;

static nic_w5100_t *w5100;
nic_w5100_t *spectranet_match_nic(void) { return w5100; }
static flash_am29f010_t *flash_rom;
static char spectranet_rom_path[ PATH_MAX ];
static libspectrum_dword spectranet_source_rom_hash;

#endif /* BUILD_SPECTRANET */

int spectranet_available = 0;
int spectranet_paged;
int spectranet_paged_via_io;
int spectranet_w5100_paged_0 = 0, spectranet_w5100_paged_a = 0,
    spectranet_w5100_paged_b = 0, spectranet_w5100_paged_3 = 0;
int spectranet_xfs_paged_0 = 0, spectranet_xfs_paged_a = 0,
    spectranet_xfs_paged_b = 0, spectranet_xfs_paged_3 = 0;
int spectranet_spectranext_config_paged_0 = 0,
    spectranet_spectranext_config_paged_a = 0,
    spectranet_spectranext_config_paged_b = 0,
    spectranet_spectranext_config_paged_3 = 0;
int spectranet_flash_paged_0 = 0, spectranet_flash_paged_a = 0,
    spectranet_flash_paged_b = 0, spectranet_flash_paged_3 = 0;

/* Whether the programmable trap is active */
int spectranet_programmable_trap_active;

/* Where the programmable trap will trigger if active */
libspectrum_word spectranet_programmable_trap;

/* Spectranext hardware automatically raises A15 towards downstream devices
   while its ROMCS output is asserted. Classic SZX snapshots can override it. */
static int deny_downstream_a15 = 1;

#ifdef BUILD_SPECTRANET

/* Physical ROMCS is released during a DivMMC IM1 handler. The logical page
   state stays set until the handler's EI; RET has completed. */
enum {
  SPECTRANET_IM1_IDLE,
  SPECTRANET_IM1_WAIT_EI,
  SPECTRANET_IM1_EXPECT_RET,
  SPECTRANET_IM1_RET_FETCHED,
  SPECTRANET_IM1_FAILED,
};
static int spectranet_im1_handoff;

/* True if the next write to 0x023b will set the MSB of the programmable trap */
static int trap_write_msb;

/* Whether the Spectranet's "suppress NMI" flipflop is set */
static int nmi_flipflop = 0;
static libspectrum_byte spectranet_control_register = 0;

static int spectranet_source = 0;

/* Debugger events */
static const char * const event_type_string = "spectranet";
static int page_event, unpage_event;

static libspectrum_dword
spectranet_hash_rom( const libspectrum_byte *rom )
{
  size_t i;
  libspectrum_dword hash = 2166136261u;

  for( i = 0; i < SPECTRANET_ROM_LENGTH; i++ ) {
    hash ^= rom[i];
    hash *= 16777619u;
  }

  return hash;
}

static void
spectranet_write_header_value( libspectrum_byte *buffer,
                               libspectrum_dword value )
{
  buffer[0] = value >> 24;
  buffer[1] = value >> 16;
  buffer[2] = value >> 8;
  buffer[3] = value;
}

static libspectrum_dword
spectranet_read_header_value( const libspectrum_byte *buffer )
{
  return ( (libspectrum_dword)buffer[0] << 24 ) |
         ( (libspectrum_dword)buffer[1] << 16 ) |
         ( (libspectrum_dword)buffer[2] << 8 ) |
         buffer[3];
}

static int
spectranet_local_rom_header_matches( const utils_file *file )
{
  static const libspectrum_byte magic[8] =
    { 'F', 'S', 'N', 'R', 'O', 'M', '0', '1' };

  if( file->length != SPECTRANET_LOCAL_ROM_LENGTH )
    return 0;

  if( memcmp( file->buffer, magic, sizeof( magic ) ) )
    return 0;

  if( spectranet_read_header_value( file->buffer + 12 ) !=
      SPECTRANET_ROM_LENGTH )
    return 0;

  return spectranet_read_header_value( file->buffer + 8 ) ==
         spectranet_source_rom_hash;
}

static int
spectranet_write_local_rom( const libspectrum_byte *rom )
{
  static const libspectrum_byte magic[8] =
    { 'F', 'S', 'N', 'R', 'O', 'M', '0', '1' };
  libspectrum_byte *buffer;
  int error;

  if( !spectranet_rom_path[0] )
    return 1;

  buffer = libspectrum_new( libspectrum_byte, SPECTRANET_LOCAL_ROM_LENGTH );
  memcpy( buffer, magic, sizeof( magic ) );
  spectranet_write_header_value( buffer + 8, spectranet_source_rom_hash );
  spectranet_write_header_value( buffer + 12, SPECTRANET_ROM_LENGTH );
  memcpy( buffer + SPECTRANET_LOCAL_ROM_HEADER_LENGTH, rom,
          SPECTRANET_ROM_LENGTH );

  error = utils_write_file( spectranet_rom_path, buffer,
                            SPECTRANET_LOCAL_ROM_LENGTH );
  libspectrum_free( buffer );

  return error;
}

static void
spectranet_save_flash_rom( void )
{
  libspectrum_byte *rom;

  if( !flash_am29f010_modified( flash_rom ) || !spectranet_rom_path[0] )
    return;

  rom = spectranet_full_map[SPECTRANET_ROM_BASE * MEMORY_PAGES_IN_4K].page;

  if( !spectranet_write_local_rom( rom ) )
    flash_am29f010_set_modified( flash_rom, 0 );
}

/* Returns 1 if a valid spectranet.rom was loaded, 0 otherwise */
static int
spectranet_load_flash_rom( libspectrum_byte *rom )
{
  vault_gate_invalidate();
  const char *config_path = compat_get_config_path();
  utils_file spectranet_rom;
  utils_file local_rom;
  int source_rom_loaded;

  spectranet_rom_path[0] = '\0';

  if( config_path ) {
    snprintf( spectranet_rom_path, PATH_MAX, "%s" FUSE_DIR_SEP_STR
              "spectranet.rom", config_path );
  }

  source_rom_loaded =
    utils_read_auxiliary_file( "spectranet.rom", &spectranet_rom,
                               UTILS_AUXILIARY_ROM ) == 0;

  if( !source_rom_loaded ) {
    ui_error( UI_ERROR_ERROR,
              "couldn't find ROM 'spectranet.rom'; Spectranet disabled" );
  } else if( spectranet_rom.length != SPECTRANET_ROM_LENGTH ) {
    ui_error( UI_ERROR_ERROR,
              "ROM 'spectranet.rom' is %lu bytes long; expected %lu bytes; "
              "Spectranet disabled",
              (unsigned long)spectranet_rom.length,
              (unsigned long)SPECTRANET_ROM_LENGTH );
    utils_close_file( &spectranet_rom );
    source_rom_loaded = 0;
  }

  if( source_rom_loaded )
    spectranet_source_rom_hash = spectranet_hash_rom( spectranet_rom.buffer );

  if( source_rom_loaded && spectranet_rom_path[0] &&
      compat_file_exists( spectranet_rom_path ) &&
      utils_read_file( spectranet_rom_path, &local_rom ) == 0 ) {
    if( spectranet_local_rom_header_matches( &local_rom ) ) {
      memcpy( rom, local_rom.buffer + SPECTRANET_LOCAL_ROM_HEADER_LENGTH,
              SPECTRANET_ROM_LENGTH );
      utils_close_file( &local_rom );
      utils_close_file( &spectranet_rom );
      return 1;
    }
    utils_close_file( &local_rom );
  }

  if( source_rom_loaded ) {
    memcpy( rom, spectranet_rom.buffer, SPECTRANET_ROM_LENGTH );
    utils_close_file( &spectranet_rom );

    if( spectranet_rom_path[0] && spectranet_write_local_rom( rom ) )
      spectranet_rom_path[0] = '\0';
  } else {
    spectranet_rom_path[0] = '\0';
  }

  return source_rom_loaded;
}

void
spectranet_page( int via_io )
{
  if( spectranet_paged )
    return;

  spectranet_paged = 1;
  spectranet_paged_via_io = via_io;
  machine_current->ram.romcs = 1;
  machine_current->memory_map();
  debugger_event( page_event );
}

void
spectranet_nmi( void )
{
  nmi_flipflop = 1;
  spectranet_page( 0 );
}

void
spectranet_unpage( void )
{
  vault_gate_exit();
  if( !spectranet_paged )
    return;

  spectranet_im1_handoff = 0;
  spectranet_paged = 0;
  spectranet_paged_via_io = 0;
  machine_current->ram.romcs = 0;
  machine_current->memory_map();
  debugger_event( unpage_event );
}

void
spectranet_retn( void )
{
  nmi_flipflop = 0;
}

void
spectranet_m1_early( libspectrum_word address )
{
  if( settings_current.spectranet_disable ) return;
  if( spectranet_im1_handoff == SPECTRANET_IM1_RET_FETCHED ) {
    /* The previous RET has completed both stack reads. Restore ROMCS before
       the first opcode fetch at the interrupted return address. */
    spectranet_im1_handoff = SPECTRANET_IM1_IDLE;
    machine_current->ram.romcs = 1;
    machine_current->memory_map();
  }
  if( spectranet_im1_handoff ) return;

  if( address == 0x0038 && spectranet_paged &&
      expansion_bus_has_active_downstream(
        PERIPH_TYPE_SPECTRANET, EXPANSION_BUS_CAP_AUTOMAP ) ) {
    /* The downstream ROM chain sees the unmodified $0038 address. Keep the
       logical page state while it handles the interrupt. */
    spectranet_im1_handoff = SPECTRANET_IM1_WAIT_EI;
    machine_current->memory_map();
    return;
  }

  if( expansion_bus_has_active_downstream(
        PERIPH_TYPE_SPECTRANET, EXPANSION_BUS_CAP_AUTOMAP ) ) return;

  if( address == 0x0008 || ( address & 0xfff8 ) == 0x3ff8 )
    spectranet_page( 0 );

  if( address == spectranet_programmable_trap &&
      spectranet_programmable_trap_active &&
      ( !spectranet_paged || address >= 0x4000 ) )
    event_add( 0, z80_nmi_event );
}

void
spectranet_m1_late( libspectrum_word address )
{
  if( spectranet_im1_handoff ) return;

  if( address == 0x007c )
    spectranet_unpage();
}

void
spectranet_vault_m1( libspectrum_word address )
{
  if( vault_gate_tracking() ) {
    memory_page *page = &memory_map_read[address >> MEMORY_PAGE_SIZE_LOGARITHM];
    bool owned = address >= 0x2000 && address < 0x3000 && spectranet_romcs_active() &&
                 page->source == spectranet_source && page->page_num < 0x20 &&
                 page->page == spectranet_current_map[address >> MEMORY_PAGE_SIZE_LOGARITHM].page &&
                 memory_current_screen == 5 && !settings_current.writable_roms && !rzx_playback;
    vault_gate_fetch(owned, address, page->page_num, owned ? page->page - page->offset : NULL);
  }
}

void
spectranet_vault_mapping_changed( void )
{
  /* Called after all ROMCS devices applied their mappings. A remap is not
     an M1 and cannot start a prearmed invocation. */
  if( vault_gate_private() ) spectranet_vault_m1( 0x2000 );
}

static void
spectranet_im1_opcode( libspectrum_word address, libspectrum_byte opcode )
{
  /* This observer sees the actual fetched byte, unlike the device's M1-end
     callback, which receives only the address. The instruction executes only
     after this callback returns. */
  if( spectranet_im1_handoff == SPECTRANET_IM1_WAIT_EI ) {
    if( opcode == 0xfb )
      spectranet_im1_handoff = SPECTRANET_IM1_EXPECT_RET;
  } else if( spectranet_im1_handoff == SPECTRANET_IM1_EXPECT_RET ) {
    if( opcode == 0xc9 ) {
      spectranet_im1_handoff = SPECTRANET_IM1_RET_FETCHED;
    } else {
      spectranet_im1_handoff = SPECTRANET_IM1_FAILED;
      ui_error( UI_ERROR_ERROR,
                "Spectranet IM1 handoff: EI not followed by RET (PC=%04x, opcode=%02x)",
                address, opcode );
      fuse_abort();
    }
  }
}

libspectrum_word
spectranet_downstream_address( libspectrum_word address )
{
  if( spectranet_paged && !spectranet_im1_handoff &&
      deny_downstream_a15 && address < 0x4000 )
    return address | 0x8000;

  return address;
}

int
spectranet_romcs_active( void )
{
  return spectranet_paged && !spectranet_im1_handoff;
}

int
spectranet_programmable_trap_is( libspectrum_word address )
{
  return spectranet_programmable_trap_active &&
         spectranet_programmable_trap == address;
}

int
spectranet_nmi_flipflop( void )
{
  return nmi_flipflop;
}

void
spectranet_map_page( int dest, int source )
{
  int i;
  /* The verified ROM copies the display by paging A through these three
     banks in order. B stays pinned and every opcode fetch is still checked. */
  int previous = spectranet_current_map[MEMORY_PAGES_IN_4K].page_num;
  if( !( dest == 1 && vault_gate_armed() &&
         ( ( previous == SPECTRANEXT_CONTROLLER_PAGE && source == SPECTRANET_NMI_SCREEN_FIRST ) ||
           ( previous == SPECTRANET_NMI_SCREEN_FIRST && source == SPECTRANET_NMI_SCREEN_SECOND ) ||
           ( previous == SPECTRANET_NMI_SCREEN_SECOND && source == SPECTRANEXT_CONTROLLER_PAGE ) ) ) )
    vault_gate_exit();
  int w5100_page = source >= 0x40 && source < 0x48;
  int xfs_page = (source == XFS_SPECTRANET_PAGE);
  int spectranext_config_page = (source == SPECTRANEXT_CONTROLLER_PAGE);
  int flash_page = source >= 0x00 && source < 0x20;

  for( i = 0; i < MEMORY_PAGES_IN_4K; i++ )
    spectranet_current_map[dest * MEMORY_PAGES_IN_4K + i] =
      spectranet_full_map[source * MEMORY_PAGES_IN_4K + i];

  switch( dest )
  {
    case 0:
      spectranet_w5100_paged_0 = w5100_page;
      spectranet_xfs_paged_0 = xfs_page;
      spectranet_spectranext_config_paged_0 = spectranext_config_page;
      spectranet_flash_paged_0 = flash_page;
      break;
    case 1: 
      spectranet_w5100_paged_a = w5100_page;
      spectranet_xfs_paged_a = xfs_page;
      spectranet_spectranext_config_paged_a = spectranext_config_page;
      spectranet_flash_paged_a = flash_page;
      break;
    case 2:
      spectranet_w5100_paged_b = w5100_page;
      spectranet_xfs_paged_b = xfs_page;
      spectranet_spectranext_config_paged_b = spectranext_config_page;
      spectranet_flash_paged_b = flash_page;
      break;
    case 3:
      spectranet_w5100_paged_3 = w5100_page;
      spectranet_xfs_paged_3 = xfs_page;
      spectranet_spectranext_config_paged_3 = spectranext_config_page;
      spectranet_flash_paged_3 = flash_page;
      break;
  }
}

uint8_t *
spectranet_ram_page( uint8_t page )
{
  if( !spectranet_memory_allocated || page < SPECTRANET_RAM_BASE ||
      page >= SPECTRANET_RAM_BASE + SPECTRANET_RAM_LENGTH / SPECTRANET_PAGE_LENGTH )
    return NULL;

  return spectranet_full_map[ page * MEMORY_PAGES_IN_4K ].page;
}

static void
spectranet_hard_reset( void )
{
  spectranet_map_page( 0, 0x00 );
  spectranet_map_page( 1, 0xff ); /* Map something into 0x1000 to 0x1fff */
  spectranet_map_page( 2, 0xff ); /* And 0x2000 to 0x2fff */
  spectranet_map_page( 3, 0xc0 );

  spectranet_programmable_trap = 0x0000;
  spectranet_programmable_trap_active = 0;
  trap_write_msb = 0;
  deny_downstream_a15 = 1;

  nmi_flipflop = 0;
  spectranet_control_register = 0;
}

static void
spectranet_reset( int hard_reset )
{
  vault_gate_invalidate();
  spectranet_im1_handoff = 0;
  spectranet_map_page( 0, 0x00 );
  spectranet_map_page( 3, 0xc0 );
  if( !periph_is_active( PERIPH_TYPE_SPECTRANET ) ) {
    spectranet_available = 0;
    spectranet_paged = 0;
    return;
  }

  if( !spectranet_rom_loaded ) {
    settings_current.spectranet = 0;
    spectranet_available = 0;
    spectranet_paged = 0;
    periph_activate_type( PERIPH_TYPE_SPECTRANET, 0 );
    return;
  }

  if( nic_w5100_enable( w5100 ) ) {
    ui_error( UI_ERROR_WARNING,
              "Networking blocked (loopback/firewall?); Spectranet disabled" );
    settings_current.spectranet = 0;
    settings_current.spectranet_disable = 1;
    spectranet_available = 0;
    spectranet_paged = 0;
    periph_activate_type( PERIPH_TYPE_SPECTRANET, 0 );
    return;
  }

  spectranet_available = 1;

  spectranet_paged =
    expansion_bus_romcs_granted_on_reset( PERIPH_TYPE_SPECTRANET ) &&
    !settings_current.spectranet_disable;

  if( hard_reset ) {
    spectranet_hard_reset();
  }
  
  controller_job_cancel_and_wait();
  controller_job_poll(0);
  controller_job_poll(1);
  match_reset();

  // Reset XFS filesystem whenever Spectranet resets (hard or soft)
  // This ensures XFS state is clean on Spectrum reboot
  xfs_reset();

  if( spectranet_paged ) {
    machine_current->ram.romcs = 1;
    machine_current->memory_map();
  }

  nic_w5100_reset( w5100 );
}

static void
spectranet_memory_map( void )
{
  if( !spectranet_paged || spectranet_im1_handoff ) return;

  memory_map_romcs_full( spectranet_current_map );
}

static void
spectranet_activate( void )
{
  if( !spectranet_memory_allocated ) {

    int i, j;
    libspectrum_byte *rom;
    libspectrum_byte *ram;

    libspectrum_byte *fake_bank =
      memory_pool_allocate_persistent( 0x1000, 1 );
    memset( fake_bank, 0xff, 0x1000 );

    /* Start of by mapping the fake data in everywhere */
    for( i = 0; i < SPECTRANET_PAGES; i++ )
      for( j = 0; j < MEMORY_PAGES_IN_4K; j++ ) {
        memory_page *page = &spectranet_full_map[i * MEMORY_PAGES_IN_4K + j];
        page->writable = 0;
        page->contended = 0;
        page->source = spectranet_source;
        page->save_to_snapshot = 0;
        page->page_num = i;
        page->offset = j * MEMORY_PAGE_SIZE;
        page->page = fake_bank + page->offset;
      }

    /* Pages 0x00 to 0x1f are the flash ROM */
    rom = memory_pool_allocate_persistent( SPECTRANET_ROM_LENGTH, 1 );
    memset( rom, 0xff, SPECTRANET_ROM_LENGTH );

    for( i = 0; i < SPECTRANET_ROM_LENGTH / SPECTRANET_PAGE_LENGTH; i++ ) {
      int base = (SPECTRANET_ROM_BASE + i) * MEMORY_PAGES_IN_4K;
      for( j = 0; j < MEMORY_PAGES_IN_4K; j++ ) {
        memory_page *page = &spectranet_full_map[base + j];
        page->page = rom + (i * MEMORY_PAGES_IN_4K + j) * MEMORY_PAGE_SIZE;
      }
    }

    flash_am29f010_init( flash_rom, rom );

    /* Pages 0x40 to 0x47 are the W5100 registers - handled in readbyte()
       and writebyte() */

    /* Page 0x48 contains executable controller code in its lower 2 KiB.
       readbyte() dispatches controller data accesses through the peripheral
       callback, but Z80 opcode fetches use memory_page.page directly, so both
       2 KiB mappings must point at the controller object as well. */
    {
      int base = SPECTRANEXT_CONTROLLER_PAGE * MEMORY_PAGES_IN_4K;
      libspectrum_byte *controller_page =
        (libspectrum_byte *)(void *)&spectranext_controller;

      for( j = 0; j < MEMORY_PAGES_IN_4K; j++ ) {
        memory_page *page = &spectranet_full_map[base + j];
        page->page = controller_page + j * MEMORY_PAGE_SIZE;
      }
    }

    /* Pages 0xc0 to 0xff are the RAM */
    ram = memory_pool_allocate_persistent( SPECTRANET_RAM_LENGTH, 1 );

    spectranet_rom_loaded = spectranet_load_flash_rom( rom );

    for( i = 0; i < SPECTRANET_RAM_LENGTH / SPECTRANET_PAGE_LENGTH; i++ ) {
      int base = (SPECTRANET_RAM_BASE + i) * MEMORY_PAGES_IN_4K;
      for( j = 0; j < MEMORY_PAGES_IN_4K; j++ ) {
        memory_page *page = &spectranet_full_map[base + j];
        page->writable = 1;
        page->page = ram + (i * MEMORY_PAGES_IN_4K + j) * MEMORY_PAGE_SIZE;
      }
    }

    spectranet_memory_allocated = 1;

    spectranet_map_page( 0, 0x00 );
    spectranet_map_page( 3, 0xc0 );

    spectranet_hard_reset();
  } else if( !spectranet_rom_loaded ) {
    spectranet_rom_loaded = spectranet_load_flash_rom(
      spectranet_full_map[SPECTRANET_ROM_BASE * MEMORY_PAGES_IN_4K].page );
  }
  
  xfs_init();
}

static void
spectranet_enabled_snapshot( libspectrum_snap *snap )
{
  settings_current.spectranet = libspectrum_snap_spectranet_active( snap );
}

static void
spectranet_from_snapshot( libspectrum_snap *snap )
{
  vault_gate_invalidate();
  /* A snapshot restores architectural paging, not an in-flight bus cycle. */
  spectranet_im1_handoff = 0;
  if( !libspectrum_snap_spectranet_active( snap ) )
    return;

  if( periph_is_active( PERIPH_TYPE_SPECTRANET ) ) {

    spectranet_programmable_trap =
      libspectrum_snap_spectranet_programmable_trap( snap );
    spectranet_programmable_trap_active = 
      libspectrum_snap_spectranet_programmable_trap_active( snap );
    trap_write_msb =
      libspectrum_snap_spectranet_programmable_trap_msb( snap );

    settings_current.spectranet_disable =
      libspectrum_snap_spectranet_all_traps_disabled( snap );
    deny_downstream_a15 =
      libspectrum_snap_spectranet_deny_downstream_a15( snap );

    spectranet_map_page( 1, libspectrum_snap_spectranet_page_a( snap ) );
    spectranet_map_page( 2, libspectrum_snap_spectranet_page_b( snap ) );

    nmi_flipflop = libspectrum_snap_spectranet_nmi_flipflop( snap );

    if( libspectrum_snap_spectranet_paged( snap ) ) {
      spectranet_page( libspectrum_snap_spectranet_paged_via_io( snap ) );
      memory_map_romcs_full( spectranet_current_map );
    }
    else
      spectranet_unpage();

    nic_w5100_from_snapshot( w5100,
      libspectrum_snap_spectranet_w5100( snap, 0 ) );

    memcpy(
      spectranet_full_map[SPECTRANET_ROM_BASE * MEMORY_PAGES_IN_4K].page,
      libspectrum_snap_spectranet_flash( snap, 0 ), SPECTRANET_ROM_LENGTH );
    memcpy(
      spectranet_full_map[SPECTRANET_RAM_BASE * MEMORY_PAGES_IN_4K].page,
      libspectrum_snap_spectranet_ram( snap, 0 ), SPECTRANET_RAM_LENGTH );
  }
}

static void
spectranet_to_snapshot( libspectrum_snap *snap )
{
  libspectrum_byte *snap_buffer, *src;

  int active = periph_is_active( PERIPH_TYPE_SPECTRANET );
  libspectrum_snap_set_spectranet_active( snap, active );

  if( !active )
    return;

  libspectrum_snap_set_spectranet_paged( snap, spectranet_paged );
  libspectrum_snap_set_spectranet_paged_via_io( snap, spectranet_paged_via_io );
  libspectrum_snap_set_spectranet_programmable_trap( snap,
    spectranet_programmable_trap );
  libspectrum_snap_set_spectranet_programmable_trap_active( snap,
    spectranet_programmable_trap_active );
  libspectrum_snap_set_spectranet_programmable_trap_msb( snap, trap_write_msb );
  libspectrum_snap_set_spectranet_deny_downstream_a15(
    snap, deny_downstream_a15 );
  libspectrum_snap_set_spectranet_nmi_flipflop( snap, nmi_flipflop );

  libspectrum_snap_set_spectranet_all_traps_disabled( snap,
    settings_current.spectranet_disable );
  libspectrum_snap_set_spectranet_rst8_trap_disabled( snap, 0 );
  libspectrum_snap_set_spectranet_page_a(
    snap, spectranet_current_map[1 * MEMORY_PAGES_IN_4K].page_num );
  libspectrum_snap_set_spectranet_page_b(
    snap, spectranet_current_map[2 * MEMORY_PAGES_IN_4K].page_num );

  libspectrum_snap_set_spectranet_w5100( snap, 0,
    nic_w5100_to_snapshot( w5100 ) );

  snap_buffer = libspectrum_new( libspectrum_byte, SPECTRANET_ROM_LENGTH );

  src = spectranet_full_map[SPECTRANET_ROM_BASE * MEMORY_PAGES_IN_4K].page;
  memcpy( snap_buffer, src, SPECTRANET_ROM_LENGTH );
  libspectrum_snap_set_spectranet_flash( snap, 0, snap_buffer );

  snap_buffer = libspectrum_new( libspectrum_byte, SPECTRANET_RAM_LENGTH );

  src = spectranet_full_map[SPECTRANET_RAM_BASE * MEMORY_PAGES_IN_4K].page;
  memcpy( snap_buffer, src, SPECTRANET_RAM_LENGTH );
  libspectrum_snap_set_spectranet_ram( snap, 0, snap_buffer );
}

static module_info_t spectranet_module_info = {

  /* .reset = */ spectranet_reset,
  /* .romcs = */ spectranet_memory_map,
  /* .snapshot_enabled = */ spectranet_enabled_snapshot,
  /* .snapshot_from = */ spectranet_from_snapshot,
  /* .snapshot_to = */ spectranet_to_snapshot,

};

static void
spectranet_page_0( libspectrum_word port, libspectrum_byte data )
{
  spectranet_map_page( 0, data );
  if( !spectranet_im1_handoff )
    memory_map_romcs_full( spectranet_current_map );
}

static void
spectranet_page_a( libspectrum_word port, libspectrum_byte data )
{
  spectranet_map_page( 1, data );
  if( !spectranet_im1_handoff )
    memory_map_romcs_full( spectranet_current_map );
}

static void
spectranet_page_b( libspectrum_word port, libspectrum_byte data )
{
  spectranet_map_page( 2, data );
  if( !spectranet_im1_handoff )
    memory_map_romcs_full( spectranet_current_map );
}

static void
spectranet_page_3( libspectrum_word port, libspectrum_byte data )
{
  spectranet_map_page( 3, data );
  if( !spectranet_im1_handoff )
    memory_map_romcs_full( spectranet_current_map );
}

static libspectrum_byte
spectranet_cpld_version( libspectrum_word port, libspectrum_byte *attached )
{
  *attached = 0xff; /* TODO: check this */
  return SPECTRANET_CPLD_VERSION;
}

static void
spectranet_trap( libspectrum_word port, libspectrum_byte data )
{
  if( trap_write_msb )
    spectranet_programmable_trap =
      (spectranet_programmable_trap & 0x00ff) | (data << 8);
  else
    spectranet_programmable_trap =
      (spectranet_programmable_trap & 0xff00) | data;

  trap_write_msb = !trap_write_msb;
}

static libspectrum_byte
spectranet_control_read( libspectrum_word port, libspectrum_byte *attached )
{
  libspectrum_byte b = ula_last_byte() & 0x07;
  if( spectranet_programmable_trap_active )
    b |= 0x08;
  if( ( machine_current->capabilities &
    LIBSPECTRUM_MACHINE_CAPABILITY_128_MEMORY ) &&
    machine_current->ram.last_byte & 0x08 )
    b |= 0x10;

  /* Spectranext detection expects bit 7 to read back inverted. */
  b |= ( spectranet_control_register ^ 0x80 ) & 0x80;

  *attached = 0xff; /* TODO: check this */

  return b;
}

static void
spectranet_control_write( libspectrum_word port, libspectrum_byte data )
{
  spectranet_control_register = data & 0x80;

  if( data & 0x01 )
    spectranet_page( 1 );
  else if( spectranet_paged_via_io )
    spectranet_unpage();

  spectranet_programmable_trap_active = data & 0x08;
}

/* Firmware uses $073B bit 0 to guard native esxDOS calls. Leaving this
   port floating can advertise a nonexistent DivMMC and enter its RST 8
   service. Report the configured peripheral; writes do not switch modes. */
static libspectrum_byte
spectranext_compatibility_read( libspectrum_word port, libspectrum_byte *attached )
{
  *attached = 0xff;
  return periph_is_active( PERIPH_TYPE_DIVMMC ) ? 1 : 0;
}

static void
spectranext_compatibility_write( libspectrum_word port, libspectrum_byte data )
{
  if( port == SPECTRANEXT_PREARM_PORT && data == SPECTRANEXT_PREARM_VALUE &&
      !settings_current.spectranet_disable ) {
    memory_page *page = &spectranet_current_map[2 * MEMORY_PAGES_IN_4K];
    vault_gate_prearm(page->page_num, spectranet_romcs_active() && page->source == spectranet_source
                                      ? page->page - page->offset : NULL);
  }
}

static const periph_port_t spectranet_ports[] = {
  { 0xffff, 0x003b, NULL, spectranet_page_a },
  { 0xffff, 0x013b, NULL, spectranet_page_b },
  { 0xffff, 0x023b, spectranet_cpld_version, spectranet_trap },
  { 0xffff, 0x033b, spectranet_control_read, spectranet_control_write },
  { 0xffff, 0x043b, NULL, spectranext_stdout_write },
  { 0xffff, 0x053b, NULL, spectranet_page_0 },
  { 0xffff, 0x063b, NULL, spectranet_page_3 },
  { 0xffff, 0x073b, spectranext_compatibility_read, spectranext_compatibility_write },
  { 0, 0, NULL, NULL }
};

static const periph_t spectranet_periph = {
  /* .option = */ &settings_current.spectranet,
  /* .ports = */ spectranet_ports,
  /* .hard_reset = */ 1,
  /* .activate = */ spectranet_activate,
};

static int
spectranet_bus_active( void )
{
  return spectranet_available;
}

static const expansion_bus_device_t spectranet_bus_device = {
  /* .type = */ PERIPH_TYPE_SPECTRANET,
  /* .position = */ EXPANSION_BUS_POSITION_SPECTRANET,
  /* .capabilities = */ EXPANSION_BUS_CAP_RESET_ROM |
                        EXPANSION_BUS_CAP_NMI_ROM,
  /* .active = */ spectranet_bus_active,
  /* .m1_begin = */ spectranet_m1_early,
  /* .m1_end = */ spectranet_m1_late,
  /* .downstream_address = */ spectranet_downstream_address,
  /* .nmi_suppressed = */ spectranet_nmi_flipflop,
  /* .nmi_page = */ spectranet_nmi,
  /* .retn = */ spectranet_retn,
};

static const expansion_bus_observer_t spectranet_im1_observer = {
  /* .active = */ spectranet_bus_active,
  /* .m1_begin = */ NULL,
  /* .m1_end_begin = */ NULL,
  /* .m1_end = */ spectranet_im1_opcode,
  /* .reset = */ NULL,
};

static int
spectranet_init( void *context )
{
  module_register( &spectranet_module_info );
  spectranet_source = memory_source_register( "Spectranext" );
  periph_register( PERIPH_TYPE_SPECTRANET, &spectranet_periph );
  expansion_bus_register( &spectranet_bus_device );
  expansion_bus_register_observer( &spectranet_im1_observer );
  spectranext_esxdos_register();
  periph_register_paging_events( event_type_string, &page_event,
				 &unpage_event );

  dns_resolver_init();
  spectranext_controller_init();
  w5100 = nic_w5100_alloc();
  flash_rom = flash_am29f010_alloc();

  return 0;
}

static void
spectranet_end( void )
{
  controller_job_shutdown();
  vault_gate_shutdown();
  match_reset();
  nic_w5100_free( w5100 );
  w5100 = NULL;
  flash_am29f010_free( flash_rom );
}

void
spectranet_register_startup( void )
{
  startup_manager_module dependencies[] = {
    STARTUP_MANAGER_MODULE_DEBUGGER,
    STARTUP_MANAGER_MODULE_MEMORY,
    STARTUP_MANAGER_MODULE_SETUID,
  };
  startup_manager_register( STARTUP_MANAGER_MODULE_SPECTRANET, dependencies,
                            ARRAY_SIZE( dependencies ), spectranet_init, NULL,
                            spectranet_end );
}

static libspectrum_word
get_w5100_register( memory_page *page, libspectrum_word address )
{
  libspectrum_word base_address =
    ( page->page_num - SPECTRANET_BUFFER_BASE ) * SPECTRANET_PAGE_LENGTH;
  return base_address + ( address & 0xfff );
}


libspectrum_byte
spectranet_w5100_read( memory_page *page, libspectrum_word address )
{
  return nic_w5100_read( w5100, get_w5100_register( page, address ) );
}

void
spectranet_w5100_write( memory_page *page, libspectrum_word address, libspectrum_byte b )
{
  address &= 0xfff;
  nic_w5100_write( w5100, get_w5100_register( page, address ), b );
}

libspectrum_byte
spectranet_xfs_read( memory_page *page, libspectrum_word address )
{
  return xfs_read( page, address );
}

void
spectranet_xfs_write( memory_page *page, libspectrum_word address, libspectrum_byte b )
{
  xfs_write( page, address, b );
}

libspectrum_byte
spectranet_spectranext_config_read( memory_page *page, libspectrum_word address )
{
  if( vault_gate_private() && address >= 0x1000 && address < 0x2000 )
    return vault_gate_read(address & 0xfff);
  return spectranext_controller_read( page, address );
}

void
spectranet_spectranext_config_write( memory_page *page, libspectrum_word address, libspectrum_byte b )
{
  if( vault_gate_private() && address >= 0x1000 && address < 0x2000 ) {
    vault_gate_write(address & 0xfff, b);
    return;
  }
  if( vault_gate_private() ) vault_gate_exit();
  spectranext_controller_write( page, address, b );
}

libspectrum_byte
spectranet_flash_rom_read( memory_page *page, libspectrum_word address )
{
  int flash_page = page->page_num / 4;
  libspectrum_word flash_address =
    (page->page_num % 4) * SPECTRANET_PAGE_LENGTH + (address & 0xfff);
  return flash_am29f010_read( flash_rom, flash_page, flash_address );
}

void
spectranet_flash_rom_write( libspectrum_word address, libspectrum_byte b )
{
  if( address < 0x4000 && vault_gate_protects(
        spectranet_current_map[address >> MEMORY_PAGE_SIZE_LOGARITHM].page_num ) ) return;
  /* The backing array can be reached through each flash mapping. */
  if( address < 0x4000 && spectranet_current_map[address >> MEMORY_PAGE_SIZE_LOGARITHM].page_num < 32 )
    vault_gate_invalidate();
  if( vault_gate_private() ) return;
  int pageb_page = spectranet_current_map[2 * MEMORY_PAGES_IN_4K].page_num;
  
  if( pageb_page < SPECTRANET_ROM_LENGTH / SPECTRANET_PAGE_LENGTH ) {
    /* Which 16Kb flash page are we accessing */
    int flash_page = pageb_page / 4;
    /* And at what offset into that page */
    libspectrum_word flash_address = (pageb_page % 4) * SPECTRANET_PAGE_LENGTH + (address & 0xfff);
    if( flash_am29f010_write_pending(flash_rom) ) vault_gate_invalidate();
    flash_am29f010_write( flash_rom, flash_page, flash_address, b );
    spectranet_save_flash_rom();
  }
}

libspectrum_byte*
spectranet_get_config_page( void )
{
  if( !spectranet_memory_allocated ) {
    return NULL;
  }

  // Configuration page is 0x1F (31)
  // Get the first memory page of the configuration page
  const memory_page* first_page = &spectranet_full_map[0x1F * MEMORY_PAGES_IN_4K];
  
  // The page->page pointer points to the start of the 4KB ROM page
  return first_page->page;
}


// Access Spectranet ROM page 0x1F (configuration page) via memory map
const uint8_t* spectranet_config_get_memory(void)
{
    return (const uint8_t*)spectranet_get_config_page();
}

int
spectranet_dump_ram( const char *filename )
{
  libspectrum_byte *src;

  if( !spectranet_memory_allocated ) return 1;

  src = spectranet_full_map[SPECTRANET_RAM_BASE * MEMORY_PAGES_IN_4K].page;
  if( !src ) return 1;

  return utils_write_file( filename, src, SPECTRANET_RAM_LENGTH );
}

spectranet_paging_info_t
spectranet_get_paging_info( void )
{
  spectranet_paging_info_t info;

  info.available = spectranet_available;
  info.paged = spectranet_paged;

  if( spectranet_memory_allocated ) {
    info.page_0 = spectranet_current_map[0 * MEMORY_PAGES_IN_4K].page_num;
    info.page_a = spectranet_current_map[1 * MEMORY_PAGES_IN_4K].page_num;
    info.page_b = spectranet_current_map[2 * MEMORY_PAGES_IN_4K].page_num;
    info.page_3 = spectranet_current_map[3 * MEMORY_PAGES_IN_4K].page_num;
  } else {
    info.page_0 = 0xff;
    info.page_a = 0xff;
    info.page_b = 0xff;
    info.page_3 = 0xff;
  }

  return info;
}

// Read 16-bit little-endian value from memory
static uint16_t read_uint16(const uint8_t* memory, uint16_t offset)
{
    return memory[offset] | (memory[offset + 1] << 8);
}

// Write 16-bit little-endian value to memory
static void write_uint16(uint8_t* memory, uint16_t offset, uint16_t value)
{
    memory[offset] = value & 0xFF;
    memory[offset + 1] = (value >> 8) & 0xFF;
}

// Find a section in the configuration
static const uint8_t* find_section(const uint8_t* memory, uint16_t section_id, uint16_t* section_size)
{
    uint16_t total_size = read_uint16(memory, 0);
    uint16_t pointer = 2;

    while (pointer < total_size && pointer < SPECTRANET_CONFIG_PAGE_SIZE - 4)
    {
        uint16_t current_section_id = read_uint16(memory, pointer);
        pointer += 2;
        
        if (current_section_id == section_id)
        {
            *section_size = read_uint16(memory, pointer);
            return memory + pointer;
        }
        
        // Skip this section
        uint16_t skip_size = read_uint16(memory, pointer);
        pointer += 2 + skip_size;
    }

    return NULL;
}

// Find insertion point for a new section (returns offset where section should be inserted)
static uint16_t find_section_insertion_point(uint8_t* memory, uint16_t section_id)
{
    uint16_t total_size = read_uint16(memory, 0);
    
    // Handle empty or uninitialized configuration
    if (total_size == 0 || total_size == 0xFFFF || total_size >= SPECTRANET_CONFIG_PAGE_SIZE)
    {
        return 2; // Insert right after total_size field
    }
    
    uint16_t pointer = 2;

    while (pointer < total_size && pointer < SPECTRANET_CONFIG_PAGE_SIZE - 4)
    {
        uint16_t current_section_id = read_uint16(memory, pointer);
        pointer += 2;
        
        if (current_section_id == section_id)
        {
            return pointer - 2; // Section already exists
        }
        
        // Skip this section
        uint16_t skip_size = read_uint16(memory, pointer);
        pointer += 2 + skip_size;
    }

    return pointer; // Insert at end
}

// Create a new section if it doesn't exist, return pointer to section
static uint8_t* ensure_section_exists(uint8_t* memory, uint16_t section_id, uint16_t* section_size_out)
{
    uint16_t section_size;
    const uint8_t* existing = find_section(memory, section_id, &section_size);
    if (existing != NULL)
    {
        *section_size_out = section_size;
        return (uint8_t*)existing;
    }

    // Need to create new section
    uint16_t total_size = read_uint16(memory, 0);
    
    // Initialize configuration if empty
    if (total_size == 0 || total_size == 0xFFFF)
    {
        total_size = 2; // Just the total_size field
        write_uint16(memory, 0, total_size);
    }
    
    uint16_t insert_offset = find_section_insertion_point(memory, section_id);
    
    // Check if we have space (section header + terminator)
    if (insert_offset + 4 + 2 > SPECTRANET_CONFIG_PAGE_SIZE - 2)
    {
        return NULL; // Not enough space
    }

    // Create empty section: [section_id] [size=0] (no items yet)
    // section-size is the size of items data only, not including section-id and section-size fields
    write_uint16(memory, insert_offset, section_id);
    write_uint16(memory, insert_offset + 2, 0); // Size = 0 (no items yet)
    
    // Update total size
    // Total size = insert_offset + 2 (section_id) + 2 (section_size) + 0 (items) = insert_offset + 4
    uint16_t new_total_size = insert_offset + 4;
    write_uint16(memory, 0, new_total_size);
    
    // Ensure terminator is present
    memory[new_total_size] = 0xFF;
    memory[new_total_size + 1] = 0xFF;
    
    *section_size_out = 0; // Empty section has 0 items
    return memory + insert_offset + 2;
}

// Append a new item to a section
static int append_item_to_section(uint8_t* section_start, uint16_t* section_size, uint8_t item_id, const void* data, uint16_t data_size)
{
    // section_start points to section_size field
    // section_size is the size of items data only (item IDs + cfg data)
    uint8_t* section_data_start = section_start + 2; // After section_size field, where items start
    uint16_t current_items_size = *section_size; // Current size of items data
    
    // Check if we have space
    uint16_t new_item_size = 1 + data_size; // item_id (1 byte) + data
    uint16_t new_section_size = *section_size + new_item_size; // New size of items data
    
    // Calculate absolute offset in memory
    uint8_t* memory = (uint8_t*)spectranet_config_get_memory();
    uint16_t section_size_offset = (uint16_t)(section_start - memory); // Offset to section_size field
    uint16_t section_id_offset = section_size_offset - 2; // Offset to section_id field (section_size is 2 bytes after section_id)
    uint16_t total_size = read_uint16(memory, 0);
    
    // Check bounds: section_id (2) + section_size (2) + section_data (new_section_size)
    if (section_id_offset + 2 + 2 + new_section_size > SPECTRANET_CONFIG_PAGE_SIZE)
    {
        return -1; // Not enough space
    }
    
    // Append item
    uint8_t* item_ptr = section_data_start + current_items_size;
    *item_ptr = item_id;
    memcpy(item_ptr + 1, data, data_size);
    
    // Update section size
    write_uint16(memory, section_size_offset, new_section_size);
    *section_size = new_section_size;
    
    // Update total size if section grew
    // section_start points to section_size field, so:
    // - section_id is at section_size_offset - 2
    // - section_size is at section_size_offset
    // - section_data starts at section_size_offset + 2
    // - section_data ends at section_size_offset + 2 + new_section_size
    // So total_size = section_size_offset + 2 + new_section_size
    uint16_t new_total_size = section_size_offset + 2 + new_section_size;
    if (new_total_size > total_size)
    {
        write_uint16(memory, 0, new_total_size);
        // Ensure terminator
        memory[new_total_size] = 0xFF;
        memory[new_total_size + 1] = 0xFF;
    }
    
    return 0;
}

// Find an item within a section
static const uint8_t* find_item(const uint8_t* section_start, uint16_t section_size, uint8_t item_id, uint8_t* item_type, uint16_t* item_data_size)
{
    const uint8_t* pointer = section_start + 2; // Skip section size
    const uint8_t* section_end = section_start + 2 + section_size;

    while (pointer < section_end)
    {
        uint8_t current_item_id = *pointer;
        pointer++;

        if (current_item_id == item_id) // Exact match (type bits are part of the ID)
        {
            *item_type = current_item_id & CONFIG_ITEM_TYPE_MASK;
            
            switch (*item_type)
            {
                case CONFIG_ITEM_TYPE_STRING:
                {
                    // Find null terminator
                    const uint8_t* str_start = pointer;
                    while (pointer < section_end && *pointer != 0)
                    {
                        pointer++;
                    }
                    *item_data_size = (pointer - str_start) + 1; // Include null terminator
                    return str_start;
                }
                case CONFIG_ITEM_TYPE_BYTE:
                    *item_data_size = 1;
                    return pointer;
                case CONFIG_ITEM_TYPE_INT:
                    *item_data_size = 2;
                    return pointer;
                default:
                    return NULL;
            }
        }

        // Skip this item
        uint8_t skip_type = current_item_id & CONFIG_ITEM_TYPE_MASK;
        switch (skip_type)
        {
            case CONFIG_ITEM_TYPE_STRING:
                while (pointer < section_end && *pointer != 0)
                {
                    pointer++;
                }
                pointer++; // Skip null terminator
                break;
            case CONFIG_ITEM_TYPE_BYTE:
                pointer++;
                break;
            case CONFIG_ITEM_TYPE_INT:
                pointer += 2;
                break;
        }
    }

    return NULL;
}

// Get total configuration size
uint16_t spectranet_config_get_total_size(void)
{
    const uint8_t* memory = spectranet_config_get_memory();
    if (memory == NULL)
    {
        return 0;
    }
    return read_uint16(memory, 0);
}

// Check if configuration is valid
bool spectranet_config_is_valid(void)
{
    const uint8_t* memory = spectranet_config_get_memory();
    if (memory == NULL)
    {
        return false;
    }
    
    uint16_t total_size = read_uint16(memory, 0);
    
    // Check for terminator (0xFF 0xFF) at end
    if (total_size + 2 <= SPECTRANET_CONFIG_PAGE_SIZE)
    {
        if (memory[total_size] == 0xFF && memory[total_size + 1] == 0xFF)
        {
            return true;
        }
    }
    
    return false;
}

// Read string configuration item
int spectranet_config_get_string(uint16_t section_id, uint8_t item_id, char* buffer, size_t buffer_size)
{
    if (buffer == NULL || buffer_size == 0)
    {
        return -1;
    }

    const uint8_t* memory = spectranet_config_get_memory();
    if (memory == NULL)
    {
        return -1;
    }
    
    uint16_t section_size;
    const uint8_t* section = find_section(memory, section_id, &section_size);
    
    if (section == NULL)
    {
        return -1;
    }

    uint8_t item_type;
    uint16_t item_data_size;
    const uint8_t* item_data = find_item(section, section_size, item_id, &item_type, &item_data_size);
    
    if (item_data == NULL || item_type != CONFIG_ITEM_TYPE_STRING)
    {
        return -1;
    }

    // Copy string (item_data_size includes null terminator)
    size_t copy_size = (item_data_size < buffer_size) ? item_data_size : buffer_size - 1;
    memcpy(buffer, item_data, copy_size);
    buffer[copy_size] = '\0'; // Ensure null termination
    
    return 0;
}

// Read byte configuration item
int spectranet_config_get_byte(uint16_t section_id, uint8_t item_id, uint8_t* value)
{
    if (value == NULL)
    {
        return -1;
    }

    const uint8_t* memory = spectranet_config_get_memory();
    if (memory == NULL)
    {
        return -1;
    }
    
    uint16_t section_size;
    const uint8_t* section = find_section(memory, section_id, &section_size);
    
    if (section == NULL)
    {
        return -1;
    }

    uint8_t item_type;
    uint16_t item_data_size;
    const uint8_t* item_data = find_item(section, section_size, item_id, &item_type, &item_data_size);
    
    if (item_data == NULL || item_type != CONFIG_ITEM_TYPE_BYTE)
    {
        return -1;
    }

    *value = *item_data;
    return 0;
}

// Read int configuration item
int spectranet_config_get_int(uint16_t section_id, uint8_t item_id, uint16_t* value)
{
    if (value == NULL)
    {
        return -1;
    }

    const uint8_t* memory = spectranet_config_get_memory();
    if (memory == NULL)
    {
        return -1;
    }
    
    uint16_t section_size;
    const uint8_t* section = find_section(memory, section_id, &section_size);
    
    if (section == NULL)
    {
        return -1;
    }

    uint8_t item_type;
    uint16_t item_data_size;
    const uint8_t* item_data = find_item(section, section_size, item_id, &item_type, &item_data_size);
    
    if (item_data == NULL || item_type != CONFIG_ITEM_TYPE_INT)
    {
        return -1;
    }

    *value = read_uint16(item_data, 0);
    return 0;
}

// Write string configuration item (modifies ROM memory - use with caution!)
int spectranet_config_set_string(uint16_t section_id, uint8_t item_id, const char* value)
{
    vault_gate_invalidate();
    if (value == NULL)
    {
        return -1;
    }

    uint8_t* memory = (uint8_t*)spectranet_config_get_memory(); // Cast away const for writing
    if (memory == NULL)
    {
        return -1;
    }
    
    uint16_t section_size;
    uint8_t* section = ensure_section_exists(memory, section_id, &section_size);
    
    if (section == NULL)
    {
        return -1; // Failed to create section
    }

    uint8_t item_type;
    uint16_t item_data_size;
    uint8_t* item_data = (uint8_t*)find_item(section, section_size, item_id, &item_type, &item_data_size);
    
    if (item_data == NULL)
    {
        // Item doesn't exist - create it
        size_t value_len = strlen(value);
        uint16_t data_size = (uint16_t)(value_len + 1); // Include null terminator
        
        // Ensure item_id has correct type bits
        uint8_t typed_item_id = item_id | CONFIG_ITEM_TYPE_STRING;
        
        if (append_item_to_section(section, &section_size, typed_item_id, value, data_size) != 0)
        {
            return -1; // Failed to append item
        }
        return 0;
    }

    if (item_type != CONFIG_ITEM_TYPE_STRING)
    {
        return -1; // Wrong type
    }

    size_t value_len = strlen(value);
    if (value_len + 1 > item_data_size)
    {
        return -1; // New value too long for existing space
    }

    // Write new string
    memcpy(item_data, value, value_len);
    item_data[value_len] = '\0';
    
    return 0;
}

// Write byte configuration item
int spectranet_config_set_byte(uint16_t section_id, uint8_t item_id, uint8_t value)
{
    vault_gate_invalidate();
    uint8_t* memory = (uint8_t*)spectranet_config_get_memory();
    if (memory == NULL)
    {
        return -1;
    }
    
    uint16_t section_size;
    uint8_t* section = ensure_section_exists(memory, section_id, &section_size);
    
    if (section == NULL)
    {
        return -1; // Failed to create section
    }

    uint8_t item_type;
    uint16_t item_data_size;
    uint8_t* item_data = (uint8_t*)find_item(section, section_size, item_id, &item_type, &item_data_size);
    
    if (item_data == NULL)
    {
        // Item doesn't exist - create it
        // Ensure item_id has correct type bits
        uint8_t typed_item_id = item_id | CONFIG_ITEM_TYPE_BYTE;
        
        if (append_item_to_section(section, &section_size, typed_item_id, &value, 1) != 0)
        {
            return -1; // Failed to append item
        }
        return 0;
    }

    if (item_type != CONFIG_ITEM_TYPE_BYTE)
    {
        return -1;
    }

    *item_data = value;
    return 0;
}

// Write int configuration item
int spectranet_config_set_int(uint16_t section_id, uint8_t item_id, uint16_t value)
{
    vault_gate_invalidate();
    uint8_t* memory = (uint8_t*)spectranet_config_get_memory();
    if (memory == NULL)
    {
        return -1;
    }
    
    uint16_t section_size;
    const uint8_t* section = find_section(memory, section_id, &section_size);
    
    if (section == NULL)
    {
        return -1;
    }

    uint8_t item_type;
    uint16_t item_data_size;
    uint8_t* item_data = (uint8_t*)find_item(section, section_size, item_id, &item_type, &item_data_size);
    
    if (item_data == NULL)
    {
        return -1;
    }

    if (item_type != CONFIG_ITEM_TYPE_INT)
    {
        return -1;
    }

    write_uint16(item_data, 0, value);
    return 0;
}

#else /* !BUILD_SPECTRANET */

int
spectranet_romcs_active( void )
{
  return 0;
}

void
spectranet_register_startup( void )
{
}

void
spectranet_page( int via_io GCC_UNUSED )
{
}

void
spectranet_nmi( void )
{
}

void
spectranet_unpage( void )
{
}

void
spectranet_retn( void )
{
}

void
spectranet_m1_early( libspectrum_word address GCC_UNUSED )
{
}

void
spectranet_m1_late( libspectrum_word address GCC_UNUSED )
{
}

libspectrum_word
spectranet_downstream_address( libspectrum_word address )
{
  return address;
}

int
spectranet_programmable_trap_is( libspectrum_word address GCC_UNUSED )
{
  return 0;
}

int
spectranet_nmi_flipflop( void )
{
  return 0;
}

libspectrum_byte
spectranet_w5100_read( memory_page *page GCC_UNUSED,
  libspectrum_word address GCC_UNUSED )
{
  return 0xff;
}

void
spectranet_w5100_write( memory_page *page GCC_UNUSED,
  libspectrum_word address GCC_UNUSED, libspectrum_byte b GCC_UNUSED )
{
}

libspectrum_byte
spectranet_xfs_read( memory_page *page GCC_UNUSED,
  libspectrum_word address GCC_UNUSED )
{
  return 0xff;
}

void
spectranet_xfs_write( memory_page *page GCC_UNUSED,
  libspectrum_word address GCC_UNUSED, libspectrum_byte b GCC_UNUSED )
{
}

libspectrum_byte
spectranet_spectranext_config_read( memory_page *page GCC_UNUSED,
  libspectrum_word address GCC_UNUSED )
{
  return 0xff;
}

void
spectranet_spectranext_config_write( memory_page *page GCC_UNUSED,
  libspectrum_word address GCC_UNUSED, libspectrum_byte b GCC_UNUSED )
{
}

libspectrum_byte
spectranet_flash_rom_read( memory_page *page GCC_UNUSED,
  libspectrum_word address GCC_UNUSED )
{
  return 0xff;
}

void
spectranet_flash_rom_write( libspectrum_word address GCC_UNUSED,
  libspectrum_byte b GCC_UNUSED )
{
}

libspectrum_byte *
spectranet_get_config_page( void )
{
  return NULL;
}

const uint8_t *
spectranet_config_get_memory( void )
{
  return NULL;
}

int
spectranet_dump_ram( const char *filename GCC_UNUSED )
{
  return 1;
}

spectranet_paging_info_t
spectranet_get_paging_info( void )
{
  spectranet_paging_info_t info = { 0, 0, 0xff, 0xff, 0xff, 0xff };

  return info;
}

int
spectranet_config_get_string( uint16_t section_id GCC_UNUSED,
  uint8_t item_id GCC_UNUSED, char *buffer, size_t buffer_size )
{
  if( buffer && buffer_size ) buffer[0] = '\0';
  return -1;
}

int
spectranet_config_get_byte( uint16_t section_id GCC_UNUSED,
  uint8_t item_id GCC_UNUSED, uint8_t *value )
{
  if( value ) *value = 0;
  return -1;
}

int
spectranet_config_get_int( uint16_t section_id GCC_UNUSED,
  uint8_t item_id GCC_UNUSED, uint16_t *value )
{
  if( value ) *value = 0;
  return -1;
}

int
spectranet_config_set_string( uint16_t section_id GCC_UNUSED,
  uint8_t item_id GCC_UNUSED, const char *value GCC_UNUSED )
{
  return -1;
}

int
spectranet_config_set_byte( uint16_t section_id GCC_UNUSED,
  uint8_t item_id GCC_UNUSED, uint8_t value GCC_UNUSED )
{
  return -1;
}

int
spectranet_config_set_int( uint16_t section_id GCC_UNUSED,
  uint8_t item_id GCC_UNUSED, uint16_t value GCC_UNUSED )
{
  return -1;
}

uint16_t
spectranet_config_get_total_size( void )
{
  return 0;
}

bool
spectranet_config_is_valid( void )
{
  return false;
}

#endif /* BUILD_SPECTRANET */
