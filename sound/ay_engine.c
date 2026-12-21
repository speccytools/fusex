/* ay_engine.c: AY-3-8912 sound generation
   Copyright (c) 2000-2026 Russell Marks, Matan Ziv-Av, Philip Kendall,
                           Fredrick Meunier, Patrik Rak

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.
*/

#include "config.h"

#include <string.h>

#include "machine.h"
#include "periph.h"
#include "peripherals/sound/ay.h"
#include "sound.h"
#include "sound/audio_timeline.h"
#include "sound/ay_engine.h"

/* A frame cannot normally contain this many AY writes, but retaining a large
 * fixed queue avoids dropping deliberately dense sample playback. */
#define AY_CHANGE_MAX 8000
#define AY_CHANNELS 3
/* The chip has 16 distinct volume levels and 16 envelope steps. */
#define AY_ENV_STEPS 16
#define AY_ENV_CONT 8
#define AY_ENV_ATTACK 4
#define AY_ENV_ALT 2
#define AY_ENV_HOLD 1
/* Tone and noise divide the AY clock by 16. Spectrum machines and clones
 * normally derive that clock by dividing the processor clock by two. */
#define AY_CLOCK_DIVISOR 16
#define AY_CLOCK_RATIO 2
/* All three channels together approximately match the ULA beeper. The total
 * must fit the historical 7-bit mix: 50 + 2 + 3 * 24 = 124. */
#define AMPL_AY_TONE ( 24 * 256 )

struct ay_change {
  libspectrum_dword tstates;
  unsigned char reg, val;
};

struct ay_chip {
  struct ay_change changes[AY_CHANGE_MAX];
  int change_count, change_position;
  /* Next tick in the current frame; carry its phase across video
     boundaries. */
  libspectrum_dword next_tick;
  int previous[AY_CHANNELS];
  libspectrum_byte registers[AY_REGISTERS];
  unsigned int tone_tick[AY_CHANNELS], tone_high[AY_CHANNELS];
  unsigned int tone_period[AY_CHANNELS], noise_period, env_period;
  unsigned int noise_tick, tone_cycles, env_cycles;
  unsigned int env_internal_tick, env_tick;
  /* Set once by AY_CHIP_INIT; ay_state_reset() leaves them as they are. */
  int rng, noise_toggle, env_first, env_reverse, env_counter;
  Blip_Synth *synths[AY_CHANNELS];
  Blip_Synth *right_synths[AY_CHANNELS];
};

#define AY_CHIP_INIT { .rng = 1, .env_first = 1, \
                       .env_counter = AY_ENV_STEPS - 1 }

static struct ay_chip chips[AY_CHIPS] = { AY_CHIP_INIT, AY_CHIP_INIT };
static unsigned int levels[AY_ENV_STEPS];

static void
ay_state_reset( struct ay_chip *ay )
{
  int i;

  ay->noise_tick = ay->noise_period = 0;
  ay->env_internal_tick = ay->env_tick = ay->env_period = 0;
  ay->tone_cycles = ay->env_cycles = 0;
  for( i = 0; i < AY_CHANNELS; i++ ) {
    ay->tone_tick[i] = ay->tone_high[i] = 0;
    ay->tone_period[i] = 1;
  }
  ay->change_count = ay->change_position = 0;
  ay->next_tick = 0;
  memset( ay->previous, 0, sizeof( ay->previous ) );
}

static void
ay_levels_init( void )
{
  /* Based on Matthew Westcott's December 2001 comp.sys.sinclair
   * measurements, with Russell Marks's follow-up adjustment intended
   * to model the AY as used in a Spectrum, then scaled to the internal
   * amplitude range. */
  static const int measured_levels[AY_ENV_STEPS] = {
    0x0000, 0x0385, 0x053D, 0x0770, 0x0AD7, 0x0FD5, 0x15B0, 0x230C,
    0x2B4C, 0x43C1, 0x5A4B, 0x732F, 0x9204, 0xAFF1, 0xD921, 0xFFFF
  };
  int i;

  for( i = 0; i < AY_ENV_STEPS; i++ )
    levels[i] = ( measured_levels[i] * AMPL_AY_TONE + 0x8000 ) / 0xffff;
}

static Blip_Synth *
ay_new_synth( double gain )
{
  Blip_Synth *synth = new_Blip_Synth();
  blip_synth_set_volume( synth, gain );
  blip_synth_set_treble_eq( synth, 0.0 );
  return synth;
}

