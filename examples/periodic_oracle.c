/*
 * periodic_oracle.c - example oracle for deflate_reduce
 *
 * Usage: periodic_oracle CANDIDATE
 *
 * The candidate is decoded entirely through the production trace API.  Its
 * match events are fed, together with the decoded plaintext, to the shared
 * periodic_keep() predicate.  Exit status 0 means the candidate is kept,
 * status 1 means it is an uninteresting ordinary candidate, and status 2
 * signals that the observation could not be completed.
 */

#include "libdeflate.h"
#include "task_support/periodic_predicate.h"

#include <stdio.h>
#include <stdlib.h>

#define MAX_BYTES	((size_t)1 << 20)

int
main(int argc, char **argv)
{
	FILE *f;
	unsigned char *in, *out;
	struct libdeflate_token *tokens;
	struct periodic_match *matches;
	size_t n, ntokens = 0, used = 0, nout = 0, nmatch = 0, i;
	struct libdeflate_decompressor *d;
	int result;
	enum libdeflate_result r;

	if (argc != 2)
		return 2;
	f = fopen(argv[1], "rb");
	if (f == NULL)
		return 2;
	in = malloc(MAX_BYTES + 1);
	out = malloc(MAX_BYTES + 1);
	tokens = malloc((MAX_BYTES + 1) * sizeof(tokens[0]));
	matches = malloc((MAX_BYTES + 1) * sizeof(matches[0]));
	if (in == NULL || out == NULL || tokens == NULL || matches == NULL) {
		fclose(f);
		return 2;
	}
	n = fread(in, 1, MAX_BYTES + 1, f);
	if (ferror(f) || n == 0 || n > MAX_BYTES) {
		fclose(f);
		return 2;
	}
	fclose(f);

	d = libdeflate_alloc_decompressor();
	if (d == NULL)
		return 2;
	/* Match facts come only from the real production trace. */
	r = libdeflate_deflate_trace(d, in, n, out, MAX_BYTES, tokens,
				     MAX_BYTES, &ntokens, &used, &nout);
	libdeflate_free_decompressor(d);
	if (r != LIBDEFLATE_SUCCESS || used != n || nout > MAX_BYTES)
		return 2;

	for (i = 0; i < ntokens; i++) {
		if (tokens[i].distance != 0) {
			matches[nmatch++] = (struct periodic_match){
				.out_offset = tokens[i].out_offset,
				.length = tokens[i].length,
				.distance = tokens[i].distance,
			};
		}
	}

	result = periodic_keep(out, nout, matches, nmatch) ? 0 : 1;
	free(matches);
	free(tokens);
	free(out);
	free(in);
	return result;
}
