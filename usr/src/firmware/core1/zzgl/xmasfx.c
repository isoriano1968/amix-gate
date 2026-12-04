/*
 * xmasfx.c -- the AMIX Christmas demo's picture, computed on core 1
 * (ZZ_EFFECT ZFX_XMAS): night sky with twinkling stars and a moon, three
 * layers of snow, snowy hills with pines and houses scrolling by, copper
 * bars behind the AMIX logo waving as a banner with "MERRY CHRISTMAS"
 * bouncing above it, a turning 3D Christmas tree with baubles, a chain of
 * lights, a star and presents, a plasma tribute to Sun Microsystems and
 * Commodore-Amiga, and a sine scroller.  The 060 only sends the time and
 * the music's level each frame (amix-userland demos/xmas); the logos come
 * once at the start (ZZ_EFFECT_IMAGE).
 *
 * The scene is the demo's GL drawing code of version 1 (triangles in a
 * 480-unit-high layout, textures, alpha and additive blending), with the few
 * GL features it used done here the way GL does them: one triangle at a
 * time, pixel centres, colours interpolated, bilinear texels (GL_CLAMP: a
 * transparent border), GL_MODULATE, 8-bit blending.  No Mesa and no GL
 * stream: setup in floating point once a triangle, rows walked in 16.16
 * integers, upright quadrangles as one box, texel rows mixed across once and
 * kept for the rows below, modulate and blend 8 pixels at a time with NEON.
 * The PC build (demos/xmas make host-shots) compiles this same file without
 * NEON, with the same arithmetic: its pictures are core 1's to the bit.
 *
 * Every shape and the font are made here; the pictures from the 060.
 * Frames are RGBA (bytes r, g, b, a), bottom row first, as OSMesa's.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "zzfx.h"

#define PI 3.14159265f
#define VH 480.0f                       /* the picture is laid out 480 units high */

static int W = 640, H = 480;
static float VW;                        /* the width in layout units: 480 * W / H */
static float SC;                        /* pixels a layout unit */
static float T;                         /* the demo's time, seconds */
static float LV;                        /* the music's level, 0..1 */
static uint32_t *FB;                    /* the frame, bottom row first */

/* ------------------------------------------------------------------ maths */

#define SINES 1024
static float sine[SINES + 1];

static void
init_sine(void)
{
   int i;

   /* by the recurrence: the same table on core 1 and on the PC */
   double c = cos(2 * 3.14159265358979 / SINES), s = sin(2 * 3.14159265358979 / SINES), x = 1, y = 0, t;

   for (i = 0; i <= SINES; i++) {
      sine[i] = (float)y;
      t = x * c - y * s;
      y = x * s + y * c;
      x = t;
   }
}

static float
ssin(float a)
{
   float f = a * (SINES / (2 * PI));
   int i;

   f -= (float)SINES * (float)(int)(f / SINES);
   if (f < 0)
      f += SINES;
   i = (int)f;
   f -= (float)i;
   i &= SINES - 1;
   return sine[i] + (sine[i + 1] - sine[i]) * f;
}

static float scos(float a) { return ssin(a + PI / 2); }

static float
fract(float v)
{
   return v - (float)(int)v + (v < 0 && v != (float)(int)v ? 1.0f : 0.0f);
}

static float
clampf(float v, float a, float b)
{
   return v < a ? a : v > b ? b : v;
}

static float
smooth(float a, float b, float v)
{
   v = clampf((v - a) / (b - a), 0, 1);
   return v * v * (3 - 2 * v);
}

/* a fixed pseudo-random number for i, 0..1 */
static float
rnd(unsigned i)
{
   i = (i ^ 61) ^ (i >> 16);
   i *= 9;
   i ^= i >> 4;
   i *= 0x27d4eb2d;
   i ^= i >> 15;
   return (float)(i & 0xFFFFFF) / (float)0x1000000;
}

/* ------------------------------------------------------------------ triangles */

enum { TX_NONE, TX_SPRITES, TX_FONT, TX_AMIX, TX_SUN, TX_PLASMA, NB_TEX };
enum { BL_OFF, BL_ALPHA, BL_ADD };

#define MAXW 2048                       /* the widest frame */

/* a texture: w x h texels (r | g << 8 | b << 16 | a << 24) in px with a
   border of one transparent texel all round (GL_CLAMP's border colour), so
   a bilinear sample never needs a test: texel x, y is px[(y + 1) * pw + x + 1] */
struct tex {
   int w, h, pw;
   unsigned ver;                        /* counts the uploads (the plasma's every frame) */
   uint32_t *px;
};

static struct tex tx[NB_TEX];
static int have_tex[NB_TEX];
static int cur_tex, cur_blend;

static void
use(int t, int blend)
{
   cur_tex = t;
   cur_blend = blend;
}

typedef struct { float x, y, u, v; uint8_t c[4]; } VTX;

/* x / 255, rounded, for x up to 255 * 255 + 255 */
static inline uint32_t
div255(uint32_t x)
{
   x += 128;
   return (x + (x >> 8)) >> 8;
}

/* two 8-bit lanes (0x00ff00ff) of a and b mixed by f (0..255) */
static inline uint32_t
mix2(uint32_t a, uint32_t b, uint32_t f)
{
   return ((a * (256 - f) + b * f) >> 8) & 0x00ff00ffu;
}

/*
 * The blends, on 8 pixels at a time with NEON on core 1 and one at a time
 * elsewhere, with the same arithmetic (x / 255 rounded exactly), so the PC's
 * pictures are core 1's to the bit.
 */
#if defined(__ARM_NEON)
#include <arm_neon.h>

/* x / 255 rounded, as div255: (x + 128 + ((x + 128) >> 8)) >> 8 */
static inline uint8x8_t
d255(uint16x8_t x)
{
   return vraddhn_u16(x, vrshrq_n_u16(x, 8));
}
#endif

/* the texel at U, V (16.16, in the bordered texture, centres at .5):
   across first, then down */
static inline uint32_t
texel(const struct tex *t, int32_t u, int32_t v)
{
   const uint32_t *p = t->px + (v >> 16) * t->pw + (u >> 16);
   const uint32_t p00 = p[0], p10 = p[1], p01 = p[t->pw], p11 = p[t->pw + 1];
   const uint32_t fu = (uint32_t)(u >> 8) & 255, fv = (uint32_t)(v >> 8) & 255;
   uint32_t rb, ga;

   rb = mix2(mix2(p00 & 0x00ff00ffu, p10 & 0x00ff00ffu, fu), mix2(p01 & 0x00ff00ffu, p11 & 0x00ff00ffu, fu), fv);
   ga = mix2(mix2(p00 >> 8 & 0x00ff00ffu, p10 >> 8 & 0x00ff00ffu, fu),
             mix2(p01 >> 8 & 0x00ff00ffu, p11 >> 8 & 0x00ff00ffu, fu), fv);
   return rb | ga << 8;
}

/*
 * Spans along a texel row (v the same all along: rectangles, letters,
 * sprites not turned, the plasma) mix two texture rows, each first mixed
 * across at the span's u: those two rows are kept, so the rows below that
 * fall between the same texel rows (a magnified texture) only mix down.
 */
static struct {
   const struct tex *t;
   unsigned ver;
   int32_t u, du;
   int n, row;
} hkey[2];
static uint32_t *hrow[2];               /* MAXW + 8 each, from init() */

/* texel row `row' of t mixed across at u, u + du, ... into slot k */
static void
hrow_make(int k, const struct tex *t, int row, int32_t u, int32_t du, int n)
{
   const uint32_t *r = t->px + row * t->pw;
   uint32_t *o = hrow[k];
   int j;

   for (j = 0; j < n; j++, u += du) {
      const uint32_t *p = r + (u >> 16);
      const uint32_t a = p[0], b = p[1], fu = (uint32_t)(u >> 8) & 255;

      o[j] = mix2(a & 0x00ff00ffu, b & 0x00ff00ffu, fu) | mix2(a >> 8 & 0x00ff00ffu, b >> 8 & 0x00ff00ffu, fu) << 8;
   }
   hkey[k].t = t;
   hkey[k].ver = t->ver;
   hkey[k].u = u - du * n;
   hkey[k].du = du;
   hkey[k].n = n;
   hkey[k].row = row;
}

static inline int
hrow_is(int k, const struct tex *t, int row, int32_t u, int32_t du, int n)
{
   return hkey[k].t == t && hkey[k].ver == t->ver && hkey[k].row == row && hkey[k].u == u && hkey[k].du == du &&
          hkey[k].n == n;
}

/* rows a and b mixed down by fv into s */
static void
vmix(uint32_t *s, const uint32_t *a, const uint32_t *b, int n, uint32_t fv)
{
   int k = 0;

#if defined(__ARM_NEON)
   {
      const uint8x8_t f = vdup_n_u8((uint8_t)fv), nf = vdup_n_u8((uint8_t)(255 - fv));

      /* (a * (256 - f) + b * f) >> 8, as mix2: a * (255 - f) + a + b * f */
      for (; k < n; k += 8) {
         const uint8x8x4_t A = vld4_u8((const uint8_t *)(a + k)), B = vld4_u8((const uint8_t *)(b + k));
         uint8x8x4_t S;
         int c;

         for (c = 0; c < 4; c++)
            S.val[c] = vshrn_n_u16(vmlal_u8(vmlal_u8(vmovl_u8(A.val[c]), A.val[c], nf), B.val[c], f), 8);
         vst4_u8((uint8_t *)(s + k), S);
      }
      return;
   }
#endif
   for (; k < n; k++)
      s[k] = mix2(a[k] & 0x00ff00ffu, b[k] & 0x00ff00ffu, fv) | mix2(a[k] >> 8 & 0x00ff00ffu, b[k] >> 8 & 0x00ff00ffu, fv) << 8;
}

/* n texels along a span from U, V by DU, DV into s (s has room for 8 more) */
static void
sample(uint32_t *s, int n, const struct tex *t, int32_t u, int32_t v, int32_t du, int32_t dv)
{
   int k;

   if (!dv) {
      const int row = v >> 16;
      int a, b;

      /* the slots holding texel rows row and row + 1, made if need be */
      a = hrow_is(0, t, row, u, du, n) ? 0 : hrow_is(1, t, row, u, du, n) ? 1 : -1;
      b = hrow_is(0, t, row + 1, u, du, n) ? 0 : hrow_is(1, t, row + 1, u, du, n) ? 1 : -1;
      if (a < 0) {
         a = b == 0 ? 1 : 0;
         hrow_make(a, t, row, u, du, n);
      }
      if (b < 0) {
         b = !a;
         hrow_make(b, t, row + 1, u, du, n);
      }
      vmix(s, hrow[a], hrow[b], n, (uint32_t)(v >> 8) & 255);
      return;
   }
   for (k = 0; k < n; k++, u += du, v += dv)
      s[k] = texel(t, u, v);
}

