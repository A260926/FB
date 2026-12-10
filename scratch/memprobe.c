// Run a command and report its peak resident set size in bytes, using
// getrusage(RUSAGE_CHILDREN). Verification helper only.
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv){
	if(argc < 2){ fprintf(stderr, "usage: memprobe cmd [args...]\n"); return 2; }
	pid_t pid = fork();
	if(pid < 0){ perror("fork"); return 2; }
	if(pid == 0){
		execv(argv[1], &argv[1]);
		perror("execv");
		_exit(127);
	}
	int status;
	if(waitpid(pid, &status, 0) < 0){ perror("waitpid"); return 2; }
	struct rusage ru;
	if(getrusage(RUSAGE_CHILDREN, &ru) != 0){ perror("getrusage"); return 2; }
	// On macOS ru_maxrss is bytes; on Linux it is kilobytes.
#if defined(__linux__)
	long bytes = ru.ru_maxrss * 1024L;
#else
	long bytes = ru.ru_maxrss;
#endif
	fprintf(stderr, "peak RSS: %ld bytes (%.2f MiB)\n", bytes, bytes / 1048576.0);
	return WIFEXITED(status) ? WEXITSTATUS(status) : 2;
}
