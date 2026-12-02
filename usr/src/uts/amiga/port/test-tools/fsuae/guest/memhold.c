/* memhold MB SECS: fill MB megabytes (4 MB chunks) with an address pattern,
   hold, verify */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define CH (4UL << 20)

int
main(int argc, char **argv)
{
	int mb = argc > 1 ? atoi(argv[1]) : 16;
	int secs = argc > 2 ? atoi(argv[2]) : 10;
	int n = (mb + 3) / 4, c;
	unsigned long *p[64], i, w = CH / sizeof(unsigned long), bad = 0;

	if (n > 64)
		n = 64;
	for (c = 0; c < n; c++) {
		if (!(p[c] = (unsigned long *)malloc(CH))) {
			printf("memhold %d: malloc failed at %d MB\n", mb, c * 4);
			return 2;
		}
		for (i = 0; i < w; i++)
			p[c][i] = (unsigned long)&p[c][i] ^ 0xa5c3e1f0UL;
	}
	sleep(secs);
	for (c = 0; c < n; c++)
		for (i = 0; i < w; i++)
			if (p[c][i] != ((unsigned long)&p[c][i] ^ 0xa5c3e1f0UL))
				bad++;
	printf("memhold %d MB %lx-%lx: bad %lu\n", mb, (unsigned long)p[0],
	    (unsigned long)p[n - 1] + CH, bad);
	return bad != 0;
}