/* n pixels (fewer than 8) from s to d */
static inline void
copy_px(uint32_t *d, const uint32_t *s, int n)
{
   /* by hand: as a loop the compiler calls memcpy for it */
   switch (n) {
   case 7: d[6] = s[6]; /* fall through */
   case 6: d[5] = s[5]; /* fall through */
   case 5: d[4] = s[4]; /* fall through */
   case 4: d[3] = s[3]; /* fall through */
   case 3: d[2] = s[2]; /* fall through */
   case 2: d[1] = s[1]; /* fall through */
   case 1: d[0] = s[0];
   }
}

/* one pixel: d's colour with r, g, b at alpha a as mode says (as blend8) */
static inline uint32_t
blend1(uint32_t d, uint32_t r, uint32_t g, uint32_t b, uint32_t a, int mode)
{
   const uint32_t na = 255 - a;
   uint32_t x, y, z;

   if (mode == BL_ALPHA) {
      x = div255(r * a + (d & 255) * na);
      y = div255(g * a + (d >> 8 & 255) * na);
      z = div255(b * a + (d >> 16 & 255) * na);
   } else if (mode == BL_ADD) {
      x = (d & 255) + div255(r * a);
      y = (d >> 8 & 255) + div255(g * a);
      z = (d >> 16 & 255) + div255(b * a);
      x = x > 255 ? 255 : x;
      y = y > 255 ? 255 : y;
      z = z > 255 ? 255 : z;
   } else {
      x = r;
      y = g;
      z = b;
   }
   return x | y << 8 | z << 16 | 0xff000000u;
}

#if defined(__ARM_NEON)
/* 8 pixels at o: their colours with r, g, b at alpha a as mode says; the
   last block of a span (n left, fewer than 8) goes through a copy */
static inline void
blend8(uint32_t *o, int n, uint8x8_t r, uint8x8_t g, uint8x8_t b, uint8x8_t a, int mode)
{
   uint32_t t[8], *p = n < 8 ? t : o;
   uint8x8x4_t D;

   if (n < 8)
      copy_px(t, o, n);
   if (mode == BL_ALPHA) {
      const uint8x8_t na = vmvn_u8(a);

      D = vld4_u8((const uint8_t *)p);
      D.val[0] = d255(vmlal_u8(vmull_u8(r, a), D.val[0], na));
      D.val[1] = d255(vmlal_u8(vmull_u8(g, a), D.val[1], na));
      D.val[2] = d255(vmlal_u8(vmull_u8(b, a), D.val[2], na));
   } else if (mode == BL_ADD) {
      D = vld4_u8((const uint8_t *)p);
      D.val[0] = vqadd_u8(D.val[0], d255(vmull_u8(r, a)));
      D.val[1] = vqadd_u8(D.val[1], d255(vmull_u8(g, a)));
      D.val[2] = vqadd_u8(D.val[2], d255(vmull_u8(b, a)));
   } else {
      D.val[0] = r;
      D.val[1] = g;
      D.val[2] = b;
   }
   D.val[3] = vdup_n_u8(255);
   vst4_u8((uint8_t *)p, D);
   if (n < 8)
      copy_px(o, t, n);
}
#endif

/* texels s times colour cr, cg, cb, ca (GL_MODULATE) onto o as mode says;
   s is a line buffer (room for 8 more) */
static void
combine(uint32_t *o, const uint32_t *s, int n, uint32_t cr, uint32_t cg, uint32_t cb, uint32_t ca, int mode)
{
   int k;

#if defined(__ARM_NEON)
   const uint8x8_t vr = vdup_n_u8((uint8_t)cr), vg = vdup_n_u8((uint8_t)cg), vb = vdup_n_u8((uint8_t)cb);
   const uint8x8_t va = vdup_n_u8((uint8_t)ca);

   for (k = 0; k < n; k += 8) {
      const uint8x8x4_t S = vld4_u8((const uint8_t *)(s + k));

      blend8(o + k, n - k, d255(vmull_u8(S.val[0], vr)), d255(vmull_u8(S.val[1], vg)),
             d255(vmull_u8(S.val[2], vb)), d255(vmull_u8(S.val[3], va)), mode);
   }
#else
   for (k = 0; k < n; k++) {
      const uint32_t c = s[k];

      o[k] = blend1(o[k], div255((c & 255) * cr), div255((c >> 8 & 255) * cg), div255((c >> 16 & 255) * cb),
                    div255((c >> 24) * ca), mode);
   }
#endif
}

/* texels s times colours cl, pixel by pixel (GL_MODULATE), onto o as mode
   says: the banner, lit across its rows; s and cl are line buffers */
static void
combine_px(uint32_t *o, const uint32_t *s, const uint32_t *cl, int n, int mode)
{
   int k;

#if defined(__ARM_NEON)
   for (k = 0; k < n; k += 8) {
      const uint8x8x4_t S = vld4_u8((const uint8_t *)(s + k)), C = vld4_u8((const uint8_t *)(cl + k));

      blend8(o + k, n - k, d255(vmull_u8(S.val[0], C.val[0])), d255(vmull_u8(S.val[1], C.val[1])),
             d255(vmull_u8(S.val[2], C.val[2])), d255(vmull_u8(S.val[3], C.val[3])), mode);
   }
#else
   for (k = 0; k < n; k++) {
      const uint32_t c = s[k], l = cl[k];

      o[k] = blend1(o[k], div255((c & 255) * (l & 255)), div255((c >> 8 & 255) * (l >> 8 & 255)),
                    div255((c >> 16 & 255) * (l >> 16 & 255)), div255((c >> 24) * (l >> 24)), mode);
   }
#endif
}

/* one colour c (r, g, b bytes), alpha ca, onto n pixels at o */
static void
fill(uint32_t *o, int n, uint32_t c, uint32_t ca, int mode)
{
   const uint32_t cr = c & 255, cg = c >> 8 & 255, cb = c >> 16 & 255;
   int k = 0;

   if (mode == BL_OFF || (mode == BL_ALPHA && ca == 255)) {
#if defined(__ARM_NEON)
      const uint32x4_t v = vdupq_n_u32(c | 0xff000000u);

      for (; k + 4 <= n; k += 4)
         vst1q_u32(o + k, v);
#endif
      for (; k < n; k++)
         o[k] = c | 0xff000000u;
      return;
   }
   if (!ca)
      return;
#if defined(__ARM_NEON)
   {
      const uint8x8_t r = vdup_n_u8((uint8_t)cr), g = vdup_n_u8((uint8_t)cg), b = vdup_n_u8((uint8_t)cb);
      const uint8x8_t a = vdup_n_u8((uint8_t)ca);

      for (; k < n; k += 8)
         blend8(o + k, n - k, r, g, b, a, mode);
   }
#else
   for (; k < n; k++)
      o[k] = blend1(o[k], cr, cg, cb, ca, mode);
#endif
}

/* a value at the span's first pixel (16.16) and its step d along the row,
   kept inside lo..hi at both ends; d is changed only then */
static inline void
span_attr(int32_t *v, int32_t *d, int n, int32_t lo, int32_t hi)
{
   const int64_t e = (int64_t)*v + (int64_t)*d * (n - 1);
   int32_t v0 = *v, v1;

   if (v0 >= lo && v0 <= hi && e >= lo && e <= hi)
      return;
   v0 = v0 < lo ? lo : v0 > hi ? hi : v0;
   v1 = e < lo ? lo : e > hi ? hi : (int32_t)e;
   *v = v0;
   *d = n > 1 ? (v1 - v0) / (n - 1) : 0;
}

static uint32_t *line, *line_c;         /* a span's texels, its colours: MAXW + 8 each (NEON reads on) */
static int32_t step[6];                 /* the triangle's attributes along a row, 16.16 */
static int clamp_c, clamp_t;            /* its colours, its texels may round outside their range */

#define C_HI (255 << 16 | 0xfffe)       /* a colour's 16.16 at most */

/* pixels [x0, x1) of top-down row y; attributes at x0's centre in 16.16:
   r, g, b, a (0..255), u, v (texels of the bordered texture) */
static void
span(int y, int x0, int x1, const int32_t *at)
{
   uint32_t *o = FB + (size_t)(H - 1 - y) * W + x0;
   const int n = x1 - x0, mode = cur_blend;
   int32_t r = at[0], g = at[1], b = at[2], a = at[3], dr = step[0], dg = step[1], db = step[2], da = step[3];
   int k;

   if (clamp_c) {
      span_attr(&r, &dr, n, 0, C_HI);
      span_attr(&g, &dg, n, 0, C_HI);
      span_attr(&b, &db, n, 0, C_HI);
      span_attr(&a, &da, n, 0, C_HI);
   }
   if (cur_tex == TX_NONE) {
      if (!(dr | dg | db | da)) {
         /* one colour along the row: the sky, bars, the fade */
         fill(o, n, (uint32_t)r >> 16 | ((uint32_t)g >> 16) << 8 | ((uint32_t)b >> 16) << 16, (uint32_t)a >> 16, mode);
         return;
      }
      if (mode == BL_OFF) {
         /* the hills */
         for (k = 0; k < n; k++, r += dr, g += dg, b += db)
            o[k] = (uint32_t)r >> 16 | ((uint32_t)g >> 16) << 8 | ((uint32_t)b >> 16) << 16 | 0xff000000u;
         return;
      }
      for (k = 0; k < n; k++, r += dr, g += dg, b += db, a += da)
         line[k] = (uint32_t)r >> 16 | ((uint32_t)g >> 16) << 8 | ((uint32_t)b >> 16) << 16 | ((uint32_t)a >> 16) << 24;
      combine(o, line, n, 255, 255, 255, 255, mode);
      return;
   }
   {
      const struct tex *t = &tx[cur_tex];
      int32_t u = at[4], v = at[5], du = step[4], dv = step[5];

      if (clamp_t) {
         /* GL_CLAMP: within the texture's edge texels and the border */
         span_attr(&u, &du, n, 0x8000, t->w << 16 | 0x7fff);
         span_attr(&v, &dv, n, 0x8000, t->h << 16 | 0x7fff);
      }
      if (!(dr | dg | db | da)) {
         /* one colour along the row: sprites, letters, logos, the plasma */
         if (!(a >> 16) && mode != BL_OFF)
            return;
         sample(line, n, t, u, v, du, dv);
         combine(o, line, n, (uint32_t)r >> 16, (uint32_t)g >> 16, (uint32_t)b >> 16, (uint32_t)a >> 16, mode);
         return;
      }
      /* colours across the row too: the banner's lit logo */
      sample(line, n, t, u, v, du, dv);
      for (k = 0; k < n; k++, r += dr, g += dg, b += db, a += da)
         line_c[k] = (uint32_t)r >> 16 | ((uint32_t)g >> 16) << 8 | ((uint32_t)b >> 16) << 16 | ((uint32_t)a >> 16) << 24;
      combine_px(o, line, line_c, n, mode);
   }
}

