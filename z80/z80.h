/* z80.h: z80 emulation core
   Copyright (c) 1999-2015 Philip Kendall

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

#ifndef FUSE_Z80_H
#define FUSE_Z80_H

/* Union allowing a register pair to be accessed as bytes or as a word */
typedef union {
#ifdef WORDS_BIGENDIAN
  struct { libspectrum_byte h,l; } b;
#else
  struct { libspectrum_byte l,h; } b;
#endif
  libspectrum_word w;
} regpair;

/* What's stored in the main processor */
typedef struct {
  regpair af,bc,de,hl;
  regpair af_,bc_,de_,hl_;
  regpair ix,iy;
  libspectrum_byte i;
  libspectrum_word r;	/* The low seven bits of the R register. 16 bits long
			   so it can also act as an RZX instruction counter */
  libspectrum_byte r7;	/* The high bit of the R register */
  regpair sp,pc;
  regpair memptr;	/* The hidden register */
  int iff2_read;
  libspectrum_byte iff1, iff2, im;
  int halted;
  
  libspectrum_word clockl;
  libspectrum_word clockh;

  /* Presumably, internal register where Z80 assembles the new content of the
     F register, before moving it back to F. The behaviour is deterministic in
     Zilog Z80 and nondeterministic in NEC Z80.
     https://www.worldofspectrum.org/forums/discussion/41704/ */
  libspectrum_byte q;

  /* Interrupts were enabled at this time; do not accept any interrupts
     until tstates > this value */
  libspectrum_signed_dword interrupts_enabled_at;

} processor;

void z80_register_startup( void );
int z80_init( void *context );
void z80_reset( int hard_reset );

int z80_interrupt( void );
void z80_retn( void );

void z80_do_opcodes(void);
/* Internal absolute instruction-boundary limit; NULL retains legacy execution.
   The borrowed limit may be lowered by owner-thread callbacks while running. */
struct z80_host_debug;
void z80_do_opcodes_until( const libspectrum_dword *stop_tstates,
                           struct z80_host_debug *host_debug );

void z80_enable_interrupts( void );

enum z80_register {
  Z80_REGISTER_AF,
  Z80_REGISTER_BC,
  Z80_REGISTER_DE,
  Z80_REGISTER_HL,
  Z80_REGISTER_AF_,
  Z80_REGISTER_BC_,
  Z80_REGISTER_DE_,
  Z80_REGISTER_HL_,
  Z80_REGISTER_IX,
  Z80_REGISTER_IY,
  Z80_REGISTER_SP,
  Z80_REGISTER_PC,
  Z80_REGISTER_I,
  Z80_REGISTER_R,
  Z80_REGISTER_IFF1,
  Z80_REGISTER_IFF2,
  Z80_REGISTER_IM,
};

/* Return 0 on success, or 1 if reg is not a z80_register */
int z80_register_get( enum z80_register reg, libspectrum_word *value );
int z80_register_set( enum z80_register reg, libspectrum_word value );

extern processor z80;
extern const libspectrum_byte halfcarry_add_table[];
extern const libspectrum_byte halfcarry_sub_table[];
extern const libspectrum_byte overflow_add_table[];
extern const libspectrum_byte overflow_sub_table[];
extern libspectrum_byte sz53_table[];
extern libspectrum_byte sz53p_table[];
extern libspectrum_byte parity_table[];

extern int z80_interrupt_event;
extern int z80_nmi_event;
extern int z80_nmos_iff2_event;

#endif			/* #ifndef FUSE_Z80_H */
