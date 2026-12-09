// RSS measurement wrapper (test scaffolding).
// Usage: memwrap <program> [args...]
// Forks/execs the program and reports its peak RSS via getrusage.
// On macOS ru_maxrss is in bytes; on Linux it is kilobytes.
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv){
	if(argc < 2){
		fprintf(stderr, "usage: %s program [args...]\n", argv[0]);
		return 2;
	}
	pid_t pid = fork();
	if(pid == 0){
		execvp(argv[1], &argv[1]);
		perror("execvp");
		_exit(127);
	}
	int status = 0;
	waitpid(pid, &status, 0);
	struct rusage ru;
	if(getrusage(RUSAGE_CHILDREN, &ru) != 0){
		perror("getrusage");
		return 2;
	}
#ifdef __APPLE__
	fprintf(stderr, "peak RSS: %.2f MB (ru_maxrss=%ld bytes)\n",
	        ru.ru_maxrss / (1024.0 * 1024.0), (long)ru.ru_maxrss);
#else
	fprintf(stderr, "peak RSS: %.2f MB (ru_maxrss=%ld kB)\n",
	        ru.ru_maxrss / 1024.0, (long)ru.ru_maxrss);
#endif
	return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