/* x * 65536 as an integer: tri() and box() keep x inside +-32768 */
static inline int32_t
fix(float x)
{
   return (int32_t)(x * 65536.0f);
}

#define FAR 16000.0f                    /* pixels: no frame is near, 16.16 holds twice it */

/* the first pixel whose centre is at or right of x (16.16): ceil(x - 0.5) */
static inline int
first_px(int32_t x)
{
   return (x - 0x8000 + 0xffff) >> 16;
}

/*
 * A triangle in layout units with the current texture and blend: pixels
 * whose centres are inside, left and top edges in, right and bottom out, so
 * the two halves of a quad never draw their diagonal twice.  Set up in
 * floating point once, walked in 16.16 integers: the edges row by row, the
 * attributes' planes from a column near the top corner (so they stay small).
 */
static void
tri(const VTX *a, const VTX *b, const VTX *c)
{
   const VTX *p[3] = { a, b, c };
   const int na = cur_tex == TX_NONE ? 4 : 6;
   float X[3], Y[3], A[6][3], gx, gy, area, ia, s_tb, s_tm, s_mb, yc0;
   int32_t at[6], rowv[6], down[6], el, dl, es, ds;
   int k, j, t, m, bo, y0, y1, y, ym, xr, mid_left;

   clamp_c = clamp_t = 0;
   for (k = 0; k < 3; k++) {
      X[k] = p[k]->x * SC;
      Y[k] = p[k]->y * SC;
      for (j = 0; j < 4; j++)
         A[j][k] = p[k]->c[j];
      if (na == 6) {
         if (p[k]->u < 0 || p[k]->u > 1 || p[k]->v < 0 || p[k]->v > 1)
            clamp_t = 1;
         A[4][k] = p[k]->u * (float)tx[cur_tex].w + 0.5f;
         A[5][k] = p[k]->v * (float)tx[cur_tex].h + 0.5f;
      }
   }
   area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
   if (!(fabsf(area) > 1e-6f) ||
       !(fabsf(X[0]) + fabsf(X[1]) + fabsf(X[2]) + fabsf(Y[0]) + fabsf(Y[1]) + fabsf(Y[2]) < FAR))
      return;
   /* top, middle, bottom */
   t = 0;
   m = 1;
   bo = 2;
   if (Y[m] < Y[t]) { k = t; t = m; m = k; }
   if (Y[bo] < Y[m]) { k = m; m = bo; bo = k; }
   if (Y[m] < Y[t]) { k = t; t = m; m = k; }
   y0 = first_px(fix(Y[t]));
   y1 = first_px(fix(Y[bo]));
   if (y0 < 0)
      y0 = 0;
   if (y1 > H)
      y1 = H;
   if (y0 >= y1 || (X[0] < 0 && X[1] < 0 && X[2] < 0) || (X[0] >= W && X[1] >= W && X[2] >= W))
      return;
   /* a sliver: its planes are steep, keep every value in its range */
   if (fabsf(area) < 8) {
      clamp_c = 1;
      clamp_t |= na == 6;
   }
   ia = 1.0f / area;
   yc0 = (float)y0 + 0.5f;
   xr = (int)X[t];
   for (j = 0; j < na; j++) {
      const float d1 = A[j][1] - A[j][0], d2 = A[j][2] - A[j][0];

      gx = (d1 * (Y[2] - Y[0]) - d2 * (Y[1] - Y[0])) * ia;
      gy = (d2 * (X[1] - X[0]) - d1 * (X[2] - X[0])) * ia;
      /* a needle: under a 500th of a pixel across, it holds no centre */
      if (!(fabsf(gx) + fabsf(gy) < 16000))
         return;
      step[j] = fix(gx);
      down[j] = fix(gy);
      rowv[j] = fix(A[j][0] + gx * ((float)xr + 0.5f - X[0]) + gy * (yc0 - Y[0]));
      /* a colour at 0 or 255 can round past it inside the triangle */
      if (j < 4 && (step[j] | down[j]) && (A[j][0] == 0 || A[j][1] == 0 || A[j][2] == 0 || A[j][0] == 255 ||
                                          A[j][1] == 255 || A[j][2] == 255))
         clamp_c = 1;
   }
   /* the edges' steps a row (a flat edge, on a row or none, kept in range) */
   s_tb = clampf((X[bo] - X[t]) / (Y[bo] - Y[t]), -FAR, FAR);
   s_tm = Y[m] > Y[t] ? clampf((X[m] - X[t]) / (Y[m] - Y[t]), -FAR, FAR) : 0;
   s_mb = Y[bo] > Y[m] ? clampf((X[bo] - X[m]) / (Y[bo] - Y[m]), -FAR, FAR) : 0;
   mid_left = X[m] < X[t] + (Y[m] - Y[t]) * s_tb;
   ym = first_px(fix(Y[m]));            /* the first row on the lower short edge */
   el = fix(X[t] + (yc0 - Y[t]) * s_tb);
   dl = fix(s_tb);
   if (y0 < ym) {
      es = fix(X[t] + (yc0 - Y[t]) * s_tm);
      ds = fix(s_tm);
   } else {
      es = fix(X[m] + (yc0 - Y[m]) * s_mb);
      ds = fix(s_mb);
   }
   if (na == 4 && cur_blend == BL_OFF && !clamp_c) {
      /* opaque, no texture (the hills): the row's pixels right here */
      const int32_t sr = step[0], sg = step[1], sb = step[2];
      int32_t vr = rowv[0], vg = rowv[1], vb = rowv[2];

      for (y = y0; y < y1; y++, vr += down[0], vg += down[1], vb += down[2], el += dl, es += ds) {
         int x0, x1;

         if (y == ym && y != y0) {
            es = fix(X[m] + ((float)y + 0.5f - Y[m]) * s_mb);
            ds = fix(s_mb);
         }
         x0 = first_px(mid_left ? es : el);
         x1 = first_px(mid_left ? el : es);
         x0 = x0 < 0 ? 0 : x0;
         x1 = x1 > W ? W : x1;
         if (x0 < x1) {
            uint32_t *o = FB + (size_t)(H - 1 - y) * W;
            int32_t r = vr + sr * (x0 - xr), g = vg + sg * (x0 - xr), b = vb + sb * (x0 - xr);

            for (; x0 < x1; x0++, r += sr, g += sg, b += sb)
               o[x0] = (uint32_t)r >> 16 | ((uint32_t)g >> 16) << 8 | ((uint32_t)b >> 16) << 16 | 0xff000000u;
         }
      }
      return;
   }
   for (y = y0; y < y1; y++) {
      int x0, x1;

      if (y == ym && y != y0) {
         es = fix(X[m] + ((float)y + 0.5f - Y[m]) * s_mb);
         ds = fix(s_mb);
      }
      x0 = first_px(mid_left ? es : el);
      x1 = first_px(mid_left ? el : es);
      if (x0 < 0)
         x0 = 0;
      if (x1 > W)
         x1 = W;
      if (x0 < x1) {
         for (j = 0; j < na; j++)
            at[j] = rowv[j] + step[j] * (x0 - xr);
         span(y, x0, x1, at);
      }
      for (j = 0; j < na; j++)
         rowv[j] += down[j];
      el += dl;
      es += ds;
   }
}

/*
 * An upright rectangle from corner a to corner c, colours and v from a's
 * row to c's, u from a's column to c's: what its two triangles draw (the
 * same pixels and planes), one span a row instead of two.
 */
static void
box(const VTX *a, const VTX *c)
{
   const int na = cur_tex == TX_NONE ? 4 : 6;
   const float X0 = a->x * SC, X1 = c->x * SC, Y0 = a->y * SC, Y1 = c->y * SC;
   float A0[6], A1[6], gy, gxu = 0, yc0;
   int32_t at[6], rowv[6], down[6];
   int j, x0, x1, y0, y1, y;

   if (X0 == X1 || Y0 == Y1 || !(fabsf(X0) + fabsf(X1) + fabsf(Y0) + fabsf(Y1) < FAR))
      return;
   x0 = first_px(fix(X0 < X1 ? X0 : X1));
   x1 = first_px(fix(X0 < X1 ? X1 : X0));
   y0 = first_px(fix(Y0 < Y1 ? Y0 : Y1));
   y1 = first_px(fix(Y0 < Y1 ? Y1 : Y0));
   x0 = x0 < 0 ? 0 : x0;
   x1 = x1 > W ? W : x1;
   y0 = y0 < 0 ? 0 : y0;
   y1 = y1 > H ? H : y1;
   if (x0 >= x1 || y0 >= y1)
      return;
   clamp_c = clamp_t = 0;
   for (j = 0; j < 4; j++) {
      A0[j] = a->c[j];
      A1[j] = c->c[j];
      if (A0[j] != A1[j] && (A0[j] == 0 || A1[j] == 0 || A0[j] == 255 || A1[j] == 255))
         clamp_c = 1;
   }
   if (na == 6) {
      const struct tex *t = &tx[cur_tex];

      A0[4] = a->u * (float)t->w + 0.5f;
      A1[4] = c->u * (float)t->w + 0.5f;
      A0[5] = a->v * (float)t->h + 0.5f;
      A1[5] = c->v * (float)t->h + 0.5f;
      clamp_t = a->u < 0 || a->u > 1 || c->u < 0 || c->u > 1 || a->v < 0 || a->v > 1 || c->v < 0 || c->v > 1;
      gxu = (A1[4] - A0[4]) / (X1 - X0);
      if (!(fabsf(gxu) < 16000))
         return;
   }
   yc0 = (float)y0 + 0.5f;
   for (j = 0; j < na; j++) {
      if (j == 4) {
         /* u: along the row, the same in every row */
         step[4] = fix(gxu);
         rowv[4] = fix(A0[4] + gxu * ((float)x0 + 0.5f - X0));
         down[4] = 0;
         continue;
      }
      gy = (A1[j] - A0[j]) / (Y1 - Y0);
      if (!(fabsf(gy) < 16000))
         return;                        /* under a 60th of a pixel high: no centre */
      step[j] = 0;
      rowv[j] = fix(A0[j] + gy * (yc0 - Y0));
      down[j] = fix(gy);
   }
   for (y = y0; y < y1; y++) {
      for (j = 0; j < na; j++) {
         at[j] = rowv[j];
         rowv[j] += down[j];
      }
      span(y, x0, x1, at);
   }
}

/* a quadrangle as two triangles, or as a box when it is an upright one
   (rectangles, letters, sprites not turned) */
static void
quad4(const VTX *a, const VTX *b, const VTX *c, const VTX *d)
{
   if (a->y == b->y && c->y == d->y && a->x == d->x && b->x == c->x && !memcmp(a->c, b->c, 4) &&
       !memcmp(c->c, d->c, 4) && a->u == d->u && b->u == c->u && a->v == b->v && c->v == d->v) {
      box(a, c);
      return;
   }
   tri(a, b, c);
   tri(a, c, d);
}

