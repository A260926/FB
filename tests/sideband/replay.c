/*
 * Replays a recorded upload-pack conversation (ref advertisement,
 * NAK, then a side-band-64k multiplexed pack stream) through the
 * smart transport and renders the remote's progress messages the
 * same way `git2 clone` does.
 *
 *   replay <capture> fetch <chunking>   fetch through the transport
 *   replay <capture> single             render the whole progress
 *                                       stream in a single call
 *
 * <chunking> is how the fake network hands bytes to the transport:
 *   whole        as much as the transport asks for
 *   fixed:N      N bytes per read
 *   rand:A-B:S   random read sizes in [A,B], seeded with S
 *
 * Rendered progress goes to stdout; a summary line goes to stderr.
 */

#include <git2.h>
#include <git2/sys/alloc.h>
#include <git2/sys/transport.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "progress.h"

/* --- heap accounting ---------------------------------------------- */

#define HDR 16

static size_t live_bytes, peak_bytes;

static void *count_malloc(size_t n, const char *file, int line)
{
	unsigned char *p = malloc(n + HDR);
	(void)file; (void)line;
	if (!p)
		return NULL;
	memcpy(p, &n, sizeof(n));
	live_bytes += n;
	if (live_bytes > peak_bytes)
		peak_bytes = live_bytes;
	return p + HDR;
}

static void count_free(void *ptr)
{
	unsigned char *p;
	size_t n;

	if (!ptr)
		return;
	p = (unsigned char *)ptr - HDR;
	memcpy(&n, p, sizeof(n));
	live_bytes -= n;
	free(p);
}

static void *count_realloc(void *ptr, size_t n, const char *file, int line)
{
	unsigned char *p, *np;
	size_t old;

	(void)file; (void)line;
	if (!ptr)
		return count_malloc(n, file, line);
	p = (unsigned char *)ptr - HDR;
	memcpy(&old, p, sizeof(old));
	np = realloc(p, n + HDR);
	if (!np)
		return NULL;
	memcpy(np, &n, sizeof(n));
	live_bytes = live_bytes - old + n;
	if (live_bytes > peak_bytes)
		peak_bytes = live_bytes;
	return np + HDR;
}

/* --- capture ------------------------------------------------------ */

static unsigned char *cap;
static size_t cap_len;

static void load_capture(const char *path)
{
	FILE *f = fopen(path, "rb");
	long n;

	if (!f || fseek(f, 0, SEEK_END) < 0 || (n = ftell(f)) < 0) {
		fprintf(stderr, "cannot read %s\n", path);
		exit(2);
	}
	rewind(f);
	cap = malloc((size_t)n);
	cap_len = (size_t)n;
	if (fread(cap, 1, cap_len, f) != cap_len) {
		fprintf(stderr, "short read %s\n", path);
		exit(2);
	}
	fclose(f);
}

static size_t hexlen(const unsigned char *p)
{
	char tmp[5];
	memcpy(tmp, p, 4);
	tmp[4] = 0;
	return (size_t)strtoul(tmp, NULL, 16);
}

/* Collects the band-2 payload of the capture, in order. */
static char *band2(size_t *out_len)
{
	size_t pos = 0, len = 0, flushes = 0;
	char *out = malloc(cap_len);

	while (pos + 4 <= cap_len) {
		size_t n = hexlen(cap + pos);
		if (n == 0) {
			pos += 4;
			if (++flushes == 2)
				break;
			continue;
		}
		if (flushes == 1 && n > 5 && cap[pos + 4] == 2) {
			memcpy(out + len, cap + pos + 5, n - 5);
			len += n - 5;
		}
		pos += n;
	}
	*out_len = len;
	return out;
}

/* --- fake network ------------------------------------------------- */

static size_t cap_pos;
static enum { CHUNK_WHOLE, CHUNK_FIXED, CHUNK_RAND } chunk_mode;
static size_t chunk_a, chunk_b;
static unsigned long long rng;

static size_t next_chunk(void)
{
	if (chunk_mode == CHUNK_FIXED)
		return chunk_a;
	if (chunk_mode == CHUNK_RAND) {
		rng = rng * 6364136223846793005ULL + 1442695040888963407ULL;
		return chunk_a + (size_t)((rng >> 33) % (chunk_b - chunk_a + 1));
	}
	return (size_t)-1;
}

typedef struct {
	git_smart_subtransport_stream parent;
} replay_stream;

typedef struct {
	git_smart_subtransport parent;
	replay_stream *stream;
} replay_subtransport;

static int stream_read(git_smart_subtransport_stream *s, char *buf, size_t size, size_t *got)
{
	size_t n = next_chunk();
	(void)s;
	if (n > size)
		n = size;
	if (n > cap_len - cap_pos)
		n = cap_len - cap_pos;
	memcpy(buf, cap + cap_pos, n);
	cap_pos += n;
	*got = n;
	return 0;
}

static int stream_write(git_smart_subtransport_stream *s, const char *buf, size_t len)
{
	(void)s; (void)buf; (void)len;
	return 0;
}

static void stream_free(git_smart_subtransport_stream *s)
{
	(void)s;
}

