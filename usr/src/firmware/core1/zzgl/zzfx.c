/*
 * zzfx.c -- ZZ_EFFECT and ZZ_EFFECT_IMAGE on core 1: the effect a frame or
 * a picture is for (zzfx.h).
 */
#include <string.h>
#include "zzfx.h"

int
zzfx_frame(int id, uint32_t *fb, int w, int h, float time, float param)
{
   switch (id) {
   case ZFX_SPOOK:
      spook_frame(fb, w, h, time, param);
      return 0;
   case ZFX_XMAS:
      xmasfx_frame(fb, w, h, time, param);
      return 0;
   }
   memset(fb, 0, (size_t)w * h * 4);
   return -1;
}

void
zzfx_image(int id, int slot, int w, int h, const uint8_t *rgba)
{
   if (id == ZFX_XMAS)
      xmasfx_image(slot, w, h, rgba);
}