static void
setc(uint8_t *c, float r, float g, float b, float a)
{
   c[0] = (uint8_t)(clampf(r, 0, 1) * 255);
   c[1] = (uint8_t)(clampf(g, 0, 1) * 255);
   c[2] = (uint8_t)(clampf(b, 0, 1) * 255);
   c[3] = (uint8_t)(clampf(a, 0, 1) * 255);
}

/* an axis-aligned rectangle: colours top and bottom, texture u0 v0 u1 v1 */
static void
rect(float x0, float y0, float x1, float y1, const float *top, const float *bot, float u0, float v0, float u1, float v1)
{
   VTX a, b, c, d;

   a.x = x0; a.y = y0; a.u = u0; a.v = v0; setc(a.c, top[0], top[1], top[2], top[3]);
   b.x = x1; b.y = y0; b.u = u1; b.v = v0; setc(b.c, top[0], top[1], top[2], top[3]);
   c.x = x1; c.y = y1; c.u = u1; c.v = v1; setc(c.c, bot[0], bot[1], bot[2], bot[3]);
   d.x = x0; d.y = y1; d.u = u0; d.v = v1; setc(d.c, bot[0], bot[1], bot[2], bot[3]);
   quad4(&a, &b, &c, &d);
}

/* a sprite of the atlas centred at x, y, size s, turned by a */
static void
sprite(int which, float x, float y, float s, float a, float r, float g, float b, float al)
{
   const float u0 = (which % 8) * 32 / 256.0f, v0 = (64 + (which / 8) * 32) / 128.0f;
   const float du = 31 / 256.0f, dv = 31 / 128.0f, hu = 0.5f / 256, hv = 0.5f / 128;
   const float ca = scos(a) * s * 0.5f, sa = ssin(a) * s * 0.5f;
   VTX p[4];
   int k;

   for (k = 0; k < 4; k++)
      setc(p[k].c, r, g, b, al);
   p[0].x = x - ca + sa; p[0].y = y - sa - ca; p[0].u = u0 + hu; p[0].v = v0 + hv;
   p[1].x = x + ca + sa; p[1].y = y + sa - ca; p[1].u = u0 + du; p[1].v = v0 + hv;
   p[2].x = x + ca - sa; p[2].y = y + sa + ca; p[2].u = u0 + du; p[2].v = v0 + dv;
   p[3].x = x - ca - sa; p[3].y = y - sa + ca; p[3].u = u0 + hu; p[3].v = v0 + dv;
   quad4(&p[0], &p[1], &p[2], &p[3]);
}

enum { SP_DOT, SP_FLAKE, SP_GLOW, SP_STAR, SP_SPARKLE };

/* ------------------------------------------------------------------ textures */

/* texture n, w x h RGBA bytes top row first (as glTexImage2D's rows) */
static void
upload(int n, int w, int h, const unsigned char *rgba)
{
   struct tex *t = &tx[n];
   int x, y;

   if (t->w != w || t->h != h || !t->px) {
      free(t->px);
      t->px = calloc((size_t)(w + 2) * (h + 2), 4);
      if (!t->px) {
         have_tex[n] = 0;
         return;
      }
      t->w = w;
      t->h = h;
      t->pw = w + 2;
   }
   for (y = 0; y < h; y++) {
      uint32_t *o = t->px + (size_t)(y + 1) * t->pw + 1;
      const unsigned char *s = rgba + (size_t)y * w * 4;

      for (x = 0; x < w; x++, s += 4)
         o[x] = (uint32_t)s[0] | (uint32_t)s[1] << 8 | (uint32_t)s[2] << 16 | (uint32_t)s[3] << 24;
   }
   t->ver++;
   have_tex[n] = 1;
}

/* our font: 5x7 letters, drawn into 16x16 cells with an outline */
static const char *const glyphs[][8] = {
   { " ", "     ", "     ", "     ", "     ", "     ", "     ", "     " },
   { "!", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "     ", "  #  " },
   { "'", "  #  ", "  #  ", " #   ", "     ", "     ", "     ", "     " },
   { "(", "   # ", "  #  ", " #   ", " #   ", " #   ", "  #  ", "   # " },
   { ")", " #   ", "  #  ", "   # ", "   # ", "   # ", "  #  ", " #   " },
   { "*", "     ", "# # #", " ### ", "#####", " ### ", "# # #", "     " },
   { "+", "     ", "  #  ", "  #  ", "#####", "  #  ", "  #  ", "     " },
   { ",", "     ", "     ", "     ", "     ", "  ## ", "  #  ", " #   " },
   { "-", "     ", "     ", "     ", " ### ", "     ", "     ", "     " },
   { ".", "     ", "     ", "     ", "     ", "     ", " ##  ", " ##  " },
   { "/", "    #", "   # ", "   # ", "  #  ", " #   ", " #   ", "#    " },
   { "0", " ### ", "#   #", "#  ##", "# # #", "##  #", "#   #", " ### " },
   { "1", "  #  ", " ##  ", "# #  ", "  #  ", "  #  ", "  #  ", "#####" },
   { "2", " ### ", "#   #", "    #", "  ## ", " #   ", "#    ", "#####" },
   { "3", "#### ", "    #", "    #", " ### ", "    #", "    #", "#### " },
   { "4", "   # ", "  ## ", " # # ", "#  # ", "#####", "   # ", "   # " },
   { "5", "#####", "#    ", "#### ", "    #", "    #", "#   #", " ### " },
   { "6", "  ## ", " #   ", "#    ", "#### ", "#   #", "#   #", " ### " },
   { "7", "#####", "    #", "   # ", "  #  ", "  #  ", " #   ", " #   " },
   { "8", " ### ", "#   #", "#   #", " ### ", "#   #", "#   #", " ### " },
   { "9", " ### ", "#   #", "#   #", " ####", "    #", "   # ", " ##  " },
   { ":", "     ", " ##  ", " ##  ", "     ", " ##  ", " ##  ", "     " },
   { "?", " ### ", "#   #", "    #", "   # ", "  #  ", "     ", "  #  " },
   { "&", " ##  ", "#  # ", "# #  ", " #   ", "# # #", "#  # ", " ## #" },
   { "A", "  #  ", " # # ", "#   #", "#   #", "#####", "#   #", "#   #" },
   { "B", "#### ", "#   #", "#   #", "#### ", "#   #", "#   #", "#### " },
   { "C", " ### ", "#   #", "#    ", "#    ", "#    ", "#   #", " ### " },
   { "D", "###  ", "#  # ", "#   #", "#   #", "#   #", "#  # ", "###  " },
   { "E", "#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#####" },
   { "F", "#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#    " },
   { "G", " ### ", "#   #", "#    ", "# ###", "#   #", "#   #", " ####" },
   { "H", "#   #", "#   #", "#   #", "#####", "#   #", "#   #", "#   #" },
   { "I", " ### ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", " ### " },
   { "J", "  ###", "   # ", "   # ", "   # ", "   # ", "#  # ", " ##  " },
   { "K", "#   #", "#  # ", "# #  ", "##   ", "# #  ", "#  # ", "#   #" },
   { "L", "#    ", "#    ", "#    ", "#    ", "#    ", "#    ", "#####" },
   { "M", "#   #", "## ##", "# # #", "# # #", "#   #", "#   #", "#   #" },
   { "N", "#   #", "##  #", "# # #", "#  ##", "#   #", "#   #", "#   #" },
   { "O", " ### ", "#   #", "#   #", "#   #", "#   #", "#   #", " ### " },
   { "P", "#### ", "#   #", "#   #", "#### ", "#    ", "#    ", "#    " },
   { "Q", " ### ", "#   #", "#   #", "#   #", "# # #", "#  # ", " ## #" },
   { "R", "#### ", "#   #", "#   #", "#### ", "# #  ", "#  # ", "#   #" },
   { "S", " ####", "#    ", "#    ", " ### ", "    #", "    #", "#### " },
   { "T", "#####", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  " },
   { "U", "#   #", "#   #", "#   #", "#   #", "#   #", "#   #", " ### " },
   { "V", "#   #", "#   #", "#   #", "#   #", "#   #", " # # ", "  #  " },
   { "W", "#   #", "#   #", "#   #", "# # #", "# # #", "# # #", " # # " },
   { "X", "#   #", "#   #", " # # ", "  #  ", " # # ", "#   #", "#   #" },
   { "Y", "#   #", "#   #", " # # ", "  #  ", "  #  ", "  #  ", "  #  " },
   { "Z", "#####", "    #", "   # ", "  #  ", " #   ", "#    ", "#####" },
};
#define NGLYPHS ((int)(sizeof(glyphs) / sizeof(glyphs[0])))
static signed char glyph_of[128];

static void
make_font(void)
{
   unsigned char *img = calloc(256 * 64, 4), on[16][16];
   int g, x, y, dx, dy;

   if (!img)
      return;
   memset(glyph_of, 0, sizeof(glyph_of));
   for (g = 0; g < NGLYPHS; g++) {
      const int cx = (g % 16) * 16, cy = (g / 16) * 16;

      glyph_of[(unsigned char)glyphs[g][0][0]] = (signed char)g;
      memset(on, 0, sizeof(on));
      for (y = 0; y < 7; y++)
         for (x = 0; x < 5; x++)
            if (glyphs[g][1 + y][x] == '#')
               for (dy = 0; dy < 2; dy++)
                  for (dx = 0; dx < 2; dx++)
                     on[1 + y * 2 + dy][3 + x * 2 + dx] = 1;
      for (y = 0; y < 16; y++)
         for (x = 0; x < 16; x++) {
            unsigned char *p = img + ((cy + y) * 256 + cx + x) * 4;
            int edge = 0;

            if (on[y][x]) {
               /* a little bevel: the top left of each stroke lighter */
               const int lit = (y > 0 && !on[y - 1][x]) || (x > 0 && !on[y][x - 1]);
               const int dark = (y < 15 && !on[y + 1][x]) || (x < 15 && !on[y][x + 1]);

               p[0] = p[1] = p[2] = lit ? 255 : dark ? 170 : 225;
               p[3] = 255;
               continue;
            }
            for (dy = -1; dy <= 1; dy++)
               for (dx = -1; dx <= 1; dx++)
                  if (y + dy >= 0 && y + dy < 16 && x + dx >= 0 && x + dx < 16 && on[y + dy][x + dx])
                     edge = 1;
            /* the outline and a shadow down right */
            if (edge || (y > 1 && x > 1 && on[y - 2][x - 2])) {
               p[0] = p[1] = p[2] = 0;
               p[3] = edge ? 230 : 140;
            }
         }
   }
   for (g = 'a'; g <= 'z'; g++)
      glyph_of[g] = glyph_of[g - 32];
   upload(TX_FONT, 256, 64, img);
   free(img);
}

/* the sprites, 32x32 each at row 64 of a 256x128 atlas (rows 0..63 unused);
   only polynomials per sample */
#define AT_H 128.0f

static void
make_sprites(void)
{
   unsigned char *img = calloc(256 * 128, 4);
   float arm[6][2], branch[6][2][2], star[10][2];
   int s, x, y, sx, sy, k;

   if (!img)
      return;
   for (k = 0; k < 6; k++) {
      const float a = k * PI / 3 + PI / 6;

      arm[k][0] = scos(a);
      arm[k][1] = ssin(a);
      branch[k][0][0] = scos(a - PI / 3);
      branch[k][0][1] = ssin(a - PI / 3);
      branch[k][1][0] = scos(a + PI / 3);
      branch[k][1][1] = ssin(a + PI / 3);
   }
   for (k = 0; k < 10; k++) {
      const float a = k * PI / 5, r = (k & 1) ? 0.40f : 0.95f;

      star[k][0] = ssin(a) * r;
      star[k][1] = -scos(a) * r;
   }
   for (s = 0; s <= SP_SPARKLE; s++)
      for (y = 0; y < 32; y++)
         for (x = 0; x < 32; x++) {
            unsigned char *p = img + ((64 + y) * 256 + s * 32 + x) * 4;
            float a = 0;

            /* 4x4 samples a pixel */
            for (sy = 0; sy < 4; sy++)
               for (sx = 0; sx < 4; sx++) {
                  const float px = (x + (sx + 0.5f) / 4 - 16) / 15.0f, py = (y + (sy + 0.5f) / 4 - 16) / 15.0f;
                  const float r2 = px * px + py * py;
                  float v = 0;

                  if (s == SP_DOT) {
                     v = r2 < 1 ? (1 - r2) * (1 - r2) * 1.4f : 0;
                  } else if (s == SP_GLOW) {
                     const float q = r2 < 1 ? 1 - r2 : 0;

                     v = q * q * q * q * 1.1f;
                  } else if (s == SP_SPARKLE) {
                     const float ax = clampf(1 - fabsf(px) * 14, 0, 1), ay = clampf(1 - fabsf(py) * 14, 0, 1);
                     const float lx = clampf(1 - fabsf(px), 0, 1), ly = clampf(1 - fabsf(py), 0, 1);
                     const float c = r2 < 0.04f ? 1 - r2 / 0.04f : 0;

                     v = ax * ly * ly + ay * lx * lx + c;
                  } else if (s == SP_STAR) {
                     /* inside the ten-cornered outline: crossings of a ray to the right */
                     int in = 0, i, j;

                     for (i = 0, j = 9; i < 10; j = i++)
                        if ((star[i][1] > py) != (star[j][1] > py) &&
                            px < (star[j][0] - star[i][0]) * (py - star[i][1]) / (star[j][1] - star[i][1]) + star[i][0])
                           in = !in;
                     v = (float)in;
                  } else if (s == SP_FLAKE) {
                     /* six arms with two pairs of branches each */
                     int b, side;

                     for (k = 0; k < 6; k++) {
                        const float dx = arm[k][0], dy = arm[k][1];
                        const float along = px * dx + py * dy, across = fabsf(-px * dy + py * dx);

                        if (along > 0 && along < 0.95f && across < 0.07f)
                           v = 1;
                        for (b = 0; b < 2; b++) {
                           const float at = b ? 0.62f : 0.40f, len = b ? 0.22f : 0.30f;
                           const float qx = px - dx * at, qy = py - dy * at;

                           for (side = 0; side < 2; side++) {
                              const float bx = branch[k][side][0], by = branch[k][side][1];
                              const float al = qx * bx + qy * by, ac = fabsf(-qx * by + qy * bx);

                              if (al > 0 && al < len && ac < 0.06f)
                                 v = 1;
                           }
                        }
                     }
                     if (r2 < 0.02f)
                        v = 1;
                  }
                  a += clampf(v, 0, 1);
               }
            p[0] = p[1] = p[2] = 255;
            p[3] = (unsigned char)(a / 16 * 255);
         }
   upload(TX_SPRITES, 256, 128, img);
   free(img);
}

/* the pictures' sizes in their textures of powers of two */
static int img_w[NB_TEX], img_h[NB_TEX], tex_w[NB_TEX], tex_h[NB_TEX];

/* ------------------------------------------------------------------ text */

static float
text_width(const char *s, float size)
{
   return (float)strlen(s) * size * 0.75f;
}

/* one letter, size units high, top colour and bottom colour */
static void
letter(int c, float x, float y, float size, const float *top, const float *bot)
{
   const int g = (c >= 0 && c < 128) ? glyph_of[c] : 0;
   const float u0 = (g % 16) * 16 / 256.0f, v0 = (g / 16) * 16 / 64.0f;

   if (g <= 0)
      return;
   use(TX_FONT, BL_ALPHA);
   rect(x - size * 0.1f, y, x + size * 0.9f, y + size, top, bot, u0, v0, u0 + 16 / 256.0f, v0 + 16 / 64.0f);
}

static void
text(const char *s, float x, float y, float size, const float *top, const float *bot)
{
   for (; *s; s++, x += size * 0.75f)
      letter(*s, x, y, size, top, bot);
}

static void
text_centred(const char *s, float y, float size, const float *top, const float *bot)
{
   text(s, (VW - text_width(s, size)) / 2, y, size, top, bot);
}

/* ------------------------------------------------------------------ 3D */

typedef struct { float x, y, z; } V3;

static float rot_c, rot_s, tilt_c, tilt_s, cam_d, focal, cen_x, cen_y;

static void
view(float yaw, float tilt, float dist, float fov_units, float cx, float cy)
{
   rot_c = scos(yaw);
   rot_s = ssin(yaw);
   tilt_c = scos(tilt);
   tilt_s = ssin(tilt);
   cam_d = dist;
   focal = fov_units;
   cen_x = cx;
   cen_y = cy;
}

/* model -> view space (y up, z towards the viewer) */
static V3
xform(V3 p)
{
   V3 r, o;

   r.x = p.x * rot_c + p.z * rot_s;
   r.z = -p.x * rot_s + p.z * rot_c;
   r.y = p.y;
   o.x = r.x;
   o.y = r.y * tilt_c - r.z * tilt_s;
   o.z = r.y * tilt_s + r.z * tilt_c;
   return o;
}

static V3
xform_dir(V3 n)
{
   return xform(n);
}

/* view space -> layout units; returns the scale at that depth */
static float
project(V3 v, float *sx, float *sy)
{
   const float k = focal / (cam_d - v.z);

   *sx = cen_x + v.x * k;
   *sy = cen_y - v.y * k;
   return k;
}

static int
faces_viewer(V3 p, V3 n)
{
   return n.x * -p.x + n.y * -p.y + n.z * (cam_d - p.z) > 0;
}

static V3
v3(float x, float y, float z)
{
   V3 v;

   v.x = x;
   v.y = y;
   v.z = z;
   return v;
}

static V3
norm(V3 v)
{
   const float l = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);

   return l > 0 ? v3(v.x / l, v.y / l, v.z / l) : v;
}