static int sub_action(git_smart_subtransport_stream **out, git_smart_subtransport *t,
	const char *url, git_smart_service_t action)
{
	replay_subtransport *rt = (replay_subtransport *)t;
	(void)url;

	if (action != GIT_SERVICE_UPLOADPACK_LS && action != GIT_SERVICE_UPLOADPACK)
		return -1;
	if (!rt->stream) {
		rt->stream = calloc(1, sizeof(replay_stream));
		rt->stream->parent.subtransport = t;
		rt->stream->parent.read = stream_read;
		rt->stream->parent.write = stream_write;
		rt->stream->parent.free = stream_free;
	}
	*out = &rt->stream->parent;
	return 0;
}

static int sub_close(git_smart_subtransport *t)
{
	(void)t;
	return 0;
}

static void sub_free(git_smart_subtransport *t)
{
	replay_subtransport *rt = (replay_subtransport *)t;
	free(rt->stream);
	free(rt);
}

static int sub_new(git_smart_subtransport **out, git_transport *owner, void *param)
{
	replay_subtransport *rt = calloc(1, sizeof(*rt));
	(void)owner; (void)param;
	rt->parent.action = sub_action;
	rt->parent.close = sub_close;
	rt->parent.free = sub_free;
	*out = &rt->parent;
	return 0;
}

static git_smart_subtransport_definition replay_def = { sub_new, 0, NULL };

static int transport_cb(git_transport **out, git_remote *owner, void *param)
{
	(void)param;
	return git_transport_smart(out, owner, &replay_def);
}

/* --- main --------------------------------------------------------- */

static int parse_chunking(const char *spec)
{
	unsigned long a, b, s;

	if (!strcmp(spec, "whole")) {
		chunk_mode = CHUNK_WHOLE;
		return 0;
	}
	if (sscanf(spec, "fixed:%lu", &a) == 1 && a > 0) {
		chunk_mode = CHUNK_FIXED;
		chunk_a = a;
		return 0;
	}
	if (sscanf(spec, "rand:%lu-%lu:%lu", &a, &b, &s) == 3 && a > 0 && b >= a) {
		chunk_mode = CHUNK_RAND;
		chunk_a = a;
		chunk_b = b;
		rng = s;
		return 0;
	}
	return -1;
}

int main(int argc, char **argv)
{
	git_allocator alloc = { count_malloc, count_realloc, count_free };
	cli_progress progress = CLI_PROGRESS_INIT;
	git_fetch_options opts = GIT_FETCH_OPTIONS_INIT;
	git_repository *repo = NULL;
	git_remote *remote = NULL;
	git_oid oid;
	char tmpl[4096], oidstr[GIT_OID_SHA1_HEXSIZE + 1] = { 0 };
	const char *tmpdir = getenv("TMPDIR");
	int error;

	if (argc < 3) {
		fprintf(stderr, "usage: %s <capture> fetch <chunking> | single\n", argv[0]);
		return 2;
	}

	load_capture(argv[1]);
	git_libgit2_opts(GIT_OPT_SET_ALLOCATOR, &alloc);
	git_libgit2_init();

	if (!strcmp(argv[2], "single")) {
		size_t len;
		char *text = band2(&len);
		error = cli_progress_fetch_sideband(text, (int)len, &progress);
		cli_progress_finish(&progress);
		fflush(stdout);
		cli_progress_dispose(&progress);
		fprintf(stderr, "single: error=%d band2_bytes=%zu\n", error, len);
		return error ? 1 : 0;
	}

	if (strcmp(argv[2], "fetch") || argc < 4 || parse_chunking(argv[3]) < 0) {
		fprintf(stderr, "bad arguments\n");
		return 2;
	}

	snprintf(tmpl, sizeof(tmpl), "%s/sbreplay.XXXXXX", tmpdir && *tmpdir ? tmpdir : "/tmp");
	if (!mkdtemp(tmpl)) {
		perror("mkdtemp");
		return 2;
	}

	git_transport_register("replay", transport_cb, NULL);

	if ((error = git_repository_init(&repo, tmpl, 1)) < 0 ||
	    (error = git_remote_create(&remote, repo, "origin", "replay://origin/repo")) < 0)
		goto done;

	opts.callbacks.sideband_progress = cli_progress_fetch_sideband;
	opts.callbacks.payload = &progress;

	peak_bytes = live_bytes;

	error = git_remote_fetch(remote, NULL, &opts, NULL);
	cli_progress_finish(&progress);
	fflush(stdout);

	if (!error && git_reference_name_to_id(&oid, repo, "refs/remotes/origin/main") == 0)
		git_oid_tostr(oidstr, sizeof(oidstr), &oid);

done:
	fprintf(stderr, "fetch: error=%d%s%s ref=%s peak_heap=%zu\n", error,
		error ? " msg=" : "", error && git_error_last() ? git_error_last()->message : "",
		oidstr[0] ? oidstr : "-", peak_bytes);

	cli_progress_dispose(&progress);
	git_remote_free(remote);
	git_repository_free(repo);
	git_libgit2_shutdown();

	{
		char cmd[4200];
		snprintf(cmd, sizeof(cmd), "rm -rf '%s'", tmpl);
		if (system(cmd) != 0)
			fprintf(stderr, "cleanup failed: %s\n", tmpl);
	}

	return error ? 1 : 0;
}
