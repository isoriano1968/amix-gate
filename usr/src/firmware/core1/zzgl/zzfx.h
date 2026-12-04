/*
 * zzfx.h -- the effects core 1 computes by itself (ZZ_EFFECT): which one a
 * frame is for, the pictures a program hands one at its start
 * (ZZ_EFFECT_IMAGE), and core 1's entry points.  A program on AMIX sends
 * them with zzgl_effect_run() and zzgl_effect_image() (zzgl_enc.h); the PC
 * builds call the effect itself.
 */
#ifndef ZZFX_H
#define ZZFX_H

#include <stdint.h>

/* the effects */
enum {
   ZFX_SPOOK,           /* the Halloween intro (spook.c): time, the music's beat 0..1 */
   ZFX_XMAS,            /* the Christmas demo (xmasfx.c): time, the music's level 0..1 */
   ZFX_N
};

/* ZFX_XMAS's pictures: RGBA, at most 1024 x 1024; 0 x 0 takes one away */
enum {
   XMASFX_AMIX,         /* the AMIX logo of the banner (else the word in letters) */
   XMASFX_SUN,          /* the tribute's logo (else only the letters) */
   XMASFX_SLOTS
};

/* core 1: one frame of effect id into fb, w x h RGBA (bytes r, g, b, a),
   bottom row first; 0, or -1 for an effect it does not have (fb black) */
int zzfx_frame(int id, uint32_t *fb, int w, int h, float time, float param);
/* core 1: a picture for effect id, w x h RGBA bytes, top row first */
void zzfx_image(int id, int slot, int w, int h, const uint8_t *rgba);

void spook_frame(uint32_t *fb, int w, int h, float time, float beat);
void xmasfx_frame(uint32_t *fb, int w, int h, float time, float level);
void xmasfx_image(int slot, int w, int h, const uint8_t *rgba);

#endif