static float
lambert(V3 n)
{
   static const V3 L = { -0.45f, 0.55f, 0.70f };
   const float d = n.x * L.x + n.y * L.y + n.z * L.z;

   return d > 0 ? d : 0;
}

static void
pv(VTX *o, V3 v, float r, float g, float b, float a)
{
   project(v, &o->x, &o->y);
   o->u = o->v = 0;
   setc(o->c, r, g, b, a);
}

/* ------------------------------------------------------------------ scenery */

static float fade = 1;                  /* the current scene's opacity */

static void
draw_sky(void)
{
   static const float c0[4] = { 0.01f, 0.02f, 0.09f, 1 }, c1[4] = { 0.05f, 0.06f, 0.24f, 1 },
                      c2[4] = { 0.30f, 0.17f, 0.38f, 1 };

   use(TX_NONE, BL_OFF);
   rect(0, 0, VW, 230, c0, c1, 0, 0, 0, 0);
   rect(0, 230, VW, 380, c1, c2, 0, 0, 0, 0);
}

static void
draw_stars(void)
{
   int i;

   use(TX_SPRITES, BL_ADD);
   for (i = 0; i < 110; i++) {
      const int layer = i % 3;
      const float speed = 2.0f + layer * 4.0f;
      const float x = fract(rnd(i * 3) - T * speed / (VW + 20)) * (VW + 20) - 10;
      const float y = rnd(i * 3 + 1) * 300;
      const float tw = 0.55f + 0.45f * ssin(T * (1.5f + rnd(i * 3 + 2) * 4) + i);
      const float s = 3.0f + layer * 2.0f + (i % 17 == 0 ? 5 : 0);

      sprite(SP_DOT, x, y, s, 0, 0.8f, 0.85f, 1, tw);
      if (i % 17 == 0)
         sprite(SP_SPARKLE, x, y, 18 * tw, T * 0.3f, 0.7f, 0.8f, 1, tw * 0.8f);
   }
}

/* the moon, low on the right */
static void
draw_moon(void)
{
   const float x = VW * 0.82f, y = 92;

   use(TX_SPRITES, BL_ADD);
   sprite(SP_GLOW, x, y, 190, 0, 0.5f, 0.55f, 0.75f, 0.55f);
   use(TX_SPRITES, BL_ALPHA);
   sprite(SP_DOT, x, y, 62, 0, 1, 0.97f, 0.85f, 1);
   sprite(SP_DOT, x + 9, y - 6, 54, 0, 0.03f, 0.05f, 0.18f, 0.55f);     /* a crescent's shadow */
}

static float
hill(int layer, float x)
{
   const float base = layer ? 418 : 372;

   return base - (layer ? 22 : 34) * (0.5f + 0.5f * ssin(x * 0.011f + layer * 2.0f)) -
          (layer ? 10 : 18) * (0.5f + 0.5f * ssin(x * 0.027f + 1.3f + layer));
}

