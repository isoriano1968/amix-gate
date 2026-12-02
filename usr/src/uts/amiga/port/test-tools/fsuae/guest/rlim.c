/* rlim: the process resource limits */
#include <stdio.h>
#include <sys/time.h>
#include <sys/resource.h>

int
main(void)
{
	static const char *nm[] = { "cpu", "fsize", "data", "stack", "core",
	    "nofile", "vmem" };
	struct rlimit r;
	int i;

	for (i = 0; i < 7; i++)
		if (getrlimit(i, &r) == 0)
			printf("%-6s cur %ld max %ld\n", nm[i], (long)r.rlim_cur,
			    (long)r.rlim_max);
	return 0;
}