static void
ay_chip_init( struct ay_chip *ay, double gain, int stereo, int output_stereo )
{
  int i;

  ay->change_position = 0;
  ay->next_tick = 0;
  memset( ay->previous, 0, sizeof( ay->previous ) );
  for( i = 0; i < AY_CHANNELS; i++ ) {
    ay->synths[i] = ay_new_synth( gain );
    ay->right_synths[i] = NULL;
  }

  if( stereo == SOUND_STEREO_AY_NONE ) {
    /* No separation: the AY sits in the middle, which needs a second set
       of synths on the right when there is a right channel. */
    if( !output_stereo ) return;
    for( i = 0; i < AY_CHANNELS; i++ )
      ay->right_synths[i] = ay_new_synth( gain );
    return;
  }

  i = stereo == SOUND_STEREO_AY_ACB ? 2 : 1;
  ay->right_synths[i] = ay_new_synth( gain );
}

int
ay_engine_init( int volume, int stereo, int output_stereo )
{
  double gain = volume < 0 ? 0.0 : volume > 100 ? 1.0 : volume / 100.0;
  int chip;

  ay_levels_init();
  for( chip = 0; chip < AY_CHIPS; chip++ )
    ay_chip_init( &chips[chip], gain, stereo, output_stereo );
  return 0;
}

void
ay_engine_end( void )
{
  int chip, i;
  for( chip = 0; chip < AY_CHIPS; chip++ ) {
    for( i = 0; i < AY_CHANNELS; i++ ) {
      delete_Blip_Synth( &chips[chip].synths[i] );
      delete_Blip_Synth( &chips[chip].right_synths[i] );
    }
  }
}

static void
ay_chip_set_outputs( struct ay_chip *ay, Blip_Buffer *left,
                     Blip_Buffer *right, int stereo )
{
  int middle = stereo == SOUND_STEREO_AY_ACB ? 2 : 1;
  int right_channel = stereo == SOUND_STEREO_AY_ACB ? 1 : 2;
  int i;

  if( stereo == SOUND_STEREO_AY_NONE ) {
    for( i = 0; i < AY_CHANNELS; i++ ) {
      blip_synth_set_output( ay->synths[i], left );
      if( ay->right_synths[i] )
        blip_synth_set_output( ay->right_synths[i], right );
    }
    return;
  }

  blip_synth_set_output( ay->synths[0], left );
  blip_synth_set_output( ay->synths[middle], left );
  blip_synth_set_output( ay->synths[right_channel], right );
  blip_synth_set_output( ay->right_synths[middle], right );
}

void
ay_engine_set_outputs( Blip_Buffer *left, Blip_Buffer *right, int stereo )
{
  int chip;
  for( chip = 0; chip < AY_CHIPS; chip++ )
    ay_chip_set_outputs( &chips[chip], left, right, stereo );
}

static void
ay_apply_change( struct ay_chip *ay, const struct ay_change *change )
{
  int reg = change->reg;
  int channel;

  ay->registers[reg] = change->val;
  if( reg <= 5 ) {
    channel = reg >> 1;
    ay->tone_period[channel] = ay->registers[reg & ~1] |
                               ( ay->registers[reg | 1] & 15 ) << 8;
    if( !ay->tone_period[channel] ) ay->tone_period[channel] = 1;
    /* Keep phase bounded when a period changes. Getting this wrong makes the
     * vibrato in games such as Ghouls 'n' Ghosts sound scratchy. */
    if( ay->tone_tick[channel] >= ay->tone_period[channel] * 2 )
      ay->tone_tick[channel] %= ay->tone_period[channel] * 2;
  } else if( reg == 6 ) {
    ay->noise_tick = 0;
    ay->noise_period = ay->registers[6] & 31;
  } else if( reg == 11 || reg == 12 ) {
    ay->env_period = ay->registers[11] | ( ay->registers[12] << 8 );
  } else if( reg == 13 ) {
    ay->env_internal_tick = ay->env_tick = ay->env_cycles = 0;
    ay->env_first = 1;
    ay->env_reverse = 0;
    ay->env_counter = ( ay->registers[13] & AY_ENV_ATTACK ) ?
                      0 : AY_ENV_STEPS - 1;
  }
}