/* the far hill with its pines, then the near one, scrolling at their own speed */
static void
draw_hills(int layer)
{
   const float speed = layer ? 60 : 22, off = T * speed, step = 16;
   const float top_far[4] = { 0.55f, 0.60f, 0.78f, 1 }, bot_far[4] = { 0.30f, 0.33f, 0.52f, 1 };
   const float top_near[4] = { 0.97f, 0.98f, 1.0f, 1 }, bot_near[4] = { 0.66f, 0.72f, 0.88f, 1 };
   const float *tc = layer ? top_near : top_far, *bc2 = layer ? bot_near : bot_far;
   float x;

   use(TX_NONE, BL_OFF);
   for (x = -fract(off / step) * step; x < VW + step; x += step) {
      VTX a, b, c, d;
      const float y0 = hill(layer, x + off), y1 = hill(layer, x + step + off);

      a.x = x; a.y = y0; setc(a.c, tc[0], tc[1], tc[2], 1);
      b.x = x + step; b.y = y1; setc(b.c, tc[0], tc[1], tc[2], 1);
      c.x = x + step; c.y = VH; setc(c.c, bc2[0], bc2[1], bc2[2], 1);
      d.x = x; d.y = VH; setc(d.c, bc2[0], bc2[1], bc2[2], 1);
      a.u = a.v = b.u = b.v = c.u = c.v = d.u = d.v = 0;
      quad4(&a, &b, &c, &d);
   }
   if (layer)
      return;
   /* pines on the far hill: dark triangles, every 70 units of the landscape */
   {
      const float first = (float)(int)(off / 70) * 70;

      for (x = first; x < off + VW + 70; x += 70) {
         const int id = (int)(x / 70);
         const float px = x - off + rnd(id) * 40, h = 26 + rnd(id + 7) * 26, base = hill(0, px + off) + 4;
         int k;

         for (k = 0; k < 3; k++) {
            VTX a, b, c;
            const float yb = base - k * h * 0.28f, w = h * (0.42f - k * 0.1f);

            a.x = px; a.y = yb - h * 0.55f; setc(a.c, 0.10f, 0.20f, 0.25f, 1);
            b.x = px + w; b.y = yb; setc(b.c, 0.12f, 0.24f, 0.30f, 1);
            c.x = px - w; c.y = yb; setc(c.c, 0.12f, 0.24f, 0.30f, 1);
            a.u = a.v = b.u = b.v = c.u = c.v = 0;
            tri(&a, &b, &c);
         }
         /* a window's light in some of the valley's houses */
         if (id % 3 == 0) {
            const float hx = px + 30, hy = hill(0, hx + off) + 6;
            const float wall[4] = { 0.20f, 0.14f, 0.20f, 1 }, lit[4] = { 1, 0.80f, 0.35f, 1 };

            rect(hx - 9, hy - 12, hx + 9, hy, wall, wall, 0, 0, 0, 0);
            rect(hx - 4, hy - 9, hx + 1, hy - 4, lit, lit, 0, 0, 0, 0);
            {
               VTX a, b, c;

               a.x = hx; a.y = hy - 21; setc(a.c, 0.9f, 0.92f, 1, 1);
               b.x = hx + 12; b.y = hy - 11; setc(b.c, 0.7f, 0.75f, 0.9f, 1);
               c.x = hx - 12; c.y = hy - 11; setc(c.c, 0.7f, 0.75f, 0.9f, 1);
               a.u = a.v = b.u = b.v = c.u = c.v = 0;
               tri(&a, &b, &c);
            }
         }
      }
   }
}

/* snow: layer 0 far and small, 1 middle, 2 near flakes; positions follow
   from the time alone, so the picture does not depend on the frame rate */
static void
draw_snow(int layer)
{
   static const int count[3] = { 140, 90, 22 };
   static const float size[3] = { 3.0f, 6.0f, 12.0f }, speed[3] = { 26, 52, 105 };
   const float wind = 18 * ssin(T * 0.23f) + 10;
   int i;

   use(TX_SPRITES, BL_ALPHA);
   for (i = 0; i < count[layer]; i++) {
      const unsigned id = (unsigned)(layer * 1000 + i);
      const float sp = speed[layer] * (0.75f + 0.5f * rnd(id * 5));
      const float range = VH + 40;
      const float y = fract(rnd(id * 5 + 1) + T * sp / range) * range - 20;
      const float sway = 14 * (layer + 1) * ssin(T * (0.8f + rnd(id * 5 + 2)) + i);
      const float x = fract(rnd(id * 5 + 3) + (T * wind * (layer + 1) * 0.5f + sway) / (VW + 40)) * (VW + 40) - 20;
      const float s = size[layer] * (0.7f + 0.6f * rnd(id * 5 + 4));
      const float a = layer == 0 ? 0.55f : layer == 1 ? 0.8f : 0.95f;

      if (layer == 2)
         sprite(SP_FLAKE, x, y, s * 1.6f, T * (rnd(id) - 0.5f) * 2, 1, 1, 1, a);
      else
         sprite(SP_DOT, x, y, s, 0, 0.92f, 0.95f, 1, a);
   }
}

/* ------------------------------------------------------------------ copper */

static void
copper_bar(float y, float h, float r, float g, float b, float a)
{
   const float mid[4] = { r, g, b, a }, edge[4] = { r * 0.15f, g * 0.15f, b * 0.15f, a };
   const float hi[4] = { 0.5f + r * 0.5f, 0.5f + g * 0.5f, 0.5f + b * 0.5f, a };

   rect(0, y - h, VW, y - h * 0.2f, edge, mid, 0, 0, 0, 0);
   rect(0, y - h * 0.2f, VW, y, mid, hi, 0, 0, 0, 0);
   rect(0, y, VW, y + h * 0.2f, hi, mid, 0, 0, 0, 0);
   rect(0, y + h * 0.2f, VW, y + h, mid, edge, 0, 0, 0, 0);
}

/* bars on a turning drum: the far half first, so the near ones pass in front;
   they swell and brighten with the music */
static void
draw_copper(float centre, float amp)
{
   static const float col[7][3] = {
      { 0.95f, 0.10f, 0.12f }, { 0.10f, 0.75f, 0.25f }, { 1.0f, 0.78f, 0.15f }, { 0.85f, 0.88f, 0.95f },
      { 0.95f, 0.10f, 0.12f }, { 0.10f, 0.75f, 0.25f }, { 1.0f, 0.78f, 0.15f }
   };
   int pass, i;

   use(TX_NONE, BL_ALPHA);
   for (pass = 0; pass < 2; pass++)
      for (i = 0; i < 7; i++) {
         const float ang = T * 1.6f + i * (2 * PI / 7);
         const float depth = scos(ang), lit = (0.6f + 0.4f * depth) * (1 + 0.35f * LV);

         if ((depth >= 0) != pass)
            continue;
         copper_bar(centre + ssin(ang) * amp, 9 + 4 * depth + 5 * LV, col[i][0] * lit, col[i][1] * lit, col[i][2] * lit,
                    fade * (0.55f + 0.45f * depth));
      }
}

/* thin lines of changing colour, as the copper did between screen parts */
static void
draw_copper_lines(float y)
{
   int i;

   use(TX_NONE, BL_OFF);
   for (i = 0; i < 3; i++) {
      const float p = T * 2 + i * 1.2f;
      const float c[4] = { 0.5f + 0.5f * ssin(p), 0.5f + 0.5f * ssin(p + 2.1f), 0.5f + 0.5f * ssin(p + 4.2f), 1 };
      const float d[4] = { c[0] * 0.4f, c[1] * 0.4f, c[2] * 0.4f, 1 };

      rect(0, y + i * 3, VW, y + i * 3 + 2, c, d, 0, 0, 0, 0);
   }
}

/* ------------------------------------------------------------------ the AMIX banner */

static void
draw_banner(float cx, float cy, float w)
{
   enum { GX = 18, GY = 6 };
   const float h = w * (have_tex[TX_AMIX] ? (float)img_h[TX_AMIX] / img_w[TX_AMIX] : 0.35f);
   const float yaw = 0.55f * ssin(T * 0.5f), tilt = 0.12f * ssin(T * 0.37f);
   const float us = have_tex[TX_AMIX] ? (float)img_w[TX_AMIX] / tex_w[TX_AMIX] : 1;
   const float vs = have_tex[TX_AMIX] ? (float)img_h[TX_AMIX] / tex_h[TX_AMIX] : 1;
   static VTX grid[2][GY + 1][GX + 1];
   int pass, i, j;

   view(yaw, tilt, 4.0f, 520, cx, cy);
   for (pass = 0; pass < 2; pass++) {
      const float border = pass == 0 ? 1.08f : 1.0f;

      for (j = 0; j <= GY; j++)
         for (i = 0; i <= GX; i++) {
            const float fx = (float)i / GX - 0.5f, fy = (float)j / GY - 0.5f;
            const float wave = 0.10f * ssin(fx * 5.0f - T * 2.6f) * (0.4f + fx + 0.5f);
            const float slope = 0.5f * scos(fx * 5.0f - T * 2.6f);
            const V3 p = xform(v3(fx * w / 100 * border, -fy * h / 100 * border, wave));
            const float light = 0.72f + 0.28f * clampf(lambert(norm(xform_dir(v3(-slope, 0, 1)))), 0, 1);
            VTX *o = &grid[pass][j][i];

            if (pass == 0) {
               const float gold = 0.5f + 0.5f * ssin(T * 3 + fx * 6);

               pv(o, p, (0.75f + 0.25f * gold) * light, (0.12f + 0.45f * gold) * light, 0.08f * light, fade);
            } else {
               pv(o, p, light, light, light, fade);
            }
            o->u = (fx + 0.5f) * us;
            o->v = (fy + 0.5f) * vs;
         }
      use(pass == 0 || !have_tex[TX_AMIX] ? TX_NONE : TX_AMIX, BL_ALPHA);
      for (j = 0; j < GY; j++)
         for (i = 0; i < GX; i++)
            quad4(&grid[pass][j][i], &grid[pass][j][i + 1], &grid[pass][j + 1][i + 1], &grid[pass][j + 1][i]);
   }
   if (!have_tex[TX_AMIX]) {
      static const float t[4] = { 0.30f, 0.28f, 0.26f, 1 }, b[4] = { 0.15f, 0.14f, 0.13f, 1 };

      text_centred("AMIX", cy - 40, 80, t, b);
   }
}

/* "MERRY CHRISTMAS", the letters bouncing one after the other */
static void
draw_title(const char *s, float y, float size)
{
   const float x0 = (VW - text_width(s, size)) / 2;
   int i;

   for (i = 0; s[i]; i++) {
      const float b = ssin(T * 4 - i * 0.45f);
      const float top[4] = { 1, 0.95f, 0.6f, fade }, bot[4] = { 0.95f, 0.15f + 0.2f * b, 0.1f, fade };

      letter(s[i], x0 + i * size * 0.75f, y - (b > 0 ? b * 14 : 0), size, top, bot);
   }
}

/* ------------------------------------------------------------------ the tree */

#define TIERS 4
static const struct { float y0, y1, r; } tier[TIERS] = {
   { -1.05f, 0.25f, 1.20f }, { -0.50f, 0.78f, 0.98f }, { 0.02f, 1.28f, 0.74f }, { 0.52f, 1.72f, 0.50f }
};
#define SEGS 18

static float
tree_radius(float y)
{
   float r = 0;
   int k;

   for (k = 0; k < TIERS; k++)
      if (y >= tier[k].y0 && y <= tier[k].y1) {
         const float rr = tier[k].r * (tier[k].y1 - y) / (tier[k].y1 - tier[k].y0);

         if (rr > r)
            r = rr;
      }
   return r;
}

