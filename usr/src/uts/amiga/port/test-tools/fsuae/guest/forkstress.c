/* forkstress N: N forks (every 8th child execs /bin/true), exit codes checked */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

int
main(int argc, char **argv)
{
	int n = argc > 1 ? atoi(argv[1]) : 100, i, st, errs = 0;
	pid_t pid;

	for (i = 0; i < n; i++) {
		pid = fork();
		if (pid < 0) {
			errs++;
			continue;
		}
		if (pid == 0) {
			if ((i & 7) == 0) {
				execl("/bin/true", "true", (char *)0);
				_exit(99);
			}
			_exit(i & 0x7f);
		}
		if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st) ||
		    WEXITSTATUS(st) != ((i & 7) == 0 ? 0 : (i & 0x7f)))
			errs++;
	}
	printf("forkstress %d: errors %d\n", n, errs);
	return errs != 0;
}
