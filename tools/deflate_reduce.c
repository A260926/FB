/*
 * deflate_reduce.c - reference-guided reducer for raw DEFLATE fixtures
 *
 * Usage:
 *   deflate_reduce --input STREAM --output STREAM --max-calls N \
 *                  --timeout-ms MS --oracle PROGRAM
 *
 * The input must be exactly one complete raw DEFLATE stream whose compressed
 * and uncompressed sizes are at most 1 MiB.  The stream is traced through the
 * production decompressor (libdeflate_deflate_trace), re-encoded as a single
 * final fixed-Huffman block without any re-matching, and then reduced one
 * token at a time.  Removing a token also transitively removes every match
 * whose source bytes overlap the removed output.  Each candidate is verified
 * by real decompression and only kept when the supplied oracle accepts it.
 *
 * This finds a local minimum with respect to the single-token deletion
 * closure transform only; it is not claimed to be byte- or globally minimal.
 */

#include "libdeflate.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

typedef unsigned char byte;

#define MAX_STREAM_BYTES	((size_t)1 << 20)

/* Exit statuses documented for this tool. */
#define EXIT_COMPLETE		0
#define EXIT_INITIAL_REJECTED	1
#define EXIT_BUDGET		2
#define EXIT_INFRA		3
#define EXIT_CANONICAL_REJECTED	4
#define EXIT_USAGE		5

enum oracle_verdict {
	ORACLE_KEEP,
	ORACLE_REJECT,
	ORACLE_INFRA_ERROR,
	ORACLE_NO_BUDGET,
};

struct growable {
	byte *data;
	size_t len;
	size_t cap;
};

/* ========================================================================== */
/*                          LSB-first bitstream writer                        */
/* ========================================================================== */

struct bitwriter {
	struct growable out;
	unsigned bitbuf;
	unsigned nbits;
};

static int
gw_reserve(struct growable *g, size_t extra)
{
	size_t cap;
	byte *p;

	if (g->len + extra < g->len)
		return -1;
	if (g->len + extra <= g->cap)
		return 0;
	cap = g->cap ? g->cap : 64;
	while (cap < g->len + extra) {
		if (cap > SIZE_MAX / 2)
			return -1;
		cap *= 2;
	}
	p = realloc(g->data, cap);
	if (p == NULL)
		return -1;
	g->data = p;
	g->cap = cap;
	return 0;
}

static void
bw_init(struct bitwriter *bw)
{
	memset(bw, 0, sizeof(*bw));
}

static void
bw_free(struct bitwriter *bw)
{
	free(bw->out.data);
}

/* Write 'nbits' low-order bits of 'value', least significant bit first. */
static int
bw_bits(struct bitwriter *bw, unsigned value, unsigned nbits)
{
	while (nbits > 0) {
		unsigned take = 32 - bw->nbits;
		if (take > nbits)
			take = nbits;
		bw->bitbuf |= (value & ((1U << take) - 1U)) << bw->nbits;
		bw->nbits += take;
		value >>= take;
		nbits -= take;
		while (bw->nbits >= 8) {
			if (gw_reserve(&bw->out, 1))
				return -1;
			bw->out.data[bw->out.len++] =
				(byte)(bw->bitbuf & 0xFF);
			bw->bitbuf >>= 8;
			bw->nbits -= 8;
		}
	}
	return 0;
}

/* Flush the partial final byte; unused high bits are zero. */
static int
bw_flush(struct bitwriter *bw)
{
	if (bw->nbits > 0) {
		if (gw_reserve(&bw->out, 1))
			return -1;
		bw->out.data[bw->out.len++] = (byte)(bw->bitbuf & 0xFF);
		bw->bitbuf = 0;
		bw->nbits = 0;
	}
	return 0;
}

/* ========================================================================== */
/*                Fixed (static) Huffman DEFLATE block encoding               */
/* ========================================================================== */