static void
draw_cone(int k)
{
   const float y0 = tier[k].y0, y1 = tier[k].y1, r = tier[k].r, ym = y0 + (y1 - y0) * 0.16f, rm = r * 0.84f;
   const float slope = r / (y1 - y0);
   int i;

   use(TX_NONE, BL_ALPHA);
   for (i = 0; i < SEGS; i++) {
      const float a0 = i * 2 * PI / SEGS, a1 = (i + 1) * 2 * PI / SEGS, am = (a0 + a1) / 2;
      const V3 n = norm(xform_dir(v3(ssin(am), slope, scos(am))));
      const V3 tip = xform(v3(0, y1, 0));
      const V3 m0 = xform(v3(ssin(a0) * rm, ym, scos(a0) * rm)), m1 = xform(v3(ssin(a1) * rm, ym, scos(a1) * rm));
      const V3 b0 = xform(v3(ssin(a0) * r, y0 - (i & 1) * 0.05f, scos(a0) * r));
      const V3 b1 = xform(v3(ssin(a1) * r, y0 - ((i + 1) & 1) * 0.05f, scos(a1) * r));
      const float l = 0.30f + 0.70f * lambert(n), shade = 0.8f + 0.2f * (k / (float)TIERS);
      VTX t, p0, p1, q0, q1;

      if (!faces_viewer(m0, n))
         continue;
      pv(&t, tip, 0.10f * l, 0.42f * l * shade + 0.05f, 0.14f * l, fade);
      pv(&p0, m0, 0.07f * l, 0.34f * l * shade, 0.10f * l, fade);
      pv(&p1, m1, 0.07f * l, 0.34f * l * shade, 0.10f * l, fade);
      tri(&t, &p0, &p1);
      /* the snow on the branches' tips */
      pv(&q0, b0, 0.80f * l + 0.15f, 0.85f * l + 0.15f, 0.95f * l + 0.1f, fade);
      pv(&q1, b1, 0.80f * l + 0.15f, 0.85f * l + 0.15f, 0.95f * l + 0.1f, fade);
      quad4(&p0, &p1, &q1, &q0);
   }
}

static void
draw_trunk(void)
{
   int i;

   use(TX_NONE, BL_ALPHA);
   for (i = 0; i < 10; i++) {
      const float a0 = i * 2 * PI / 10, a1 = (i + 1) * 2 * PI / 10, am = (a0 + a1) / 2;
      const V3 n = norm(xform_dir(v3(ssin(am), 0, scos(am))));
      const V3 p0 = xform(v3(ssin(a0) * 0.17f, -1.45f, scos(a0) * 0.17f)), p1 = xform(v3(ssin(a1) * 0.17f, -1.45f, scos(a1) * 0.17f));
      const V3 q0 = xform(v3(ssin(a0) * 0.17f, -0.9f, scos(a0) * 0.17f)), q1 = xform(v3(ssin(a1) * 0.17f, -0.9f, scos(a1) * 0.17f));
      const float l = 0.3f + 0.7f * lambert(n);
      VTX a, b, c, d;

      if (!faces_viewer(p0, n))
         continue;
      pv(&a, q0, 0.40f * l, 0.24f * l, 0.12f * l, fade);
      pv(&b, q1, 0.40f * l, 0.24f * l, 0.12f * l, fade);
      pv(&c, p1, 0.30f * l, 0.17f * l, 0.08f * l, fade);
      pv(&d, p0, 0.30f * l, 0.17f * l, 0.08f * l, fade);
      quad4(&a, &b, &c, &d);
   }
}

