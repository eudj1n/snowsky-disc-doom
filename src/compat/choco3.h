/* SPDX-License-Identifier: GPL-2.0-or-later
 * Force-included (Makefile) into Chocolate Doom 3.1.1's src/ files, i_oplmusic.c and midifile.c:
 * what they take from Chocolate Doom 3's own doomtype.h and i_sound.h, which doomgeneric's
 * older headers lack. Upstream's files stay as they are. */
#ifndef DISC_COMPAT_CHOCO3_H
#define DISC_COMPAT_CHOCO3_H

#include "doomtype.h"
#include "i_sound.h" /* doomgeneric's, first: its declarations come before the rename below */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "i_system.h"

#ifndef PACKED_STRUCT
#define PACKED_STRUCT(...) struct __VA_ARGS__ PACKEDATTR
#endif

/* The DMX version whose OPL quirks i_oplmusic.c copies (its default: Doom 1.9). */
typedef enum {
    opl_doom1_1_666,
    opl_doom2_1_666,
    opl_doom_1_9,
} opl_driver_ver_t;

void I_SetOPLDriverVer(opl_driver_ver_t ver);

/* Chocolate Doom 3's m_misc.c and i_system.c have these; doomgeneric's do not. */
#define M_fopen fopen
#define M_remove remove

static inline void *I_Realloc(void *ptr, size_t size)
{
    void *p = realloc(ptr, size);
    if (size != 0 && p == NULL)
        I_Error("I_Realloc: failed on reallocation of %zu bytes", size);
    return p;
}

/* Chocolate Doom 3's i_swap.h takes these from SDL_endian.h. The player is little-endian. */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "SDL_SwapBE16/32 below assume a little-endian target"
#endif
#define SDL_SwapBE16(x) ((uint16_t)__builtin_bswap16(x))
#define SDL_SwapBE32(x) ((uint32_t)__builtin_bswap32(x))

/* i_oplmusic.c defines `const music_module_t music_opl_module`, which doomgeneric's i_sound.h
   declares without const. Under another name the two do not meet; src/i_sound_disc.c uses
   this one. */
#define music_opl_module disc_music_opl_module

#endif