static void
ay_finish_envelope_cycle( struct ay_chip *ay, int shape )
{
  if( !( shape & AY_ENV_CONT ) ) {
    ay->env_counter = 0;
  } else if( shape & AY_ENV_HOLD ) {
    if( ay->env_first && ( shape & AY_ENV_ALT ) )
      ay->env_counter = ay->env_counter ? 0 : AY_ENV_STEPS - 1;
  } else if( shape & AY_ENV_ALT ) {
    ay->env_reverse = !ay->env_reverse;
  } else {
    ay->env_counter = ( shape & AY_ENV_ATTACK ) ? 0 : AY_ENV_STEPS - 1;
  }
  ay->env_first = 0;
}

static void
ay_advance_envelope( struct ay_chip *ay, int shape )
{
  if( ay->env_first || ( ( shape & AY_ENV_CONT ) &&
                         !( shape & AY_ENV_HOLD ) ) ) {
    ay->env_counter += ay->env_reverse ?
                       ( ( shape & AY_ENV_ATTACK ) ? -1 : 1 ) :
                       ( ( shape & AY_ENV_ATTACK ) ? 1 : -1 );
    if( ay->env_counter < 0 ) ay->env_counter = 0;
    if( ay->env_counter >= AY_ENV_STEPS ) ay->env_counter = AY_ENV_STEPS - 1;
  }

  ay->env_internal_tick++;
  while( ay->env_internal_tick >= AY_ENV_STEPS ) {
    ay->env_internal_tick -= AY_ENV_STEPS;
    ay_finish_envelope_cycle( ay, shape );
  }
}

static int
ay_clock_envelope( struct ay_chip *ay, int shape )
{
  int noise_count = 0;

  ay->env_cycles += AY_CLOCK_DIVISOR;
  while( ay->env_cycles >= AY_CLOCK_DIVISOR ) {
    ay->env_cycles -= AY_CLOCK_DIVISOR;
    noise_count++;
    ay->env_tick++;
    while( ay->env_tick >= ay->env_period ) {
      ay->env_tick -= ay->env_period;
      ay_advance_envelope( ay, shape );
      if( !ay->env_period ) break;
    }
  }
  return noise_count;
}

static int
ay_channel_output( struct ay_chip *ay, int channel, int envelope_level,
                   unsigned int tone_count )
{
  /* Volume bit 4 selects the envelope; otherwise the low nibble selects a
   * fixed level. With both tone and noise disabled, the selected level passes
   * through unchanged, which software uses for sample playback. */
  int volume = ay->registers[8 + channel];
  int output = volume & 16 ? envelope_level : levels[volume & 15];
  int mixer = ay->registers[7];

  if( !( mixer & ( 1 << channel ) ) ) {
    ay->tone_tick[channel] += tone_count;
    if( ay->tone_tick[channel] >= ay->tone_period[channel] ) {
      ay->tone_tick[channel] -= ay->tone_period[channel];
      ay->tone_high[channel] = !ay->tone_high[channel];
    }
    if( !ay->tone_high[channel] ) output = 0;
  }
  if( !( mixer & ( 0x08 << channel ) ) && ay->noise_toggle ) output = 0;
  return output;
}

static void
ay_emit_channel( struct ay_chip *ay, int channel, libspectrum_dword at_tstates,
                 int output )
{
  if( ay->previous[channel] == output ) return;
  blip_synth_update( ay->synths[channel], at_tstates, output );
  if( ay->right_synths[channel] )
    blip_synth_update( ay->right_synths[channel], at_tstates, output );
  ay->previous[channel] = output;
}

static void
ay_clock_noise( struct ay_chip *ay, int count )
{
  ay->noise_tick += count;
  while( ay->noise_tick >= ay->noise_period ) {
    ay->noise_tick -= ay->noise_period;
    /* The 17-bit LFSR exposes bit 0 and feeds back bit 0 XOR bit 1. The mask
     * applies the taps at bits 14 and 17 without unpredictable branches. */
    ay->noise_toggle ^= ( ay->rng ^ ( ay->rng >> 1 ) ) & 1;
    ay->rng = ( ay->rng >> 1 ) ^ ( 0x12000 & -( ay->rng & 1 ) );
    if( !ay->noise_period ) break;
  }
}