/* a box with a ribbon: half size s at x, z on the ground, turned by its own a */
static void
draw_present(float x, float z, float s, float h, float a, const float *col)
{
   static const int face[6][4] = {
      { 0, 1, 2, 3 }, { 5, 4, 7, 6 }, { 4, 0, 3, 7 }, { 1, 5, 6, 2 }, { 3, 2, 6, 7 }, { 4, 5, 1, 0 }
   };
   static const float fn[6][3] = { { 0, 0, 1 }, { 0, 0, -1 }, { -1, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
   V3 c[8], wn;
   int f, k;
   const float ca = scos(a), sa = ssin(a), y0 = -1.45f;

   for (k = 0; k < 8; k++) {
      const float lx = (k & 1) ^ ((k >> 1) & 1) ? s : -s, lz = k < 4 ? s : -s, ly = (k & 2) ? y0 + h : y0;

      c[k] = xform(v3(x + lx * ca + lz * sa, ly, z - lx * sa + lz * ca));
   }
   use(TX_NONE, BL_ALPHA);
   for (f = 0; f < 6; f++) {
      const float nx = fn[f][0] * ca + fn[f][2] * sa, nz = -fn[f][0] * sa + fn[f][2] * ca;
      float l;
      VTX q[4];

      wn = norm(xform_dir(v3(nx, fn[f][1], nz)));
      if (!faces_viewer(c[face[f][0]], wn))
         continue;
      l = 0.35f + 0.65f * lambert(wn);
      for (k = 0; k < 4; k++)
         pv(&q[k], c[face[f][k]], col[0] * l, col[1] * l, col[2] * l, fade);
      quad4(&q[0], &q[1], &q[2], &q[3]);
      /* the ribbon across the middle of the face */
      {
         VTX r[4];
         const float rl = 0.45f + 0.55f * l;

         {
            V3 e0 = c[face[f][0]], e1 = c[face[f][1]], e2 = c[face[f][2]], e3 = c[face[f][3]];
            V3 p[4];
            const float t0 = 0.42f, t1 = 0.58f;

            p[0] = v3(e0.x + (e1.x - e0.x) * t0, e0.y + (e1.y - e0.y) * t0, e0.z + (e1.z - e0.z) * t0);
            p[1] = v3(e0.x + (e1.x - e0.x) * t1, e0.y + (e1.y - e0.y) * t1, e0.z + (e1.z - e0.z) * t1);
            p[2] = v3(e3.x + (e2.x - e3.x) * t1, e3.y + (e2.y - e3.y) * t1, e3.z + (e2.z - e3.z) * t1);
            p[3] = v3(e3.x + (e2.x - e3.x) * t0, e3.y + (e2.y - e3.y) * t0, e3.z + (e2.z - e3.z) * t0);
            for (k = 0; k < 4; k++)
               pv(&r[k], p[k], 1.0f * rl, 0.85f * rl, 0.3f * rl, fade);
            quad4(&r[0], &r[1], &r[2], &r[3]);
         }
      }
   }
}

static void
draw_tree(float cx, float cy, float units)
{
   static const float pcol[3][3] = { { 0.85f, 0.10f, 0.12f }, { 0.15f, 0.35f, 0.85f }, { 0.20f, 0.65f, 0.25f } };
   static const float px[3] = { 0.95f, -0.85f, 0.15f }, pz[3] = { 0.45f, 0.55f, 1.15f };
   static const float bcol[4][3] = { { 1, 0.15f, 0.15f }, { 1, 0.80f, 0.20f }, { 0.35f, 0.55f, 1 }, { 0.92f, 0.92f, 1 } };
   const float yaw = T * 0.55f;
   int k, i, pass;

   view(yaw, 0.20f, 6.5f, units, cx, cy);
   /* presents behind the tree, the tree, presents in front */
   for (pass = 0; pass < 2; pass++) {
      if (pass == 1) {
         draw_trunk();
         for (k = 0; k < TIERS; k++)
            draw_cone(k);
      }
      for (i = 0; i < 3; i++) {
         const V3 c = xform(v3(px[i], -1.2f, pz[i]));

         if ((c.z > 0) == pass)
            draw_present(px[i], pz[i], 0.24f - i * 0.03f, 0.40f - i * 0.06f, i * 0.7f, pcol[i]);
      }
   }
   /* baubles on the side facing us, each with its own sparkle */
   for (i = 0; i < 34; i++) {
      const float y = -0.95f + rnd(i * 7) * 2.45f, a = rnd(i * 7 + 1) * 2 * PI;
      const float r = tree_radius(y) * 0.92f;
      const V3 p = xform(v3(ssin(a) * r, y, scos(a) * r)), n = xform_dir(v3(ssin(a), 0.3f, scos(a)));
      const float *c = bcol[i & 3];
      float sx, sy, k2;

      if (r <= 0 || !faces_viewer(p, n))
         continue;
      k2 = project(p, &sx, &sy);
      use(TX_SPRITES, BL_ALPHA);
      sprite(SP_DOT, sx, sy, 0.17f * k2, 0, c[0], c[1], c[2], fade);
      sprite(SP_DOT, sx - 0.02f * k2, sy - 0.02f * k2, 0.06f * k2, 0, 1, 1, 1, 0.8f * fade);
   }
   /* the chain of lights winding down, a light running along it, their glow
      with the music */
   use(TX_SPRITES, BL_ADD);
   for (i = 0; i < 70; i++) {
      const float u = i / 70.0f, y = 1.62f - u * 2.6f, a = u * 7 * PI;
      const float r = tree_radius(y) + 0.03f;
      const V3 p = xform(v3(ssin(a) * r, y, scos(a) * r)), n = xform_dir(v3(ssin(a), 0.4f, scos(a)));
      const float on = 0.35f + 0.65f * smooth(0.6f, 1.0f, ssin(T * 5 - u * 30));
      float sx, sy;

      if (r <= 0.03f || !faces_viewer(p, n))
         continue;
      project(p, &sx, &sy);
      sprite(SP_GLOW, sx, sy, 26 * on * (1 + 0.4f * LV), 0, 1, 0.75f, 0.35f, on * fade);
      sprite(SP_DOT, sx, sy, 6, 0, 1, 0.95f, 0.8f, fade);
   }
   /* the star on top: turning with the tree, a halo that breathes and beats
      with the music */
   {
      const V3 top = xform(v3(0, 1.92f, 0));
      const float pulse = 0.75f + 0.25f * ssin(T * 3) + 0.35f * LV, turn = scos(yaw * 2);
      float sx, sy, k2;

      k2 = project(top, &sx, &sy);
      use(TX_SPRITES, BL_ADD);
      sprite(SP_GLOW, sx, sy, k2 * 1.6f * pulse, 0, 1, 0.85f, 0.4f, fade);
      sprite(SP_SPARKLE, sx, sy, k2 * 1.5f * pulse, T * 0.5f, 1, 0.95f, 0.7f, fade);
      use(TX_SPRITES, BL_ALPHA);
      {
         /* squeezed by its turn: the star's flat face seen from the side */
         const float s = k2 * 0.42f, w = s * (0.25f + 0.75f * fabsf(turn));
         const float u0 = SP_STAR * 32 / 256.0f, v0 = 64 / 128.0f, du = 31 / 256.0f, dv = 31 / 128.0f;
         const float c0[4] = { 1, 0.95f, 0.55f, fade }, c1[4] = { 1, 0.65f, 0.1f, fade };

         rect(sx - w / 2, sy - s / 2, sx + w / 2, sy + s / 2, c0, c1, u0, v0, u0 + du, v0 + dv);
      }
   }
}

/* ------------------------------------------------------------------ plasma */

static unsigned char plasma_img[64 * 64 * 4];
static unsigned char plasma_pal[256][4];

static void
make_plasma(void)
{
   int i;

   for (i = 0; i < 256; i++) {
      const float f = i / 255.0f;
      /* deep red, gold, a dark gap, deep green, gold again */
      float r = 0.5f + 0.5f * ssin(f * 2 * PI), g = 0.5f + 0.5f * ssin(f * 2 * PI + 2.4f), b = 0.10f;
      const float shine = smooth(0.85f, 1.0f, 0.5f + 0.5f * ssin(f * 6 * PI));

      r = r * 0.75f + shine * 0.25f;
      g = g * 0.55f + shine * 0.3f;
      plasma_pal[i][0] = (unsigned char)(clampf(r, 0, 1) * 255);
      plasma_pal[i][1] = (unsigned char)(clampf(g, 0, 1) * 255);
      plasma_pal[i][2] = (unsigned char)(clampf(b + shine * 0.2f, 0, 1) * 255);
      plasma_pal[i][3] = 255;
   }
   upload(TX_PLASMA, 64, 64, plasma_img);
}

static void
update_plasma(void)
{
   static unsigned char row_a[64], col_b[64];
   const float t = T;
   int x, y;

   for (x = 0; x < 64; x++)
      /* through int: below 0 wraps, as the PC's preview always had it (a
         float below 0 straight to unsigned char is undefined: the ARM
         saturates) */
      row_a[x] = (unsigned char)(int)(64 + 63 * ssin(x * 0.17f + t * 1.1f) + 32 * ssin(x * 0.07f - t * 0.6f));
   for (y = 0; y < 64; y++)
      col_b[y] = (unsigned char)(int)(64 + 63 * ssin(y * 0.13f - t * 0.9f));
   for (y = 0; y < 64; y++) {
      const int d = (int)(40 * ssin(y * 0.09f + t * 0.7f));
      unsigned char *o = plasma_img + y * 64 * 4;

      for (x = 0; x < 64; x++, o += 4) {
         const unsigned char *c = plasma_pal[(row_a[x] + col_b[y] + (unsigned char)((x + y) * 3 + d) + (int)(t * 40)) & 255];

         o[0] = c[0];
         o[1] = c[1];
         o[2] = c[2];
         o[3] = 255;
      }
   }
   upload(TX_PLASMA, 64, 64, plasma_img);
}

/* ------------------------------------------------------------------ the tribute */

static void
draw_tribute(float t_in)
{
   static const char *const lines[] = { "A TRIBUTE TO", "SUN MICROSYSTEMS", "AND", "COMMODORE-AMIGA" };
   const float w0[4] = { 1, 1, 1, 0.45f * fade }, w1[4] = { 1, 1, 1, 0.25f * fade };
   int i;

   update_plasma();
   use(TX_PLASMA, BL_ALPHA);
   rect(0, 0, VW, 380, w0, w1, 0.5f / 64, 0.5f / 64, 63.5f / 64, 63.5f / 64);
   draw_copper_lines(28);
   /* the Sun logo when it is there, turning slowly; else the letters */
   if (have_tex[TX_SUN]) {
      const float turn = scos(T * 0.9f), s = 150, x = VW * 0.25f, y = 200;
      const float u1 = (float)img_w[TX_SUN] / tex_w[TX_SUN], v1 = (float)img_h[TX_SUN] / tex_h[TX_SUN];
      const float w = s * (float)img_w[TX_SUN] / img_h[TX_SUN] * fabsf(turn);
      const float c[4] = { 1, 1, 1, fade };

      use(TX_SPRITES, BL_ADD);
      sprite(SP_GLOW, x, y, s * 2.2f, 0, 0.7f, 0.7f, 0.9f, 0.7f * fade);
      use(TX_SUN, BL_ALPHA);
      if (turn >= 0)
         rect(x - w / 2, y - s / 2, x + w / 2, y + s / 2, c, c, 0, 0, u1, v1);
      else
         rect(x - w / 2, y - s / 2, x + w / 2, y + s / 2, c, c, u1, 0, 0, v1);
   }
   for (i = 0; i < 4; i++) {
      /* each line types itself out after the one before */
      const char *s = lines[i];
      char buf[32];
      const int n = (int)clampf((t_in - i * 1.2f) * 14, 0, (float)strlen(s));
      const float size = (i & 1) ? 26 : 18;
      const float x = have_tex[TX_SUN] ? VW * 0.47f : (VW - text_width(s, size)) / 2;
      const float y = 110 + i * 46;
      const float g = 0.5f + 0.5f * ssin(T * 2 + i);
      const float top[4] = { 1, 1, 0.85f, fade }, bot[4] = { (i & 1) ? 0.95f : 0.6f, 0.55f + 0.3f * g, 0.2f, fade };

      memcpy(buf, s, (size_t)n);
      buf[n] = 0;
      text(buf, x, y, size, top, bot);
   }
}

/* ------------------------------------------------------------------ the scroller */

static const char scroll_text[] =
   "MERRY CHRISTMAS AND A HAPPY NEW YEAR FROM AMIX ON THE AMIGA 3000 ***  "
   "SEASON'S GREETINGS TO AMIX, TO EVERY AMIGA, TO SUN MICROSYSTEMS, TO OPENINDIANA, "
   "TO THE A3000 AND TO THE Z3660 ***  "
   "EVERY PIXEL IS COMPUTED BY THE SECOND ARM CORE OF THE Z3660, THE 68060 MIXES THE MUSIC ***  "
   "JINGLE BELLS AND DECK THE HALLS, ARRANGED FOR AMIX ***  "
   "FROHE WEIHNACHTEN * FELIZ NAVIDAD * BUON NATALE * JOYEUX NOEL * GOD JUL ***  "
   "PRESS ESC OR CLICK TO LEAVE ...          ";

static void
draw_scroller(float base, float size)
{
   const float adv = size * 0.75f, total = (float)(sizeof(scroll_text) - 1) * adv;
   const float off = fract(T * 110 / total) * total;
   int i;

   for (i = 0; i < (int)(sizeof(scroll_text) - 1); i++) {
      float x = VW + i * adv - off;

      if (x < -adv)
         x += total;
      if (x < -adv || x > VW)
         continue;
      {
         const float y = base + 16 * ssin(x * 0.012f + T * 2.2f);
         const float hue = x * 0.006f + T * 0.8f;
         const float top[4] = { 1, 1, 0.9f, 1 };
         const float bot[4] = { 0.55f + 0.45f * ssin(hue), 0.55f + 0.45f * ssin(hue + 2.1f), 0.30f + 0.3f * ssin(hue + 4.2f), 1 };

         letter(scroll_text[i], x, y, size, top, bot);
      }
   }
}

/* ------------------------------------------------------------------ the frame */

#define LOOP 60.0f
#define FADE_T 1.5f

static void
scene(int n, float t_in)
{
   switch (n) {
   case 0:                              /* AMIX */
      draw_copper(200, 70);
      draw_banner(VW / 2, 205, 260);
      draw_title("MERRY CHRISTMAS", 52, 34);
      break;
   case 1:                              /* the tree */
      draw_tree(VW / 2, 222, 520);
      {
         static const char *const wish[] = { "FROHE WEIHNACHTEN", "FELIZ NAVIDAD", "SEASON'S GREETINGS" };
         const char *s = wish[(int)(t_in / 6) % 3];
         const float top[4] = { 1, 1, 1, fade }, bot[4] = { 0.6f, 0.85f, 1, fade };

         text_centred(s, 28, 26, top, bot);
      }
      break;
   case 2:                              /* the tribute */
      draw_tribute(t_in);
      break;
   }
}

static void
draw_frame(void)
{
   static const float starts[4] = { 0, 21, 41, LOOP };
   const float lt = fract(T / LOOP) * LOOP;
   int s;

   /* no clear: the sky and the far hill cover the whole frame */
   draw_sky();
   draw_stars();
   draw_moon();
   draw_snow(0);
   draw_hills(0);
   /* the scenes, each fading in over the last FADE_T before its start
      while the one before fades out; scene 0 comes back at the loop's end */
   for (s = 0; s < 3; s++) {
      float f, t_in = lt - starts[s];

      if (s == 0 && lt >= LOOP - FADE_T) {
         f = smooth(LOOP - FADE_T, LOOP, lt);
         t_in = lt - LOOP;
      } else if (s == 0) {
         f = 1 - smooth(starts[1] - FADE_T, starts[1], lt);
      } else {
         f = smooth(starts[s] - FADE_T, starts[s], lt) * (1 - smooth(starts[s + 1] - FADE_T, starts[s + 1], lt));
      }
      fade = f;
      if (fade > 0.01f)
         scene(s, t_in);
   }
   fade = 1;
   draw_snow(1);
   draw_hills(1);
   draw_copper_lines(386);
   draw_scroller(412, 34);
   draw_snow(2);
   /* from black at the start */
   if (T < 2) {
      const float k4[4] = { 0, 0, 0, 1 - T / 2 };

      use(TX_NONE, BL_ALPHA);
      rect(0, 0, VW, VH, k4, k4, 0, 0, 0, 0);
   }
}

/* ------------------------------------------------------------------ entry points */

/* the buffers and the pictures made here, once: 0, or -1 without memory */
static int
init(void)
{
   static int ready;
   uint32_t **const buf[4] = { &line, &line_c, &hrow[0], &hrow[1] };
   int k;

   if (ready)
      return 0;
   for (k = 0; k < 4; k++)
      if (!*buf[k] && !(*buf[k] = malloc((MAXW + 8) * 4)))
         return -1;
   init_sine();
   make_font();
   make_sprites();
   make_plasma();
   if (!have_tex[TX_FONT] || !have_tex[TX_SPRITES] || !have_tex[TX_PLASMA])
      return -1;
   ready = 1;
   return 0;
}

/* a picture from the 060 (top row first): placed at the top left of a
   texture of powers of two, as the GL demo did, for the same coordinates */
void
xmasfx_image(int slot, int w, int h, const uint8_t *rgba)
{
   const int n = slot == XMASFX_AMIX ? TX_AMIX : slot == XMASFX_SUN ? TX_SUN : -1;
   unsigned char *img;
   int tw = 1, th = 1, y;

   if (n < 0)
      return;
   have_tex[n] = 0;
   if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || !rgba)
      return;
   while (tw < w)
      tw <<= 1;
   while (th < h)
      th <<= 1;
   img = calloc((size_t)tw * th, 4);
   if (!img)
      return;
   for (y = 0; y < h; y++)
      memcpy(img + (size_t)y * tw * 4, rgba + (size_t)y * w * 4, (size_t)w * 4);
   upload(n, tw, th, img);
   free(img);
   img_w[n] = w;
   img_h[n] = h;
   tex_w[n] = tw;
   tex_h[n] = th;
}

/* one frame of w x h at time seconds, level: the music's loudness 0..1 */
void
xmasfx_frame(uint32_t *fb, int w, int h, float time, float level)
{
   if (init() < 0 || w < 16 || h < 16 || w > MAXW)
      return;
   FB = fb;
   W = w;
   H = h;
   VW = VH * (float)w / (float)h;
   SC = (float)h / VH;
   T = time;
   LV = clampf(level, 0, 1);
   draw_frame();
}