/* RFC 1951 length base and extra-bit tables, symbols 257..285. */
static const unsigned length_base[29] = {
	3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
	35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
};
static const unsigned length_extra[29] = {
	0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
	3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
};
static const unsigned offset_base[30] = {
	1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
	257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193,
	12289, 16385, 24577,
};
static const unsigned offset_extra[30] = {
	0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
	7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
};

/* Emit a bit-reversed canonical codeword of 'nbits' bits. */
static int
emit_code(struct bitwriter *bw, unsigned code, unsigned nbits)
{
	unsigned reversed = 0;
	unsigned i;

	for (i = 0; i < nbits; i++)
		reversed |= ((code >> i) & 1U) << (nbits - 1 - i);
	return bw_bits(bw, reversed, nbits);
}

/* Fixed literal/length code: canonical MSB-first code and its length. */
static void
fixed_litlen_code(unsigned sym, unsigned *code, unsigned *nbits)
{
	if (sym <= 143) {
		*code = 0x30 + sym;
		*nbits = 8;
	} else if (sym <= 255) {
		*code = 0x190 + (sym - 144);
		*nbits = 9;
	} else if (sym <= 279) {
		*code = sym - 256;
		*nbits = 7;
	} else {
		*code = 0xC0 + (sym - 280);
		*nbits = 8;
	}
}

static int
emit_litlen_symbol(struct bitwriter *bw, unsigned sym)
{
	unsigned code, nbits;

	fixed_litlen_code(sym, &code, &nbits);
	return emit_code(bw, code, nbits);
}

static int
emit_match(struct bitwriter *bw, unsigned length, unsigned distance)
{
	unsigned i, sym;

	for (i = 0; i < 29; i++) {
		unsigned max = length_base[i] +
			       ((1U << length_extra[i]) - 1);
		if (length >= length_base[i] && length <= max)
			break;
	}
	if (i == 29)
		return -1;
	sym = 257 + i;
	if (emit_litlen_symbol(bw, sym))
		return -1;
	if (length_extra[i] &&
	    bw_bits(bw, length - length_base[i], length_extra[i]))
		return -1;

	for (i = 0; i < 30; i++) {
		unsigned max = offset_base[i] +
			       ((1U << offset_extra[i]) - 1);
		if (distance >= offset_base[i] && distance <= max)
			break;
	}
	if (i == 30)
		return -1;
	/* Fixed distance code: 5-bit code equal to the symbol number. */
	if (emit_code(bw, i, 5))
		return -1;
	if (offset_extra[i] &&
	    bw_bits(bw, distance - offset_base[i], offset_extra[i]))
		return -1;
	return 0;
}

/*
 * Encode the given event sequence as one final fixed-Huffman block.  The
 * literal values and match length/distance pairs are preserved exactly; the
 * compressor is not involved in any re-matching.
 */
static int
encode_fixed_block(const struct libdeflate_token *tokens, size_t ntokens,
		   struct growable *out)
{
	struct bitwriter bw;
	size_t i;

	bw_init(&bw);
	if (bw_bits(&bw, 1, 1))		/* BFINAL */
		goto fail;
	if (bw_bits(&bw, 1, 2))		/* BTYPE = 01 (fixed Huffman) */
		goto fail;
	for (i = 0; i < ntokens; i++) {
		const struct libdeflate_token *t = &tokens[i];

		if (t->distance == 0) {
			if (emit_litlen_symbol(&bw, t->literal))
				goto fail;
		} else {
			if (emit_match(&bw, t->length, t->distance))
				goto fail;
		}
	}
	if (emit_litlen_symbol(&bw, 256))	/* end of block */
		goto fail;
	if (bw_flush(&bw))
		goto fail;
	*out = bw.out;
	return 0;
fail:
	bw_free(&bw);
	return -1;
}

/* ========================================================================== */
/*                              Oracle invocation                             */
/* ========================================================================== */

struct oracle {
	const char *path;
	unsigned timeout_ms;
	unsigned max_calls;
	unsigned calls;
};

/*
 * Run the oracle with exactly one argument (the candidate path), without a
 * shell.  Exit 0 means keep, exit 1 means reject; every other outcome is an
 * infrastructure error.  The call budget is checked before spawning.
 */
