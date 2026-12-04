/* rtgnode: open each RTG node given and ask RTGIOC_GETCAPS (io/rtgcaps.h);
 * without a board the open succeeds (the drivers probe at boot, not at open)
 * and the ioctl says ENXIO.  Prints one line per node. */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>

/* SVR4 expanded dev_t: 14 major bits over 18 minor bits */
#define MAJ(d)	((int)(((unsigned long)(d) >> 18) & 0x3fff))
#define RTGIOC_GETCAPS	(('R' << 8) | 1)
struct rtg_caps {
	unsigned short version, size;
	char board[24];
	unsigned long caps, depths, fb_size, max_width, max_height;
};

int
main(int argc, char **argv)
{
	struct rtg_caps c;
	struct stat st;
	int i, fd;

	for (i = 1; i < argc; i++) {
		if (stat(argv[i], &st) < 0) {
			printf("%s: no node (errno %d)\n", argv[i], errno);
			continue;
		}
		fd = open(argv[i], O_RDWR);
		if (fd < 0) {
			printf("%s: major %d: open errno %d\n", argv[i],
			    MAJ(st.st_rdev), errno);
			continue;
		}
		memset(&c, 0, sizeof(c));
		c.version = 1;
		c.size = sizeof(c);
		if (ioctl(fd, RTGIOC_GETCAPS, (char *)&c) == 0)
			printf("%s: major %d: open ok, GETCAPS board \"%.23s\" depths 0x%lx\n",
			    argv[i], MAJ(st.st_rdev), c.board, c.depths);
		else
			printf("%s: major %d: open ok, GETCAPS errno %d\n", argv[i],
			    MAJ(st.st_rdev), errno);
		close(fd);
	}
	return 0;
}
