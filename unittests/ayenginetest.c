/* ayenginetest.c: AY engine rendering tests for the TurboSound chips

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License along
   with this program; if not, write to the Free Software Foundation, Inc.,
   51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sound/ay_engine.c"

#define CHECK(x) do { if( !(x) ) { \
  fprintf( stderr, "ayenginetest:%d: %s\n", __LINE__, #x ); exit( 1 ); \
} } while( 0 )

#define FRAME 70908
#define SAMPLES 1024

static fuse_machine_info test_machine;
fuse_machine_info *machine_current = &test_machine;
static int turbo_sound_active;

int
periph_is_active( periph_type type )
{
  return type == PERIPH_TYPE_TURBO_SOUND && turbo_sound_active;
}

libspectrum_dword
sound_interval_time( libspectrum_dword frame_time )
{
  return frame_time;
}

libspectrum_dword
sound_audio_position( void )
{
  return 0;
}

static Blip_Buffer *buffer;

/* Renders one frame of a tone on channel A of one chip, from a reset
   engine, and returns the samples it produced. */
static long
render_tone( int chip, blip_sample_t *samples )
{
  long count;

  ay_engine_reset();
  blip_buffer_clear( buffer, 1 );
  ay_engine_write( chip, 0, 0x40, 0 );
  ay_engine_write( chip, 7, 0x3e, 0 );
  ay_engine_write( chip, 8, 15, 0 );
  ay_engine_render( FRAME );
  blip_buffer_end_frame( buffer, FRAME );
  ay_engine_end_frame();
  count = blip_buffer_read_samples( buffer, samples, SAMPLES, 0 );
  CHECK( count > 0 );
  return count;
}

static int
silent( const blip_sample_t *samples, long count )
{
  long i;
  for( i = 0; i < count; i++ ) if( samples[i] ) return 0;
  return 1;
}

static void
chip_1_plays_like_chip_0_test( void )
{
  static blip_sample_t chip_0[SAMPLES], chip_1[SAMPLES];
  long count_0, count_1;

  turbo_sound_active = 1;
  count_0 = render_tone( 0, chip_0 );
  count_1 = render_tone( 1, chip_1 );
  CHECK( !silent( chip_0, count_0 ) );
  CHECK( count_0 == count_1 );
  CHECK( !memcmp( chip_0, chip_1, count_0 * sizeof( chip_0[0] ) ) );
}

static void
chip_1_is_silent_without_turbo_sound_test( void )
{
  static blip_sample_t samples[SAMPLES];
  long count;

  turbo_sound_active = 0;
  count = render_tone( 1, samples );
  CHECK( silent( samples, count ) );
  CHECK( ay_engine_register_value( 1, 8 ) == 0 );
}

int
main( void )
{
  test_machine.capabilities = LIBSPECTRUM_MACHINE_CAPABILITY_AY;
  test_machine.timings.tstates_per_frame = FRAME;

  buffer = new_Blip_Buffer();
  CHECK( buffer );
  blip_buffer_set_clock_rate( buffer, 3546900 );
  CHECK( !blip_buffer_set_sample_rate( buffer, 44100, 1000 ) );
  CHECK( !ay_engine_init( 100, SOUND_STEREO_AY_NONE, 0 ) );
  ay_engine_set_outputs( buffer, buffer, SOUND_STEREO_AY_NONE );

  chip_1_plays_like_chip_0_test();
  chip_1_is_silent_without_turbo_sound_test();

  ay_engine_end();
  delete_Blip_Buffer( &buffer );
  printf( "ayenginetest passed\n" );
  return 0;
}
