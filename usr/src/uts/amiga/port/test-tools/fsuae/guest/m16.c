/*
 * m16.c -- move16 on user pages (the 2026-11-09 box hang, memory
 * move16-hang-528mb-kernel).  Copies MB megabytes, page by page, with
 * `move16 (a0)+,(a1)+` (256 per 4 KB page) into a page-aligned buffer.
 *
 *   m16 MODE MB
 *     MODE t: both buffers touched first (no fault inside move16)
 *          d: destination fresh (first write to each page is the move16)
 *          s: source fresh (first read of each page is the move16)
 * Prints "m16 MODE ok" with a checksum, or never returns if the kernel
 * loops on the fault.  Built with the AMIX cross gcc 2.7.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void
copy_page(char *src, char *dst)
{
	__asm__ volatile(
	    "mov.l %0,%%a0\n\t"
	    "mov.l %1,%%a1\n\t"
	    "mov.l &255,%%d0\n"
	    "1:\t.word 0xf620,0x9000\n\t"	/* move16 (a0)+,(a1)+ */
	    "dbra %%d0,1b"
	    : : "g" (src), "g" (dst) : "a0", "a1", "d0", "memory");
}

int
main(int argc, char **argv)
{
	int mode = argc > 1 ? argv[1][0] : 't';
	int mb = argc > 2 ? atoi(argv[2]) : 4;
	unsigned long len = (unsigned long)mb << 20, i, sum = 0;
	char *sraw = malloc(len + 4096), *draw = malloc(len + 4096);
	char *s, *d;

	if (!sraw || !draw) {
		printf("m16 %c: malloc failed\n", mode);
		return 2;
	}
	s = (char *)(((unsigned long)sraw + 4095) & ~4095UL);
	d = (char *)(((unsigned long)draw + 4095) & ~4095UL);
	if (mode != 's')
		for (i = 0; i < len; i++)
			s[i] = (char)(i * 7 + (i >> 12));
	if (mode == 't')
		memset(d, 0, len);
	printf("m16 %c: %d MB src %p dst %p\n", mode, mb, (void *)s, (void *)d);
	fflush(stdout);
	for (i = 0; i < len; i += 4096)
		copy_page(s + i, d + i);
	for (i = 0; i < len; i++) {
		if (d[i] != s[i]) {
			printf("m16 %c: MISMATCH at %lu\n", mode, i);
			return 1;
		}
		sum += (unsigned char)d[i];
	}
	printf("m16 %c ok sum %lu\n", mode, sum);
	return 0;
}