static enum oracle_verdict
oracle_run(struct oracle *oc, const char *candidate_path)
{
	posix_spawn_file_actions_t facts;
	posix_spawnattr_t attr;
	struct timespec start, now;
	pid_t pid;
	int devnull, err;
	char *argv[3];

	if (oc->calls >= oc->max_calls)
		return ORACLE_NO_BUDGET;

	devnull = open("/dev/null", O_RDWR);
	if (devnull < 0)
		return ORACLE_INFRA_ERROR;
	if (posix_spawn_file_actions_init(&facts) != 0) {
		close(devnull);
		return ORACLE_INFRA_ERROR;
	}
	posix_spawn_file_actions_adddup2(&facts, devnull, STDIN_FILENO);
	posix_spawn_file_actions_adddup2(&facts, devnull, STDOUT_FILENO);
	posix_spawn_file_actions_adddup2(&facts, devnull, STDERR_FILENO);
	posix_spawnattr_init(&attr);
	/* Give the child its own process group so it can be reaped as one. */
	posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);

	argv[0] = (char *)oc->path;
	argv[1] = (char *)candidate_path;
	argv[2] = NULL;

	err = posix_spawn(&pid, oc->path, &facts, &attr, argv, environ);
	posix_spawn_file_actions_destroy(&facts);
	posix_spawnattr_destroy(&attr);
	close(devnull);
	if (err != 0)
		return ORACLE_INFRA_ERROR;
	oc->calls++;

	clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		int status = 0;
		pid_t r;
		long elapsed_ms;

		r = waitpid(pid, &status, WNOHANG);

		if (r == 0) {
			clock_gettime(CLOCK_MONOTONIC, &now);
			elapsed_ms = (now.tv_sec - start.tv_sec) * 1000 +
				     (now.tv_nsec - start.tv_nsec) /
					     1000000L;
			if (elapsed_ms >= (long)oc->timeout_ms) {
				int kill_status;

				/* Timeout: kill and reap the whole group. */
				kill(-pid, SIGKILL);
				while (waitpid(pid, &kill_status, 0) < 0 &&
				       errno == EINTR)
					;
				return ORACLE_INFRA_ERROR;
			}
			{
				struct timespec delay = {
					0, 2L * 1000 * 1000
				};
				nanosleep(&delay, NULL);
			}
			continue;
		}
		if (r < 0) {
			if (errno == EINTR)
				continue;
			return ORACLE_INFRA_ERROR;
		}
		if (WIFEXITED(status)) {
			int code = WEXITSTATUS(status);

			if (code == 0)
				return ORACLE_KEEP;
			if (code == 1)
				return ORACLE_REJECT;
			return ORACLE_INFRA_ERROR;
		}
		/* Signaled or otherwise abnormal: infrastructure error. */
		return ORACLE_INFRA_ERROR;
	}
}

/* ========================================================================== */
/*                              File publishing                               */
/* ========================================================================== */

static int
write_full(int fd, const byte *data, size_t len)
{
	while (len > 0) {
		ssize_t n = write(fd, data, len);

		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		data += n;
		len -= (size_t)n;
	}
	return 0;
}

