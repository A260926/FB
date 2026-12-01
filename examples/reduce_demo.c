/*
 * reduce_demo.c - end-to-end demonstration of the DEFLATE reducer
 *
 * It first drives deflate_reduce against the stored "hello" fixture and
 * confirms the initial rejection contract (exit 1, nothing published).  It
 * then runs the real noisy reduction and verifies that the 15-byte plaintext
 * was reduced to exactly "ABCABCABC" while retaining an overlapping-copy
 * match (length > distance).  All child programs are exec'd directly without
 * a shell and use only local files.
 */

#include "libdeflate.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_BYTES	((size_t)1 << 20)

static int
run_program(const char *prog, char *const argv[])
{
	pid_t pid = fork();
	int status;

	if (pid < 0)
		return -1;
	if (pid == 0) {
		int devnull = open("/dev/null", O_RDWR);

		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDOUT_FILENO);
			dup2(devnull, STDERR_FILENO);
			if (devnull > STDERR_FILENO)
				close(devnull);
		}
		execv(prog, argv);
		_exit(127);
	}
	if (waitpid(pid, &status, 0) < 0)
		return -1;
	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	return -1;
}

static int
file_exists(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0;
}

static int
read_file(const char *path, unsigned char *buf, size_t *n_out)
{
	FILE *f = fopen(path, "rb");
	size_t n;

	if (f == NULL)
		return -1;
	n = fread(buf, 1, MAX_BYTES, f);
	if (ferror(f)) {
		fclose(f);
		return -1;
	}
	fclose(f);
	*n_out = n;
	return 0;
}

static int
trace_stream(const unsigned char *in, size_t in_len, unsigned char *out,
	     struct libdeflate_token *tokens, size_t *ntokens,
	     size_t *nout)
{
	size_t used = 0;
	struct libdeflate_decompressor *d = libdeflate_alloc_decompressor();
	enum libdeflate_result r;

	if (d == NULL)
		return -1;
	r = libdeflate_deflate_trace(d, in, in_len, out, MAX_BYTES, tokens,
				     MAX_BYTES, ntokens, &used, nout);
	libdeflate_free_decompressor(d);
	if (r != LIBDEFLATE_SUCCESS || used != in_len)
		return -1;
	return 0;
}

int
main(void)
{
	static const char *const reducer = ".task-build/deflate_reduce";
	static const char *const oracle = ".task-build/periodic_oracle";
	const char *const rejected = ".task-build/demo_rejected.deflate";
	const char *const reduced = ".task-build/reduced.deflate";
	char rejected_json[256];
	char reduced_json[256];
	unsigned char *inbuf, *outbuf;
	struct libdeflate_token *tokens;
	size_t in_len = 0, out_len = 0, ntokens = 0;
	size_t noisy_len = 0, noisy_plain = 0, noisy_tokens = 0;
	size_t red_len = 0, red_plain = 0, red_tokens = 0;
	int overlap = 0, i, status;

	snprintf(rejected_json, sizeof rejected_json, "%s.json", rejected);
	snprintf(reduced_json, sizeof reduced_json, "%s.json", reduced);

	inbuf = malloc(MAX_BYTES + 1);
	outbuf = malloc(MAX_BYTES + 1);
	tokens = malloc((MAX_BYTES + 1) * sizeof(tokens[0]));
	if (inbuf == NULL || outbuf == NULL || tokens == NULL)
		return 2;

	/* Part 1: the stored hello fixture must be rejected up front. */
	unlink(rejected);
	unlink(rejected_json);
	{
		char *argv[] = {
			(char *)reducer, "--input", "fixtures/stored.deflate",
			"--output", (char *)rejected,
			"--max-calls", "1000",
			"--timeout-ms", "1000",
			"--oracle", (char *)oracle, NULL,
		};
		status = run_program(reducer, argv);
	}
	if (status != 1) {
		fprintf(stderr, "stored fixture: expected exit 1, got %d\n",
			status);
		return 3;
	}
	if (file_exists(rejected) || file_exists(rejected_json)) {
		fprintf(stderr, "stored fixture: result was published\n");
		return 4;
	}

	/* The noisy input is a 15-byte plaintext with 10 trace events. */
	if (read_file("fixtures/noisy.deflate", inbuf, &noisy_len))
		return 5;
	if (trace_stream(inbuf, noisy_len, outbuf, tokens, &noisy_tokens,
			 &noisy_plain) ||
	    noisy_plain != 15 ||
	    memcmp(outbuf, "XYZABCABCABCQRS", 15) != 0)
		return 6;

	/* Part 2: the actual noisy reduction. */
	unlink(reduced);
	unlink(reduced_json);
	{
		char *argv[] = {
			(char *)reducer, "--input", "fixtures/noisy.deflate",
			"--output", (char *)reduced,
			"--max-calls", "1000",
			"--timeout-ms", "1000",
			"--oracle", (char *)oracle, NULL,
		};
		status = run_program(reducer, argv);
	}
	if (status != 0) {
		fprintf(stderr, "noisy reduction: expected exit 0, got %d\n",
			status);
		return 7;
	}
	if (!file_exists(reduced) || !file_exists(reduced_json)) {
		fprintf(stderr, "noisy reduction: result not published\n");
		return 8;
	}
	if (read_file(reduced, inbuf, &red_len))
		return 9;
	if (trace_stream(inbuf, red_len, outbuf, tokens, &red_tokens,
			 &red_plain))
		return 10;
	if (red_plain != 9 || memcmp(outbuf, "ABCABCABC", 9) != 0) {
		fprintf(stderr, "reduced plaintext is not ABCABCABC\n");
		return 11;
	}
	for (i = 0; i < (int)red_tokens; i++) {
		if (tokens[i].distance != 0 &&
		    tokens[i].length > tokens[i].distance)
			overlap = 1;
	}
	if (!overlap) {
		fprintf(stderr, "reduced stream lost its overlap match\n");
		return 12;
	}
	/* The 15-byte input really did lose events and bytes. */
	if (!(red_plain < noisy_plain && red_tokens < noisy_tokens)) {
		fprintf(stderr, "no deletion observed\n");
		return 13;
	}
	(void)in_len;
	(void)out_len;
	(void)ntokens;
	printf("REDUCE_DEMO_OK decoded=9 overlap=1\n");
	return 0;
}