static void
ay_chip_render( struct ay_chip *ay, libspectrum_dword endpoint )
{
  libspectrum_dword f;

  for( f = ay->next_tick; f < endpoint;
       f += AY_CLOCK_DIVISOR * AY_CLOCK_RATIO ) {
    unsigned int tone_count;
    int noise_count, channel;
    int envelope_level;

    while( ay->change_position < ay->change_count &&
           f >= ay->changes[ay->change_position].tstates )
      ay_apply_change( ay, &ay->changes[ay->change_position++] );

    envelope_level = levels[ay->env_counter];
    noise_count = ay_clock_envelope( ay, ay->registers[13] );
    ay->tone_cycles += AY_CLOCK_DIVISOR;
    tone_count = ay->tone_cycles >> 3;
    ay->tone_cycles &= 7;

    for( channel = 0; channel < AY_CHANNELS; channel++ )
      ay_emit_channel(
        ay, channel, sound_interval_time( f ),
        ay_channel_output( ay, channel, envelope_level, tone_count ) );
    ay_clock_noise( ay, noise_count );
  }
  ay->next_tick = f;
}

void
ay_engine_render( libspectrum_dword endpoint )
{
  if( !( periph_is_active( PERIPH_TYPE_FULLER ) ||
         periph_is_active( PERIPH_TYPE_MELODIK ) ||
         machine_current->capabilities & LIBSPECTRUM_MACHINE_CAPABILITY_AY ) )
    return;

  ay_chip_render( &chips[0], endpoint );
  if( periph_is_active( PERIPH_TYPE_TURBO_SOUND ) )
    ay_chip_render( &chips[1], endpoint );
}

void
ay_engine_write( int chip, int reg, int val, libspectrum_dword now )
{
  struct ay_chip *ay = &chips[chip];

  /* Writes are queued with their tstate and applied by ay_engine_render(), so
   * sub-frame register changes retain their original timing. */
  if( ay->change_count >= AY_CHANGE_MAX ) return;
  ay->changes[ay->change_count].tstates = now;
  ay->changes[ay->change_count].reg = reg & 15;
  ay->changes[ay->change_count].val = val;
  ay->change_count++;
}

void
ay_engine_reset( void )
{
  int chip, i;

  for( chip = 0; chip < AY_CHIPS; chip++ ) {
    struct ay_chip *ay = &chips[chip];

    ay_state_reset( ay );
    /* A reset must not replay time whose PCM has already been extracted.
       Retain the legacy frame-local tick lattice, not a lattice at the
       cut. */
    ay->next_tick = ( ( sound_audio_position() +
                        AY_CLOCK_DIVISOR * AY_CLOCK_RATIO - 1 ) /
                      ( AY_CLOCK_DIVISOR * AY_CLOCK_RATIO ) ) *
                    ( AY_CLOCK_DIVISOR * AY_CLOCK_RATIO );
    memset( ay->registers, 0, sizeof( ay->registers ) );
    for( i = 0; i < AY_REGISTERS; i++ ) ay_engine_write( chip, i, 0, 0 );
  }
}

/* Test-support accessors used by the regression tests in
 * unittests/unittests.c: the frame-relative offset of a chip's next
 * rendering tick, its register copy and its noise LFSR. */
libspectrum_dword
ay_engine_next_tick_offset( int chip )
{
  return chips[chip].next_tick;
}

libspectrum_byte
ay_engine_register_value( int chip, int reg )
{
  return chips[chip].registers[ reg & 15 ];
}

int
ay_engine_noise_lfsr( int chip )
{
  return chips[chip].rng;
}

void
ay_engine_end_frame( void )
{
  libspectrum_dword frame = machine_current->timings.tstates_per_frame;
  int chip, i;

  for( chip = 0; chip < AY_CHIPS; chip++ ) {
    struct ay_chip *ay = &chips[chip];

    /* Preserve each chip's continuous AY grid and unconsumed tail writes
       while rebasing the resumable renderer to the following video frame. */
    ay->next_tick = ay->next_tick >= frame ? ay->next_tick - frame : 0;
    ay->change_count -= ay->change_position;
    if( ay->change_count ) {
      memmove( ay->changes, ay->changes + ay->change_position,
               ay->change_count * sizeof( ay->changes[0] ) );
      for( i = 0; i < ay->change_count; i++ )
        ay->changes[i].tstates = ay->changes[i].tstates > frame ?
                                 ay->changes[i].tstates - frame : 0;
    }
    ay->change_position = 0;
    memset( ay->previous, 0, sizeof( ay->previous ) );
  }
}