static int
publish_bytes(const char *path, const byte *data, size_t len)
{
	char tmp[PATH_MAX];
	int fd;

	if (snprintf(tmp, sizeof tmp, "%s.tmpXXXXXX", path) >=
	    (int)sizeof tmp)
		return -1;
	fd = mkstemp(tmp);
	if (fd < 0)
		return -1;
	if (write_full(fd, data, len) || close(fd)) {
		close(fd);
		unlink(tmp);
		return -1;
	}
	if (rename(tmp, path)) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

static int
publish_report(const char *output_path, const char *status,
	       unsigned calls, size_t input_bytes, size_t result_bytes,
	       size_t plaintext_bytes, size_t token_count)
{
	char json_path[PATH_MAX];
	char tmp[PATH_MAX];
	char body[512];
	int n, fd;

	if (snprintf(json_path, sizeof json_path, "%s.json", output_path) >=
	    (int)sizeof json_path)
		return -1;
	n = snprintf(body, sizeof body,
		     "{\n"
		     "\t\"status\": \"%s\",\n"
		     "\t\"calls\": %u,\n"
		     "\t\"input_bytes\": %zu,\n"
		     "\t\"result_bytes\": %zu,\n"
		     "\t\"plaintext_bytes\": %zu,\n"
		     "\t\"token_count\": %zu\n"
		     "}\n",
		     status, calls, input_bytes, result_bytes,
		     plaintext_bytes, token_count);
	if (n < 0 || n >= (int)sizeof body)
		return -1;
	if (snprintf(tmp, sizeof tmp, "%s.tmpXXXXXX", json_path) >=
	    (int)sizeof tmp)
		return -1;
	fd = mkstemp(tmp);
	if (fd < 0)
		return -1;
	if (write_full(fd, (const byte *)body, (size_t)n) || close(fd)) {
		close(fd);
		unlink(tmp);
		return -1;
	}
	if (rename(tmp, json_path)) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

/* ========================================================================== */
/*                             Reduction machinery                            */
/* ========================================================================== */

struct reduce_ctx {
	const struct libdeflate_token *tokens;
	size_t ntokens;
	const byte *plaintext;
	size_t plaintext_len;
	bool *kept;
	/* Original output position -> compacted position, for kept bytes. */
	size_t *compact_pos;
	/* Whether each original output byte currently belongs to a kept token. */
	byte *covered;
	struct libdeflate_decompressor *decomp;
};

/*
 * Compute the deletion closure rooted at token 'root'.  'removed' marks every
 * token that must go.  A match at original position p depends only on the
 * original half-open interval
 * [p-distance, p-distance+min(length,distance)); bytes produced afterwards by
 * an overlapping copy belong to that copy and never create a self-loop.
 *
 * Whenever a token is removed, every still-kept match whose dependency
 * interval intersects that token's original output interval is removed too,
 * regardless of whether the removed token was a literal or another match.
 * Removing that match then cascades through its own output bytes until a
 * fixed point is reached.  A match can never remove itself because already
 * removed tokens are skipped.
 */
static int
compute_closure(struct reduce_ctx *ctx, size_t root, bool *removed)
{
	size_t *stack;
	size_t sp = 0;

	memset(removed, 0, ctx->ntokens * sizeof(removed[0]));
	stack = malloc(ctx->ntokens * sizeof(stack[0]));
	if (stack == NULL)
		return -1;
	removed[root] = true;
	stack[sp++] = root;
	while (sp > 0) {
		size_t j = stack[--sp];
		const struct libdeflate_token *tj = &ctx->tokens[j];
		size_t j_lo = tj->out_offset;
		size_t j_hi = j_lo + tj->length;
		size_t m;

		for (m = 0; m < ctx->ntokens; m++) {
			const struct libdeflate_token *tm;
			size_t p, dep_lo, dep_hi, dep_len;

			if (removed[m] || !ctx->kept[m])
				continue;
			tm = &ctx->tokens[m];
			if (tm->distance == 0)
				continue;	/* literals depend on nothing */
			p = tm->out_offset;
			dep_len = tm->length < tm->distance ?
				  tm->length : tm->distance;
			dep_lo = p - tm->distance;
			dep_hi = dep_lo + dep_len;
			/* Does match m read any byte produced by token j? */
			if (j_lo < dep_hi && dep_lo < j_hi) {
				removed[m] = true;
				stack[sp++] = m;
			}
		}
	}
	free(stack);
	return 0;
}

/*
 * Build the compacted candidate event sequence from the current kept set with
 * 'removed' applied.  Match distances are recomputed in the compacted output
 * coordinates while lengths are preserved.  The candidate plaintext is the
 * concatenation of the original output bytes of the kept tokens.
 */
static int
build_candidate(struct reduce_ctx *ctx, const bool *removed,
		struct libdeflate_token *cand, size_t *cand_nt,
		byte *cand_plain, size_t *cand_plain_len)
{
	size_t i, new_off = 0, nc = 0, np = 0;

	memset(ctx->covered, 0, ctx->plaintext_len);
	for (i = 0; i < ctx->ntokens; i++) {
		const struct libdeflate_token *t;
		size_t lo, hi, q;

		if (!ctx->kept[i] || removed[i])
			continue;
		t = &ctx->tokens[i];
		lo = t->out_offset;
		hi = lo + t->length;
		for (q = lo; q < hi; q++) {
			ctx->covered[q] = 1;
			ctx->compact_pos[q] = new_off + (q - lo);
		}
		memcpy(cand_plain + np, ctx->plaintext + lo, t->length);
		if (t->distance == 0) {
			cand[nc++] = (struct libdeflate_token){
				.out_offset = new_off,
				.length = 1,
				.distance = 0,
				.literal = t->literal,
			};
		} else {
			/*
			 * The match genuinely reads only its dependency
			 * interval [src_lo, src_lo+min(length,distance)); the
			 * rest of the distance range, and any bytes the
			 * overlapping copy produces itself, are not source
			 * bytes and need not be retained.
			 */
			size_t src_lo = lo - t->distance;
			size_t dep_len = t->length < t->distance ?
					 t->length : t->distance;
			size_t src_hi = src_lo + dep_len;
			size_t new_dist;

			/* Every genuinely referenced source byte must remain. */
			for (q = src_lo; q < src_hi; q++) {
				if (!ctx->covered[q])
					return -1;
			}
			new_dist = new_off - ctx->compact_pos[src_lo];
			if (new_dist < 1 || new_dist > 32768 ||
			    t->length < 3 || t->length > 258)
				return -1;
			cand[nc++] = (struct libdeflate_token){
				.out_offset = new_off,
				.length = t->length,
				.distance = (unsigned)new_dist,
				.literal = 0,
			};
		}
		new_off += t->length;
		np += t->length;
	}
	*cand_nt = nc;
	*cand_plain_len = np;
	return 0;
}

/* Verify by real decompression that the encoded candidate yields exactly the
 * concatenation of the retained tokens' original bytes. */
static int
verify_candidate(struct libdeflate_decompressor *decomp,
		 const byte *encoded, size_t encoded_len,
		 const byte *expected, size_t expected_len)
{
	byte *out = malloc(expected_len ? expected_len : 1);
	size_t actual_in = 0, actual_out = 0;
	enum libdeflate_result r;
	int ok;

	if (out == NULL)
		return -1;
	r = libdeflate_deflate_decompress_ex(decomp, encoded, encoded_len,
					     out, expected_len,
					     &actual_in, &actual_out);
	ok = (r == LIBDEFLATE_SUCCESS && actual_in == encoded_len &&
	      actual_out == expected_len &&
	      (expected_len == 0 ||
	       memcmp(out, expected, expected_len) == 0));
	free(out);
	return ok ? 0 : -1;
}

/* Rewrite the persistent candidate file in place with new bytes. */
static int
rewrite_candidate_file(int fd, const byte *data, size_t len)
{
	if (lseek(fd, 0, SEEK_SET) != 0)
		return -1;
	if (ftruncate(fd, 0))
		return -1;
	return write_full(fd, data, len);
}

/* ========================================================================== */
/*                                  Main                                      */
/* ========================================================================== */

struct args {
	const char *input;
	const char *output;
	const char *oracle;
	unsigned long max_calls;
	unsigned long timeout_ms;
};

static void
usage(const char *prog)
{
	fprintf(stderr,
		"usage: %s --input F --output F --max-calls N "
		"--timeout-ms MS --oracle PROGRAM\n", prog);
}

int
main(int argc, char **argv)
{
	struct args args = { NULL, NULL, NULL, 0, 0 };
	struct libdeflate_decompressor *decomp = NULL;
	FILE *inf = NULL;
	byte *input_data = NULL, *plaintext = NULL;
	struct libdeflate_token *tokens = NULL;
	struct growable canonical = { NULL, 0, 0 };
	bool *kept = NULL, *removed = NULL;
	struct libdeflate_token *cand_tokens = NULL;
	byte *cand_plain = NULL, *confirmed_data = NULL;
	struct reduce_ctx ctx;
	size_t *compact_pos = NULL;
	byte *covered = NULL;
	size_t input_len = 0, ntokens = 0, actual_in = 0, plaintext_len = 0;
	size_t confirmed_len = 0, confirmed_plain = 0, confirmed_ntokens = 0;
	char cand_path[PATH_MAX];
	struct oracle oc = {
		.path = NULL,
		.timeout_ms = 0,
		.max_calls = 0,
		.calls = 0,
	};
	int cand_fd = -1;
	int rc = EXIT_INFRA;
	int ai;

	cand_path[0] = '\0';
	memset(&ctx, 0, sizeof(ctx));

	for (ai = 1; ai < argc; ai++) {
		const char *a = argv[ai];

		if (!strcmp(a, "--input") && ai + 1 < argc) {
			args.input = argv[++ai];
		} else if (!strcmp(a, "--output") && ai + 1 < argc) {
			args.output = argv[++ai];
		} else if (!strcmp(a, "--oracle") && ai + 1 < argc) {
			args.oracle = argv[++ai];
		} else if (!strcmp(a, "--max-calls") && ai + 1 < argc) {
			args.max_calls = strtoul(argv[++ai], NULL, 10);
		} else if (!strcmp(a, "--timeout-ms") && ai + 1 < argc) {
			args.timeout_ms = strtoul(argv[++ai], NULL, 10);
		} else {
			usage(argv[0]);
			return EXIT_USAGE;
		}
	}
	if (args.input == NULL || args.output == NULL ||
	    args.oracle == NULL || args.max_calls == 0 ||
	    args.timeout_ms == 0 || args.max_calls > UINT_MAX ||
	    args.timeout_ms > UINT_MAX) {
		usage(argv[0]);
		return EXIT_USAGE;
	}

	/* Any pre-existing result is cleared before anything else. */
	unlink(args.output);
	{
		char json_path[PATH_MAX];

		if (snprintf(json_path, sizeof json_path, "%s.json",
			     args.output) < (int)sizeof json_path)
			unlink(json_path);
	}

	/* Read the input stream. */
	inf = fopen(args.input, "rb");
	if (inf == NULL) {
		fprintf(stderr, "cannot open input: %s\n", args.input);
		return EXIT_USAGE;
	}
	input_data = malloc(MAX_STREAM_BYTES + 1);
	if (input_data == NULL)
		goto out_infra;
	input_len = fread(input_data, 1, MAX_STREAM_BYTES + 1, inf);
	if (ferror(inf)) {
		fclose(inf);
		goto out_infra;
	}
	fclose(inf);
	if (input_len == 0 || input_len > MAX_STREAM_BYTES) {
		fprintf(stderr, "input empty or larger than %zu bytes\n",
			MAX_STREAM_BYTES);
		rc = EXIT_USAGE;
		goto out;
	}

	/* Trace the one complete raw stream through the production decoder. */
	decomp = libdeflate_alloc_decompressor();
	plaintext = malloc(MAX_STREAM_BYTES + 1);
	tokens = malloc((MAX_STREAM_BYTES + 1) * sizeof(tokens[0]));
	if (decomp == NULL || plaintext == NULL || tokens == NULL)
		goto out_infra;
	{
		enum libdeflate_result tr =
			libdeflate_deflate_trace(decomp, input_data, input_len,
						 plaintext, MAX_STREAM_BYTES,
						 tokens, MAX_STREAM_BYTES,
						 &ntokens, &actual_in,
						 &plaintext_len);
		if (tr != LIBDEFLATE_SUCCESS) {
			fprintf(stderr,
				"input is not a valid complete DEFLATE "
				"stream (result=%d)\n", tr);
			rc = EXIT_USAGE;
			goto out;
		}
	}
	if (actual_in != input_len) {
		fprintf(stderr,
			"input contains trailing bytes after the single "
			"DEFLATE stream\n");
		rc = EXIT_USAGE;
		goto out;
	}
	if (plaintext_len > MAX_STREAM_BYTES || ntokens > MAX_STREAM_BYTES) {
		fprintf(stderr, "plaintext larger than %zu bytes\n",
			MAX_STREAM_BYTES);
		rc = EXIT_USAGE;
		goto out;
	}

	/* Canonical re-encoding as one final fixed-Huffman block. */
	if (encode_fixed_block(tokens, ntokens, &canonical))
		goto out_infra;

	/* Persistent candidate file, reused for every oracle invocation. */
	if (snprintf(cand_path, sizeof cand_path, "%s.candXXXXXX",
		     args.output) >= (int)sizeof cand_path)
		goto out_infra;
	cand_fd = mkstemp(cand_path);
	if (cand_fd < 0)
		goto out_infra;

	oc.path = args.oracle;
	oc.timeout_ms = (unsigned)args.timeout_ms;
	oc.max_calls = (unsigned)args.max_calls;
	oc.calls = 0;

	{
		enum oracle_verdict v;

		/* Probe 1: the original stream must be kept. */
		if (rewrite_candidate_file(cand_fd, input_data, input_len))
			goto out_infra;
		v = oracle_run(&oc, cand_path);
		if (v == ORACLE_NO_BUDGET) {
			rc = EXIT_BUDGET;
			goto out;
		}
		if (v == ORACLE_INFRA_ERROR)
			goto out_infra;
		if (v == ORACLE_REJECT) {
			rc = EXIT_INITIAL_REJECTED;
			goto out;
		}

		/* The original is the first confirmed artifact. */
		confirmed_data = malloc(input_len ? input_len : 1);
		if (confirmed_data == NULL)
			goto out_infra;
		memcpy(confirmed_data, input_data, input_len);
		confirmed_len = input_len;
		confirmed_plain = plaintext_len;
		confirmed_ntokens = ntokens;

		/* Probe 2: the canonical re-encoding must be kept. */
		if (rewrite_candidate_file(cand_fd, canonical.data,
					   canonical.len))
			goto out_infra;
		v = oracle_run(&oc, cand_path);
		if (v == ORACLE_NO_BUDGET) {
			rc = EXIT_BUDGET;
			goto out_publish;
		}
		if (v == ORACLE_INFRA_ERROR)
			goto out_infra;
		if (v == ORACLE_REJECT) {
			/* Keep the original file; note canonical rejection. */
			if (publish_bytes(args.output, confirmed_data,
					  confirmed_len) ||
			    publish_report(args.output,
					   "canonical-rejected", oc.calls,
					   input_len, confirmed_len,
					   confirmed_plain,
					   confirmed_ntokens))
				goto out_infra;
			rc = EXIT_CANONICAL_REJECTED;
			goto out;
		}

		/* Canonical form is confirmed and becomes the baseline. */
		{
			byte *p = realloc(confirmed_data,
					  canonical.len ? canonical.len : 1);
			if (p == NULL)
				goto out_infra;
			confirmed_data = p;
			memcpy(confirmed_data, canonical.data, canonical.len);
			confirmed_len = canonical.len;
		}

		/* Reduction state. */
		kept = calloc(ntokens, sizeof(kept[0]));
		removed = malloc(ntokens * sizeof(removed[0]));
		cand_tokens = malloc(ntokens * sizeof(cand_tokens[0]));
		cand_plain = malloc(MAX_STREAM_BYTES + 1);
		compact_pos = malloc((plaintext_len ? plaintext_len : 1) *
				     sizeof(compact_pos[0]));
		covered = malloc(plaintext_len ? plaintext_len : 1);
		if (kept == NULL || removed == NULL || cand_tokens == NULL ||
		    cand_plain == NULL || compact_pos == NULL ||
		    covered == NULL)
			goto out_infra;
		for (ai = 0; ai < (int)ntokens; ai++)
			kept[ai] = true;
		ctx.tokens = tokens;
		ctx.ntokens = ntokens;
		ctx.plaintext = plaintext;
		ctx.plaintext_len = plaintext_len;
		ctx.kept = kept;
		ctx.compact_pos = compact_pos;
		ctx.covered = covered;
		ctx.decomp = decomp;

		rc = EXIT_COMPLETE;
		for (;;) {
			bool progressed = false;
			size_t i;

			for (i = 0; i < ntokens; i++) {
				size_t cand_nt = 0, cand_plain_len = 0;
				struct growable encoded = { NULL, 0, 0 };

				if (!kept[i])
					continue;
				if (compute_closure(&ctx, i, removed))
					goto out_infra;
				if (build_candidate(&ctx, removed, cand_tokens,
						    &cand_nt, cand_plain,
						    &cand_plain_len))
					goto out_infra;
				if (encode_fixed_block(cand_tokens, cand_nt,
						       &encoded))
					goto out_infra;
				if (verify_candidate(decomp, encoded.data,
						     encoded.len, cand_plain,
						     cand_plain_len)) {
					free(encoded.data);
					goto out_infra;
				}
				if (rewrite_candidate_file(cand_fd,
							   encoded.data,
							   encoded.len)) {
					free(encoded.data);
					goto out_infra;
				}
				v = oracle_run(&oc, cand_path);
				if (v == ORACLE_NO_BUDGET) {
					free(encoded.data);
					rc = EXIT_BUDGET;
					goto out_publish;
				}
				if (v == ORACLE_INFRA_ERROR) {
					free(encoded.data);
					goto out_infra;
				}
				if (v == ORACLE_KEEP) {
					size_t k;

					for (k = 0; k < ntokens; k++)
						kept[k] = kept[k] &&
							  !removed[k];
					free(confirmed_data);
					confirmed_data = encoded.data;
					confirmed_len = encoded.len;
					confirmed_plain = cand_plain_len;
					confirmed_ntokens = cand_nt;
					progressed = true;
					break;	/* rescan from first token */
				}
				free(encoded.data);
			}
			if (!progressed)
				break;
		}

		if (publish_bytes(args.output, confirmed_data,
				  confirmed_len) ||
		    publish_report(args.output, "complete", oc.calls,
				   input_len, confirmed_len, confirmed_plain,
				   confirmed_ntokens))
			goto out_infra;
		goto out;

	out_publish:
		/* Budget stop: publish the last confirmed artifact. */
		if (confirmed_data != NULL &&
		    (publish_bytes(args.output, confirmed_data,
				   confirmed_len) ||
		     publish_report(args.output, "budget-exhausted", oc.calls,
				    input_len, confirmed_len, confirmed_plain,
				    confirmed_ntokens)))
			goto out_infra;
		goto out;
	}

out_infra:
	rc = EXIT_INFRA;
	/*
	 * An infrastructure failure still publishes the last confirmed
	 * artifact, reported honestly as an interruption rather than complete.
	 * If nothing has been confirmed yet, no result is published.
	 */
	if (confirmed_data != NULL) {
		if (publish_bytes(args.output, confirmed_data,
				  confirmed_len) ||
		    publish_report(args.output, "infrastructure-error",
				   oc.calls, input_len, confirmed_len,
				   confirmed_plain, confirmed_ntokens))
			rc = EXIT_INFRA;
	}
out:
	if (cand_fd >= 0) {
		if (cand_path[0])
			unlink(cand_path);
		close(cand_fd);
	}
	free(covered);
	free(compact_pos);
	free(cand_plain);
	free(cand_tokens);
	free(removed);
	free(kept);
	free(confirmed_data);
	free(canonical.data);
	free(tokens);
	free(plaintext);
	free(input_data);
	if (decomp != NULL)
		libdeflate_free_decompressor(decomp);
	return rc;
}
