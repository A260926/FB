/*
 * reduce_target.c - task test suite for the tracing DEFLATE reducer
 *
 * Three groups are registered:
 *
 *   trace      - production libdeflate_deflate_trace behavior across stored,
 *                fixed and dynamic Huffman blocks, mixed blocks, capacity
 *                handling and equivalence with the plain decompressor.
 *
 *   dependency - token deletion closures, length>distance self-overlap,
 *                cross-token/cross-block source intervals, distance rewrite
 *                after gap deletion and cascades.  An independent small
 *                brute-force reference recomputes the closures, validity and
 *                the final local minimum from the stated dependency rule.
 *
 *   oracle     - end-to-end reducer runs covering keep/reject, the exact call
 *                budget, signals, timeouts, abnormal exits, startup failure,
 *                and recovery on the next invocation.
 *
 * Every case returns 0 and performs at least one TASK_CHECK.
 */

#include "task_support/check.h"
#include "task_support/periodic_predicate.h"
#include "libdeflate.h"

#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_BYTES	((size_t)1 << 16)
#define SMALL		256

/* ========================================================================== */
/*                              Small helpers                                 */
/* ========================================================================== */

static int
write_whole(const char *path, const void *data, size_t len)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	const unsigned char *p = data;

	if (fd < 0)
		return -1;
	while (len > 0) {
		ssize_t n = write(fd, p, len);

		if (n < 0) {
			close(fd);
			return -1;
		}
		p += n;
		len -= (size_t)n;
	}
	close(fd);
	return 0;
}

static int
read_whole(const char *path, unsigned char *buf, size_t cap, size_t *n_out)
{
	int fd = open(path, O_RDONLY);
	size_t n = 0;

	if (fd < 0)
		return -1;
	for (;;) {
		ssize_t r = read(fd, buf + n, cap - n);

		if (r < 0) {
			close(fd);
			return -1;
		}
		if (r == 0)
			break;
		n += (size_t)r;
		if (n >= cap) {
			close(fd);
			return -1;
		}
	}
	close(fd);
	*n_out = n;
	return 0;
}

static int
file_present(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0;
}

/* fork/exec a program with an explicit argv, no shell. */
static int
run_argv(char *const argv[])
{
	pid_t pid = fork();
	int status;

	if (pid < 0)
		return -100;
	if (pid == 0) {
		int devnull = open("/dev/null", O_RDWR);

		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDOUT_FILENO);
			dup2(devnull, STDERR_FILENO);
			if (devnull > STDERR_FILENO)
				close(devnull);
		}
		execvp(argv[0], argv);
		_exit(127);
	}
	if (waitpid(pid, &status, 0) < 0)
		return -100;
	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	return -100;
}

/* Compile a one-off C source into $TMPDIR and return its executable path. */
static int
compile_helper(const char *tag, const char *src, char *path, size_t cap)
{
	char srcpath[512];
	const char *tmp = getenv("TMPDIR");
	pid_t pid;
	int status;

	if (tmp == NULL || tmp[0] == '\0')
		tmp = "/tmp";
	if (snprintf(path, cap, "%s/reduce_%s_%d", tmp, tag,
		     (int)getpid()) >= (int)cap)
		return -1;
	if (snprintf(srcpath, sizeof srcpath, "%s.c", path) >=
	    (int)sizeof srcpath)
		return -1;
	if (write_whole(srcpath, src, strlen(src)))
		return -1;
	pid = fork();
	if (pid < 0)
		return -1;
	if (pid == 0) {
		char *argv[] = {
			"cc", "-std=c11", "-I", ".", (char *)srcpath,
			".task-build/libdeflate.a", "-o", (char *)path, NULL,
		};
		int devnull = open("/dev/null", O_RDWR);

		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDOUT_FILENO);
			dup2(devnull, STDERR_FILENO);
		}
		execvp("cc", argv);
		_exit(127);
	}
	if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) ||
	    WEXITSTATUS(status) != 0)
		return -1;
	unlink(srcpath);
	return 0;
}

static void
tmp_path(const char *tag, char *buf, size_t cap)
{
	const char *tmp = getenv("TMPDIR");

	if (tmp == NULL || tmp[0] == '\0')
		tmp = "/tmp";
	snprintf(buf, cap, "%s/reduce_%s_%d", tmp, tag, (int)getpid());
}

/* Trace a buffer using generously sized outputs. */
static int
do_trace(const unsigned char *in, size_t in_n, unsigned char *out,
	 struct libdeflate_token *tok, size_t cap, size_t *nt, size_t *no)
{
	size_t used = 0, nout = 0, ntok = 0;
	struct libdeflate_decompressor *d = libdeflate_alloc_decompressor();
	enum libdeflate_result r;

	if (d == NULL)
		return -1;
	r = libdeflate_deflate_trace(d, in, in_n, out, cap, tok, cap,
				     &ntok, &used, &nout);
	libdeflate_free_decompressor(d);
	if (r != LIBDEFLATE_SUCCESS || used != in_n)
		return -1;
	*nt = ntok;
	*no = nout;
	return 0;
}

/* Full periodic oracle, compiled on demand into $TMPDIR. */
static const char periodic_oracle_src[] =
	"#include \"libdeflate.h\"\n"
	"#include \"task_support/periodic_predicate.h\"\n"
	"#include <stdio.h>\n"
	"#include <stdlib.h>\n"
	"int main(int argc,char**argv){\n"
	"  if(argc!=2)return 2;\n"
	"  size_t cap=1<<16;\n"
	"  unsigned char*in=malloc(cap),*out=malloc(cap);\n"
	"  struct libdeflate_token*tk=malloc(cap*sizeof(*tk));\n"
	"  struct periodic_match*pm=malloc(cap*sizeof(*pm));\n"
	"  if(!in||!out||!tk||!pm)return 2;\n"
	"  FILE*f=fopen(argv[1],\"rb\"); if(!f)return 2;\n"
	"  size_t n=fread(in,1,cap,f); fclose(f);\n"
	"  if(n==0||n>=cap)return 2;\n"
	"  size_t nt=0,u=0,o=0;\n"
	"  struct libdeflate_decompressor*d=libdeflate_alloc_decompressor();\n"
	"  if(libdeflate_deflate_trace(d,in,n,out,cap,tk,cap,&nt,&u,&o))return 2;\n"
	"  if(u!=n)return 2;\n"
	"  size_t m=0,i;\n"
	"  for(i=0;i<nt;i++) if(tk[i].distance){\n"
	"    pm[m].out_offset=tk[i].out_offset;pm[m].length=tk[i].length;\n"
	"    pm[m].distance=tk[i].distance;m++;}\n"
	"  int r=periodic_keep(out,o,pm,m)?0:1;\n"
	"  free(pm);free(tk);free(out);free(in);return r;}\n";

static int
get_periodic_oracle(char *buf, size_t cap)
{
	static char cached[512];
	static int done;
	struct stat st;

	/* Recompile if a previous case cleaned the cached binary up. */
	if (!done || stat(cached, &st) != 0) {
		if (compile_helper("periodic", periodic_oracle_src, cached,
				   sizeof cached))
			return -1;
		done = 1;
	}
	if (strlen(cached) >= cap)
		return -1;
	strcpy(buf, cached);
	return 0;
}

/* ========================================================================== */
/*                Fixed-Huffman / stored stream encoders (test-local)         */
/* ========================================================================== */

struct enc_buf {
	unsigned char *data;
	size_t len, cap;
};

struct bitw {
	struct enc_buf buf;
	unsigned acc;
	unsigned nbits;
};

static int
eb_reserve(struct enc_buf *b, size_t extra)
{
	if (b->len + extra <= b->cap)
		return 0;
	size_t cap = b->cap ? b->cap : 64;

	while (cap < b->len + extra)
		cap *= 2;
	unsigned char *p = realloc(b->data, cap);

	if (p == NULL)
		return -1;
	b->data = p;
	b->cap = cap;
	return 0;
}

static int
bw_put(struct bitw *w, unsigned value, unsigned nbits)
{
	while (nbits > 0) {
		unsigned take = 32 - w->nbits;
		unsigned v;

		if (take > nbits)
			take = nbits;
		v = value & ((1U << take) - 1U);
		w->acc |= v << w->nbits;
		w->nbits += take;
		value >>= take;
		nbits -= take;
		while (w->nbits >= 8) {
			if (eb_reserve(&w->buf, 1))
				return -1;
			w->buf.data[w->buf.len++] =
				(unsigned char)(w->acc);
			w->acc >>= 8;
			w->nbits -= 8;
		}
	}
	return 0;
}

static int
bw_code(struct bitw *w, unsigned code, unsigned nbits)
{
	unsigned rev = 0;
	unsigned i;

	for (i = 0; i < nbits; i++)
		rev |= ((code >> i) & 1U) << (nbits - 1 - i);
	return bw_put(w, rev, nbits);
}

static const unsigned t_len_base[29] = {
	3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
	35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
};
static const unsigned t_len_extra[29] = {
	0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
	3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
};
static const unsigned t_off_base[30] = {
	1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
	257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193,
	12289, 16385, 24577,
};
static const unsigned t_off_extra[30] = {
	0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
	7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
};

static void
fixed_sym(unsigned sym, unsigned *code, unsigned *nbits)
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
put_litlen(struct bitw *w, unsigned sym)
{
	unsigned code, nbits;

	fixed_sym(sym, &code, &nbits);
	return bw_code(w, code, nbits);
}

static int
put_match(struct bitw *w, unsigned length, unsigned distance)
{
	unsigned i;

	for (i = 0; i < 29; i++) {
		if (length >= t_len_base[i] &&
		    length <= t_len_base[i] +
				      ((1U << t_len_extra[i]) - 1))
			break;
	}
	if (i == 29)
		return -1;
	if (put_litlen(w, 257 + i))
		return -1;
	if (t_len_extra[i] &&
	    bw_put(w, length - t_len_base[i], t_len_extra[i]))
		return -1;
	for (i = 0; i < 30; i++) {
		if (distance >= t_off_base[i] &&
		    distance <= t_off_base[i] +
				      ((1U << t_off_extra[i]) - 1))
			break;
	}
	if (i == 30)
		return -1;
	if (bw_code(w, i, 5))
		return -1;
	if (t_off_extra[i] &&
	    bw_put(w, distance - t_off_base[i], t_off_extra[i]))
		return -1;
	return 0;
}

/* Encode tokens as one fixed-Huffman block. */
static int
encode_fixed(const struct libdeflate_token *tok, size_t n, int bfinal,
	     struct enc_buf *out)
{
	struct bitw w;
	size_t i;

	memset(&w, 0, sizeof(w));
	if (bw_put(&w, bfinal ? 1 : 0, 1) || bw_put(&w, 1, 2))
		goto fail;
	for (i = 0; i < n; i++) {
		if (tok[i].distance == 0) {
			if (put_litlen(&w, tok[i].literal))
				goto fail;
		} else if (put_match(&w, tok[i].length,
				     tok[i].distance)) {
			goto fail;
		}
	}
	if (put_litlen(&w, 256))
		goto fail;
	if (w.nbits && bw_put(&w, 0, 8 - w.nbits))
		goto fail;
	*out = w.buf;
	return 0;
fail:
	free(w.buf.data);
	return -1;
}

/* Append a stored (uncompressed) block. */
static int
append_stored(struct enc_buf *out, int bfinal, const unsigned char *data,
	      size_t len)
{
	if (len > 65535)
		return -1;
	if (eb_reserve(out, 5 + len))
		return -1;
	out->data[out->len++] = (unsigned char)(bfinal ? 1 : 0);
	out->data[out->len++] = (unsigned char)(len & 0xFF);
	out->data[out->len++] = (unsigned char)((len >> 8) & 0xFF);
	out->data[out->len++] = (unsigned char)(~len & 0xFF);
	out->data[out->len++] = (unsigned char)((~len >> 8) & 0xFF);
	memcpy(out->data + out->len, data, len);
	out->len += len;
	return 0;
}

/* ========================================================================== */
/*        Independent brute-force reference for the dependency rule          */
/* ========================================================================== */

struct rt {
	size_t off;
	unsigned len;
	unsigned dist;	/* 0 for literals */
};

struct cmatch {
	size_t off;
	unsigned len, dist;
};

/* Fixed-point closure over marked original output bytes. */
static void
ref_closure(const struct rt *t, size_t n, size_t root, bool *removed,
	    bool *marked, size_t nbytes)
{
	size_t i;

	memset(removed, 0, n * sizeof(removed[0]));
	memset(marked, 0, nbytes);
	removed[root] = true;
	for (i = t[root].off; i < t[root].off + t[root].len; i++)
		marked[i] = true;
	for (;;) {
		bool changed = false;

		for (i = 0; i < n; i++) {
			size_t lo, hi, dl, k;

			if (removed[i] || t[i].dist == 0)
				continue;
			dl = t[i].len < t[i].dist ? t[i].len : t[i].dist;
			lo = t[i].off - t[i].dist;
			hi = lo + dl;
			for (k = lo; k < hi; k++) {
				if (!marked[k])
					continue;
				removed[i] = true;
				changed = true;
				for (k = t[i].off;
				     k < t[i].off + t[i].len; k++)
					marked[k] = true;
				break;
			}
		}
		if (!changed)
			return;
	}
}

/* Every kept match must read only bytes owned by kept tokens. */
static bool
ref_valid(const struct rt *t, size_t n, const bool *kept, size_t nbytes,
	  bool *owned)
{
	size_t i, k;

	memset(owned, 0, nbytes);
	for (i = 0; i < n; i++) {
		if (!kept[i])
			continue;
		for (k = t[i].off; k < t[i].off + t[i].len; k++)
			owned[k] = true;
	}
	for (i = 0; i < n; i++) {
		if (!kept[i] || t[i].dist == 0)
			continue;
		for (k = t[i].off - t[i].dist; k < t[i].off; k++) {
			if (!owned[k])
				return false;
		}
	}
	return true;
}

/*
 * Compact a kept set: build the concatenated plaintext and the match list in
 * the new compacted coordinates (lengths unchanged, distances recomputed).
 * Returns the compacted plaintext length.
 */
static size_t
ref_compact(const struct rt *t, size_t n, const bool *kept,
	    const unsigned char *orig, size_t nbytes, unsigned char *plain,
	    size_t *compact_idx, struct cmatch *cm, size_t cmcap,
	    size_t *ncm)
{
	size_t np = 0, i, q, m = 0;

	memset(compact_idx, 0, nbytes * sizeof(compact_idx[0]));
	for (i = 0; i < n; i++) {
		if (!kept[i])
			continue;
		for (q = t[i].off; q < t[i].off + t[i].len; q++) {
			compact_idx[q] = np;
			plain[np++] = orig[q];
		}
	}
	for (i = 0; i < n; i++) {
		size_t new_off, new_dist;

		if (!kept[i] || t[i].dist == 0)
			continue;
		new_off = compact_idx[t[i].off];
		new_dist = new_off - compact_idx[t[i].off - t[i].dist];
		if (m >= cmcap || new_dist < 1 || new_dist > 32768) {
			*ncm = m;
			return np;
		}
		cm[m].off = new_off;
		cm[m].len = t[i].len;
		cm[m].dist = (unsigned)new_dist;
		m++;
	}
	*ncm = m;
	return np;
}

static bool
ref_periodic_compact(size_t nplain, const unsigned char *plain,
		     const struct cmatch *cm, size_t ncm,
		     struct periodic_match *pm)
{
	size_t i;

	for (i = 0; i < ncm; i++) {
		pm[i].out_offset = cm[i].off;
		pm[i].length = cm[i].len;
		pm[i].distance = cm[i].dist;
	}
	return periodic_keep(plain, nplain, pm, ncm) != 0;
}

/* Greedy scan under the periodic predicate, using the reference rule. */
static void
ref_greedy_periodic(const struct rt *t, size_t n, bool *kept,
		    const unsigned char *orig, size_t nbytes,
		    unsigned char *plain_a, unsigned char *plain_b,
		    size_t *compact_idx, bool *removed, bool *marked,
		    bool *owned, struct cmatch *cm,
		    struct periodic_match *pm)
{
	for (;;) {
		bool progressed = false;
		size_t i;

		for (i = 0; i < n; i++) {
			bool trial[SMALL];
			size_t k, np, ncm = 0;

			if (!kept[i])
				continue;
			ref_closure(t, n, i, removed, marked, nbytes);
			for (k = 0; k < n; k++)
				trial[k] = kept[k] && !removed[k];
			if (!ref_valid(t, n, trial, nbytes, owned))
				continue;
			np = ref_compact(t, n, trial, orig, nbytes, plain_a,
					 compact_idx, cm, SMALL, &ncm);
			if (!ref_periodic_compact(np, plain_a, cm, ncm, pm))
				continue;
			(void)plain_b;
			for (k = 0; k < n; k++)
				kept[k] = trial[k];
			progressed = true;
			break;
		}
		if (!progressed)
			return;
	}
}

static void
to_ref(const struct libdeflate_token *tok, size_t n, struct rt *rt)
{
	size_t i;

	for (i = 0; i < n; i++) {
		rt[i].off = tok[i].out_offset;
		rt[i].len = tok[i].length;
		rt[i].dist = tok[i].distance;
	}
}

/* ========================================================================== */
/*                           Seed streams in $TMPDIR                          */
/* ========================================================================== */

struct seeds {
	char fixed[512];
	char dynamic[512];
	char mixed[512];
};

static int
build_seeds(struct seeds *s)
{
	struct libdeflate_compressor *c = libdeflate_alloc_compressor(6);
	struct libdeflate_token fixed_tok[4];
	struct enc_buf fb = { NULL, 0, 0 }, mb = { NULL, 0, 0 };
	unsigned char raw[512], packed[1024];
	size_t npack, i;
	int ok = 0;

	if (c == NULL)
		return -1;
	tmp_path("seed_fixed", s->fixed, sizeof s->fixed);
	tmp_path("seed_dynamic", s->dynamic, sizeof s->dynamic);
	tmp_path("seed_mixed", s->mixed, sizeof s->mixed);

	fixed_tok[0] = (struct libdeflate_token){ 0, 1, 0, 'A' };
	fixed_tok[1] = (struct libdeflate_token){ 1, 1, 0, 'B' };
	fixed_tok[2] = (struct libdeflate_token){ 2, 1, 0, 'C' };
	fixed_tok[3] = (struct libdeflate_token){ 3, 6, 3, 0 };
	if (encode_fixed(fixed_tok, 4, 1, &fb) == 0 &&
	    write_whole(s->fixed, fb.data, fb.len) == 0)
		ok++;
	free(fb.data);

	for (i = 0; i < sizeof raw; i++)
		raw[i] = (unsigned char)((i * 73 + (i >> 3)) & 0xFF);
	npack = libdeflate_deflate_compress(c, raw, sizeof raw, packed,
					    sizeof packed);
	if (npack && ((packed[0] >> 1) & 3) == 2 &&
	    write_whole(s->dynamic, packed, npack) == 0)
		ok++;

	{
		static const unsigned char pre[4] = { 'w', 'x', 'y', 'z' };
		struct libdeflate_token tail[2];
		struct enc_buf tb = { NULL, 0, 0 };

		tail[0] = (struct libdeflate_token){ 4, 1, 0, 'Q' };
		tail[1] = (struct libdeflate_token){ 5, 1, 0, 'R' };
		if (append_stored(&mb, 0, pre, 4) == 0 &&
		    encode_fixed(tail, 2, 1, &tb) == 0 &&
		    eb_reserve(&mb, tb.len) == 0) {
			memcpy(mb.data + mb.len, tb.data, tb.len);
			mb.len += tb.len;
			if (write_whole(s->mixed, mb.data, mb.len) == 0)
				ok++;
		}
		free(tb.data);
	}
	free(mb.data);
	libdeflate_free_compressor(c);
	return ok == 3 ? 0 : -1;
}

/* ========================================================================== */
/*                                trace group                                 */
/* ========================================================================== */

static int
case_trace_stored(void)
{
	unsigned char in[128], out[128];
	struct libdeflate_token tok[128];
	size_t nt = 0, no = 0, i, n;
	struct enc_buf b = { NULL, 0, 0 };
	static const unsigned char hello[5] = { 'h', 'e', 'l', 'l', 'o' };

	TASK_CHECK(append_stored(&b, 1, hello, 5) == 0);
	memcpy(in, b.data, b.len);
	n = b.len;
	free(b.data);
	TASK_CHECK(do_trace(in, n, out, tok, 128, &nt, &no) == 0);
	TASK_CHECK(nt == 5 && no == 5);
	TASK_CHECK(memcmp(out, "hello", 5) == 0);
	for (i = 0; i < nt; i++) {
		TASK_CHECK(tok[i].out_offset == i);
		TASK_CHECK(tok[i].length == 1 && tok[i].distance == 0);
		TASK_CHECK(tok[i].literal == (unsigned)("hello"[i]));
	}
	return 0;
}

static int
case_trace_fixed(void)
{
	struct libdeflate_token src[4];
	struct enc_buf b = { NULL, 0, 0 };
	unsigned char in[128], out[128];
	struct libdeflate_token got[128];
	size_t nt = 0, no = 0, n;

	src[0] = (struct libdeflate_token){ 0, 1, 0, 'A' };
	src[1] = (struct libdeflate_token){ 1, 1, 0, 'B' };
	src[2] = (struct libdeflate_token){ 2, 1, 0, 'C' };
	src[3] = (struct libdeflate_token){ 3, 6, 3, 0 };
	TASK_CHECK(encode_fixed(src, 4, 1, &b) == 0);
	memcpy(in, b.data, b.len);
	n = b.len;
	free(b.data);
	TASK_CHECK(do_trace(in, n, out, got, 128, &nt, &no) == 0);
	TASK_CHECK(nt == 4 && no == 9);
	TASK_CHECK(memcmp(out, "ABCABCABC", 9) == 0);
	TASK_CHECK(got[3].distance == 3 && got[3].length == 6);
	TASK_CHECK(got[3].out_offset == 3 && got[3].literal == 0);
	TASK_CHECK(got[0].literal == 'A' && got[0].length == 1);
	return 0;
}

static int
case_trace_dynamic(void)
{
	struct libdeflate_compressor *c = libdeflate_alloc_compressor(6);
	struct libdeflate_decompressor *d = libdeflate_alloc_decompressor();
	unsigned char in[512], packed[2048], out[512];
	struct libdeflate_token tok[512];
	size_t npack, nt = 0, no = 0, used = 0, i;
	enum libdeflate_result r;
	size_t expect_off = 0;

	TASK_CHECK(c != NULL && d != NULL);
	for (i = 0; i < sizeof in; i++)
		in[i] = (unsigned char)((i * 73 + (i >> 3)) & 0xFF);
	npack = libdeflate_deflate_compress(c, in, sizeof in, packed,
					    sizeof packed);
	TASK_CHECK(npack > 0);
	TASK_CHECK(((packed[0] >> 1) & 3) == 2);
	r = libdeflate_deflate_trace(d, packed, npack, out, sizeof out, tok,
				     512, &nt, &used, &no);
	TASK_CHECK(r == LIBDEFLATE_SUCCESS && used == npack);
	TASK_CHECK(no == sizeof in && memcmp(out, in, sizeof in) == 0);
	TASK_CHECK(nt > 0 && nt <= no);
	for (i = 0; i < nt; i++) {
		TASK_CHECK(tok[i].out_offset == expect_off);
		if (tok[i].distance == 0) {
			TASK_CHECK(tok[i].length == 1);
			TASK_CHECK(tok[i].literal ==
				   (unsigned)out[expect_off]);
			expect_off += 1;
		} else {
			TASK_CHECK(tok[i].length >= 3 &&
				   tok[i].length <= 258);
			TASK_CHECK(tok[i].distance >= 1 &&
				   tok[i].distance <= 32768);
			TASK_CHECK(tok[i].literal == 0);
			expect_off += tok[i].length;
		}
	}
	TASK_CHECK(expect_off == no);
	libdeflate_free_compressor(c);
	libdeflate_free_decompressor(d);
	return 0;
}

static int
case_trace_mixed_blocks(void)
{
	struct libdeflate_token fixed_part[3];
	struct enc_buf b = { NULL, 0, 0 }, fb = { NULL, 0, 0 };
	unsigned char in[128], out[128];
	struct libdeflate_token got[128];
	size_t nt = 0, no = 0, n, i;
	static const unsigned char pre[3] = { 'h', 'i', '!' };

	TASK_CHECK(append_stored(&b, 0, pre, 3) == 0);
	fixed_part[0] = (struct libdeflate_token){ 3, 1, 0, 'A' };
	fixed_part[1] = (struct libdeflate_token){ 4, 1, 0, 'B' };
	fixed_part[2] = (struct libdeflate_token){ 5, 1, 0, 'C' };
	TASK_CHECK(encode_fixed(fixed_part, 3, 1, &fb) == 0);
	TASK_CHECK(eb_reserve(&b, fb.len) == 0);
	memcpy(b.data + b.len, fb.data, fb.len);
	b.len += fb.len;
	free(fb.data);
	memcpy(in, b.data, b.len);
	n = b.len;
	free(b.data);
	TASK_CHECK(do_trace(in, n, out, got, 128, &nt, &no) == 0);
	TASK_CHECK(nt == 6 && no == 6);
	TASK_CHECK(memcmp(out, "hi!ABC", 6) == 0);
	TASK_CHECK(got[0].out_offset == 0 && got[2].out_offset == 2);
	TASK_CHECK(got[3].out_offset == 3 && got[5].out_offset == 5);
	TASK_CHECK(got[3].literal == 'A' && got[5].literal == 'C');
	for (i = 0; i < nt; i++)
		TASK_CHECK(got[i].length == 1 && got[i].distance == 0);
	return 0;
}

static int
case_trace_capacity_and_errors(void)
{
	unsigned char in[128], out[128];
	struct libdeflate_token tok[128];
	size_t nt = 99, no = 99, used = 99, raw_n;
	struct libdeflate_decompressor *d = libdeflate_alloc_decompressor();
	enum libdeflate_result r;
	/* Stored block header claims 5 bytes but only 2 are present. */
	unsigned char bad[7] = {
		0x01, 0x05, 0x00, 0xFA, 0xFF, 'a', 'b'
	};

	TASK_CHECK(d != NULL);
	TASK_CHECK(read_whole("fixtures/stored.deflate", in, sizeof in,
			      &raw_n) == 0);

	r = libdeflate_deflate_trace(d, in, raw_n, out, sizeof out, NULL, 0,
				     &nt, &used, &no);
	TASK_CHECK(r == LIBDEFLATE_INSUFFICIENT_SPACE);

	nt = no = used = 0;
	r = libdeflate_deflate_trace(d, in, raw_n, out, sizeof out, tok, 4,
				     &nt, &used, &no);
	TASK_CHECK(r == LIBDEFLATE_INSUFFICIENT_SPACE);

	nt = no = used = 0;
	r = libdeflate_deflate_trace(d, in, raw_n, out, 4, tok, 128,
				     &nt, &used, &no);
	TASK_CHECK(r == LIBDEFLATE_INSUFFICIENT_SPACE);

	r = libdeflate_deflate_trace(d, in, raw_n, out, sizeof out, tok, 128,
				     NULL, &used, &no);
	TASK_CHECK(r == LIBDEFLATE_BAD_DATA);

	nt = no = used = 0;
	r = libdeflate_deflate_trace(d, bad, sizeof bad, out, sizeof out,
				     tok, 128, &nt, &used, &no);
	TASK_CHECK(r == LIBDEFLATE_BAD_DATA);

	nt = no = used = 0;
	r = libdeflate_deflate_trace(d, in, raw_n, out, sizeof out, tok, 128,
				     &nt, &used, &no);
	TASK_CHECK(r == LIBDEFLATE_SUCCESS);
	TASK_CHECK(nt == 5 && used == raw_n && no == 5);
	libdeflate_free_decompressor(d);
	return 0;
}

static int
case_trace_matches_decompressor(void)
{
	struct libdeflate_decompressor *d = libdeflate_alloc_decompressor();
	struct seeds s;
	const char *paths[3];
	unsigned char in[2048], a[2048], b[2048];
	struct libdeflate_token tok[2048];
	size_t i;

	TASK_CHECK(d != NULL);
	TASK_CHECK(build_seeds(&s) == 0);
	paths[0] = s.fixed;
	paths[1] = s.dynamic;
	paths[2] = s.mixed;
	for (i = 0; i < 3; i++) {
		size_t n = 0, na = 0, nb = 0, ua = 0, nt = 0;
		enum libdeflate_result r1, r2;

		TASK_CHECK(read_whole(paths[i], in, sizeof in, &n) == 0);
		r1 = libdeflate_deflate_decompress_ex(d, in, n, a,
						       sizeof a, &ua, &na);
		r2 = libdeflate_deflate_trace(d, in, n, b, sizeof b, tok,
					      2048, &nt, &(size_t){ 0 },
					      &nb);
		TASK_CHECK(r1 == LIBDEFLATE_SUCCESS &&
			   r2 == LIBDEFLATE_SUCCESS);
		TASK_CHECK(na == nb && memcmp(a, b, na) == 0);
		TASK_CHECK(ua == n && nt > 0);
	}
	unlink(s.fixed);
	unlink(s.dynamic);
	unlink(s.mixed);
	libdeflate_free_decompressor(d);
	return 0;
}

/* ========================================================================== */
/*                              dependency group                              */
/* ========================================================================== */

struct reduce_run {
	const char *oracle_path;
	unsigned long max_calls;
	unsigned long timeout_ms;
};

static int
run_reducer(const char *in_path, const char *out_path,
	    const struct reduce_run *rr, int *exit_code)
{
	char mc[32], tm[32];
	char *argv[12];

	snprintf(mc, sizeof mc, "%lu", rr->max_calls);
	snprintf(tm, sizeof tm, "%lu", rr->timeout_ms);
	argv[0] = ".task-build/deflate_reduce";
	argv[1] = "--input";
	argv[2] = (char *)in_path;
	argv[3] = "--output";
	argv[4] = (char *)out_path;
	argv[5] = "--max-calls";
	argv[6] = mc;
	argv[7] = "--timeout-ms";
	argv[8] = tm;
	argv[9] = "--oracle";
	argv[10] = (char *)rr->oracle_path;
	argv[11] = NULL;
	*exit_code = run_argv(argv);
	return 0;
}

static int
case_dep_overlap_self_copy(void)
{
	struct rt t[4] = {
		{ 0, 1, 0 }, { 1, 1, 0 }, { 2, 1, 0 }, { 3, 6, 3 },
	};
	bool removed[4], marked[9], owned[9], kept[4], trial[4];
	unsigned char orig[9] = {
		'A', 'B', 'C', 'A', 'B', 'C', 'A', 'B', 'C'
	};
	unsigned char plain[64];
	size_t i, k, np;

	for (i = 0; i < 3; i++) {
		ref_closure(t, 4, i, removed, marked, 9);
		TASK_CHECK(removed[3] == true);
		TASK_CHECK(removed[i] == true);
	}
	ref_closure(t, 4, 3, removed, marked, 9);
	TASK_CHECK(removed[3] && !removed[0] && !removed[1] &&
		   !removed[2]);

	for (i = 0; i < 4; i++)
		kept[i] = true;
	for (i = 0; i < 4; i++) {
		ref_closure(t, 4, i, removed, marked, 9);
		for (k = 0; k < 4; k++)
			trial[k] = kept[k] && !removed[k];
		TASK_CHECK(ref_valid(t, 4, trial, 9, owned));
		np = 0;
		for (k = 0; k < 4; k++)
			if (trial[k]) {
				memcpy(plain + np, orig + t[k].off,
				       t[k].len);
				np += t[k].len;
			}
		/* Every single-token closure here destroys the property. */
		{
			struct cmatch cm[8];
			struct periodic_match pm[8];
			size_t compact_idx[9], ncm = 0;
			size_t cnp = ref_compact(t, 4, trial, orig, 9,
						 plain, compact_idx, cm, 8,
						 &ncm);

			TASK_CHECK(!ref_periodic_compact(cnp, plain, cm,
							 ncm, pm));
		}
	}
	return 0;
}

static int
case_dep_gap_distance_rewrite(void)
{
	/*
	 * Ten literals then a match at p=10, distance 6, length 3.  The match
	 * reads only [4,7); bytes [7,10) are an unreferenced gap.  Deleting
	 * just the literal at position 8 keeps the match and rewrites its
	 * distance to 5 in compacted coordinates.
	 */
	struct rt t[11];
	struct libdeflate_token ptoken[11];
	struct enc_buf stream = { NULL, 0, 0 };
	unsigned char orig[16], expect[16], in[128], decoded[128];
	struct libdeflate_token dtok[128];
	bool removed[11], marked[16], kept[11];
	size_t i, nt = 0, no = 0, n, ep = 0;
	char oracle[256], in_path[256], out_path[256], expect_path[256];
	char json[256];
	struct reduce_run rr;
	int exit_code = -1;
	static const char *expect_oracle_src =
		"#include \"libdeflate.h\"\n"
		"#include <stdio.h>\n"
		"#include <stdlib.h>\n"
		"#include <string.h>\n"
		"int main(int argc,char**argv){\n"
		"  if(argc!=2)return 2;\n"
		"  size_t cap=4096; unsigned char*in=malloc(cap),*out=malloc(cap);\n"
		"  struct libdeflate_token*tk=malloc(cap*sizeof(*tk));\n"
		"  FILE*f=fopen(argv[1],\"rb\"); if(!f)return 2;\n"
		"  size_t n=fread(in,1,cap,f); fclose(f);\n"
		"  size_t nt=0,u=0,o=0;\n"
		"  struct libdeflate_decompressor*d=libdeflate_alloc_decompressor();\n"
		"  if(libdeflate_deflate_trace(d,in,n,out,cap,tk,cap,&nt,&u,&o))return 2;\n"
		"  if(o==13)return 0;  /* bootstrap: original and canonical */\n"
		"  FILE*e=fopen(getenv(\"TASK_EXPECT_FILE\"),\"rb\"); if(!e)return 2;\n"
		"  unsigned char want[4096]; size_t w=fread(want,1,sizeof want,e); fclose(e);\n"
		"  return (o==12 && w==12 && !memcmp(out,want,12))?0:1;}\n";

	for (i = 0; i < 10; i++) {
		t[i].off = i;
		t[i].len = 1;
		t[i].dist = 0;
		orig[i] = (unsigned char)('a' + (int)i);
	}
	orig[10] = orig[4];
	orig[11] = orig[5];
	orig[12] = orig[6];
	t[10].off = 10;
	t[10].len = 3;
	t[10].dist = 6;

	for (i = 0; i < 11; i++)
		kept[i] = true;
	ref_closure(t, 11, 8, removed, marked, 13);
	TASK_CHECK(removed[8] && !removed[10]);

	/* Expected 12-byte plaintext after deleting only original byte 8. */
	for (i = 0; i < 13; i++)
		if (i != 8)
			expect[ep++] = orig[i];
	TASK_CHECK(ep == 12);

	for (i = 0; i < 11; i++) {
		ptoken[i].out_offset = t[i].off;
		ptoken[i].length = t[i].len;
		ptoken[i].distance = t[i].dist;
		ptoken[i].literal = t[i].dist ? 0 : orig[i];
	}
	TASK_CHECK(encode_fixed(ptoken, 11, 1, &stream) == 0);
	tmp_path("gapin", in_path, sizeof in_path);
	tmp_path("gapout", out_path, sizeof out_path);
	tmp_path("gapexp", expect_path, sizeof expect_path);
	TASK_CHECK(compile_helper("expect", expect_oracle_src, oracle,
				  sizeof oracle) == 0);
	TASK_CHECK(write_whole(in_path, stream.data, stream.len) == 0);
	TASK_CHECK(write_whole(expect_path, expect, 12) == 0);
	free(stream.data);
	setenv("TASK_EXPECT_FILE", expect_path, 1);
	rr.oracle_path = oracle;
	rr.max_calls = 1000;
	rr.timeout_ms = 1000;
	run_reducer(in_path, out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 0);
	TASK_CHECK(read_whole(out_path, in, sizeof in, &n) == 0);
	TASK_CHECK(do_trace(in, n, decoded, dtok, 128, &nt, &no) == 0);
	TASK_CHECK(no == 12 && memcmp(decoded, expect, 12) == 0);
	{
		bool found = false;

		for (i = 0; i < nt; i++) {
			if (dtok[i].distance != 0) {
				TASK_CHECK(dtok[i].length == 3);
				TASK_CHECK(dtok[i].distance == 5);
				found = true;
			}
		}
		TASK_CHECK(found);
	}
	snprintf(json, sizeof json, "%s.json", out_path);
	unlink(in_path);
	unlink(out_path);
	unlink(json);
	unlink(expect_path);
	unlink(oracle);
	return 0;
}

static int
case_dep_cross_token_cascade(void)
{
	/*
	 * X Y Z, M1 (len 3 dist 3) reproducing XYZ, M2 (len 3 dist 3) reading
	 * M1's output.  Deleting a root literal cascades literal->M1->M2.
	 */
	struct rt t[5] = {
		{ 0, 1, 0 }, { 1, 1, 0 }, { 2, 1, 0 },
		{ 3, 3, 3 }, { 6, 3, 3 },
	};
	bool removed[5], marked[9], owned[9], kept[5], trial[5];
	size_t i;

	for (i = 0; i < 5; i++)
		kept[i] = true;
	for (i = 0; i < 3; i++) {
		ref_closure(t, 5, i, removed, marked, 9);
		TASK_CHECK(removed[3] && removed[4]);
	}
	ref_closure(t, 5, 3, removed, marked, 9);
	TASK_CHECK(removed[3] && removed[4] && !removed[0]);
	ref_closure(t, 5, 4, removed, marked, 9);
	TASK_CHECK(removed[4] && !removed[3] && !removed[0]);
	ref_closure(t, 5, 0, removed, marked, 9);
	for (i = 0; i < 5; i++)
		trial[i] = kept[i] && !removed[i];
	TASK_CHECK(ref_valid(t, 5, trial, 9, owned));
	return 0;
}

static int
case_dep_cross_block_sources(void)
{
	/*
	 * A stored block emits X Y Z; the next fixed block opens with a match
	 * at position 3 reading those stored bytes.  Shared coordinates make
	 * the stored literal removal cascade into the later-block match.
	 */
	struct enc_buf stream = { NULL, 0, 0 }, fb = { NULL, 0, 0 };
	struct libdeflate_token fixed_tok[1];
	unsigned char in[128], out[128];
	struct libdeflate_token got[128];
	struct rt rt[4];
	bool removed[4], marked[9], owned[9], kept[4], trial[4];
	size_t nt = 0, no = 0, n, i;
	static const unsigned char pre[3] = { 'X', 'Y', 'Z' };

	TASK_CHECK(append_stored(&stream, 0, pre, 3) == 0);
	fixed_tok[0] = (struct libdeflate_token){ 3, 3, 3, 0 };
	TASK_CHECK(encode_fixed(fixed_tok, 1, 1, &fb) == 0);
	TASK_CHECK(eb_reserve(&stream, fb.len) == 0);
	memcpy(stream.data + stream.len, fb.data, fb.len);
	stream.len += fb.len;
	free(fb.data);
	memcpy(in, stream.data, stream.len);
	n = stream.len;
	free(stream.data);
	TASK_CHECK(do_trace(in, n, out, got, 128, &nt, &no) == 0);
	TASK_CHECK(nt == 4 && no == 6 && memcmp(out, "XYZXYZ", 6) == 0);
	to_ref(got, nt, rt);
	for (i = 0; i < nt; i++)
		kept[i] = true;
	ref_closure(rt, nt, 0, removed, marked, no);
	TASK_CHECK(removed[3]);
	for (i = 0; i < nt; i++)
		trial[i] = kept[i] && !removed[i];
	TASK_CHECK(ref_valid(rt, nt, trial, no, owned));
	return 0;
}

static int
case_dep_local_minimum_exhaustive(void)
{
	unsigned char in[256], out[256];
	struct libdeflate_token tok[256];
	struct rt rt[SMALL];
	bool kept[SMALL], removed[SMALL], marked[SMALL], owned[SMALL];
	bool trial[SMALL];
	unsigned char pa[256], pb[256];
	size_t compact_idx[256];
	struct cmatch cm[SMALL];
	struct periodic_match pm[SMALL];
	size_t nt = 0, no = 0, n, i;
	char oracle[256], in_path[256], out_path[256], json[256];
	struct reduce_run rr;
	int exit_code = -1;

	TASK_CHECK(read_whole("fixtures/noisy.deflate", in, sizeof in,
			      &n) == 0);
	TASK_CHECK(do_trace(in, n, out, tok, 256, &nt, &no) == 0);
	TASK_CHECK(nt == 10 && no == 15);
	to_ref(tok, nt, rt);
	for (i = 0; i < nt; i++)
		kept[i] = true;
	ref_greedy_periodic(rt, nt, kept, out, no, pa, pb, compact_idx,
			    removed, marked, owned, cm, pm);
	{
		size_t nfinal = 0;

		for (i = 0; i < nt; i++)
			if (kept[i]) {
				memcpy(pa + nfinal, out + rt[i].off,
				       rt[i].len);
				nfinal += rt[i].len;
			}
		TASK_CHECK(nfinal == 9 &&
			   memcmp(pa, "ABCABCABC", 9) == 0);
	}
	/* Exhaustive local-minimality over every remaining root token. */
	for (i = 0; i < nt; i++) {
		size_t k, np, ncm = 0;

		if (!kept[i])
			continue;
		ref_closure(rt, nt, i, removed, marked, no);
		for (k = 0; k < nt; k++)
			trial[k] = kept[k] && !removed[k];
		if (!ref_valid(rt, nt, trial, no, owned))
			continue;
		np = ref_compact(rt, nt, trial, out, no, pb, compact_idx,
				 cm, SMALL, &ncm);
		TASK_CHECK(!ref_periodic_compact(np, pb, cm, ncm, pm));
	}

	/* The production reducer must reach the same 9-byte plaintext. */
	TASK_CHECK(get_periodic_oracle(oracle, sizeof oracle) == 0);
	tmp_path("lmin", in_path, sizeof in_path);
	tmp_path("lmout", out_path, sizeof out_path);
	TASK_CHECK(write_whole(in_path, in, n) == 0);
	rr.oracle_path = oracle;
	rr.max_calls = 1000;
	rr.timeout_ms = 1000;
	run_reducer(in_path, out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 0);
	{
		unsigned char rin[256], rout[256];
		struct libdeflate_token rtok[256];
		size_t rnt = 0, rno = 0, rn = 0;

		TASK_CHECK(read_whole(out_path, rin, sizeof rin, &rn) == 0);
		TASK_CHECK(do_trace(rin, rn, rout, rtok, 256, &rnt,
				    &rno) == 0);
		TASK_CHECK(rno == 9 && memcmp(rout, "ABCABCABC", 9) == 0);
	}
	snprintf(json, sizeof json, "%s.json", out_path);
	unlink(in_path);
	unlink(out_path);
	unlink(json);
	unlink(oracle);
	return 0;
}

static int
case_dep_recovery_after_rejection(void)
{
	/*
	 * While the one-shot fail marker exists, the first call rejects and
	 * deletes the marker; later calls behave as the periodic oracle.  The
	 * first reducer run therefore stops at the initial rejection, and a
	 * second run with the marker already gone recovers and reaches the
	 * same healthy minimum.
	 */
	static const char *flaky_src =
		"#include \"libdeflate.h\"\n"
		"#include \"task_support/periodic_predicate.h\"\n"
		"#include <stdio.h>\n"
		"#include <stdlib.h>\n"
		"#include <unistd.h>\n"
		"int main(int argc,char**argv){\n"
		"  const char*fail=getenv(\"TASK_FAIL_FILE\");\n"
		"  if(fail && access(fail,F_OK)==0){unlink(fail);return 1;}\n"
		"  size_t cap=1<<16; unsigned char*in=malloc(cap),*out=malloc(cap);\n"
		"  struct libdeflate_token*tk=malloc(cap*sizeof(*tk));\n"
		"  struct periodic_match*pm=malloc(cap*sizeof(*pm));\n"
		"  FILE*g=fopen(argv[1],\"rb\"); if(!g)return 2;\n"
		"  size_t n=fread(in,1,cap,g); fclose(g);\n"
		"  size_t nt=0,u=0,o=0;\n"
		"  struct libdeflate_decompressor*d=libdeflate_alloc_decompressor();\n"
		"  if(libdeflate_deflate_trace(d,in,n,out,cap,tk,cap,&nt,&u,&o))return 2;\n"
		"  size_t m=0,i; for(i=0;i<nt;i++)if(tk[i].distance){\n"
		"    pm[m].out_offset=tk[i].out_offset;pm[m].length=tk[i].length;\n"
		"    pm[m].distance=tk[i].distance;m++;}\n"
		"  int r=periodic_keep(out,o,pm,m)?0:1; free(pm);free(tk);free(out);free(in);\n"
		"  return r;}\n";
	char oracle[256], in_path[256], out_path[256], fail_path[256];
	char json[256];
	struct reduce_run rr;
	int exit_code = -1;
	unsigned char in[256];
	size_t n = 0;

	TASK_CHECK(compile_helper("flaky", flaky_src, oracle,
				  sizeof oracle) == 0);
	tmp_path("flakyin", in_path, sizeof in_path);
	tmp_path("flakyout", out_path, sizeof out_path);
	tmp_path("flakyfail", fail_path, sizeof fail_path);
	TASK_CHECK(read_whole("fixtures/noisy.deflate", in, sizeof in,
			      &n) == 0);
	TASK_CHECK(write_whole(in_path, in, n) == 0);
	TASK_CHECK(write_whole(fail_path, "1", 1) == 0);
	setenv("TASK_FAIL_FILE", fail_path, 1);
	rr.oracle_path = oracle;
	rr.max_calls = 1000;
	rr.timeout_ms = 1000;
	run_reducer(in_path, out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 1);
	TASK_CHECK(!file_present(out_path));
	TASK_CHECK(!file_present(fail_path));

	/* The marker is already consumed, so the next call is healthy. */
	run_reducer(in_path, out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 0);
	TASK_CHECK(file_present(out_path));
	{
		unsigned char rin[256], rout[256];
		struct libdeflate_token rtok[256];
		size_t rn = 0, rnt = 0, rno = 0;

		TASK_CHECK(read_whole(out_path, rin, sizeof rin, &rn) == 0);
		TASK_CHECK(do_trace(rin, rn, rout, rtok, 256, &rnt,
				    &rno) == 0);
		TASK_CHECK(rno == 9 &&
			   memcmp(rout, "ABCABCABC", 9) == 0);
	}
	snprintf(json, sizeof json, "%s.json", out_path);
	unlink(in_path);
	unlink(out_path);
	unlink(json);
	unlink(fail_path);
	unlink(oracle);
	return 0;
}

/* ========================================================================== */
/*                                oracle group                                */
/* ========================================================================== */

static int
case_oracle_keep_and_reject(void)
{
	static const char *reject_src = "int main(void){return 1;}\n";
	char reject_oracle[256], periodic[256], out_path[256], json[256];
	struct reduce_run rr;
	int exit_code = -1;

	TASK_CHECK(compile_helper("reject", reject_src, reject_oracle,
				  sizeof reject_oracle) == 0);
	tmp_path("rejout", out_path, sizeof out_path);
	rr.oracle_path = reject_oracle;
	rr.max_calls = 1000;
	rr.timeout_ms = 1000;
	run_reducer("fixtures/stored.deflate", out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 1);
	TASK_CHECK(!file_present(out_path));
	snprintf(json, sizeof json, "%s.json", out_path);
	TASK_CHECK(!file_present(json));

	tmp_path("keepout", out_path, sizeof out_path);
	TASK_CHECK(get_periodic_oracle(periodic, sizeof periodic) == 0);
	rr.oracle_path = periodic;
	run_reducer("fixtures/noisy.deflate", out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 0);
	TASK_CHECK(file_present(out_path));
	snprintf(json, sizeof json, "%s.json", out_path);
	TASK_CHECK(file_present(json));
	unlink(out_path);
	unlink(json);
	unlink(reject_oracle);
	unlink(periodic);
	return 0;
}

static int
case_oracle_budget_exact(void)
{
	/* Keep calls 0..2, refuse from call 3 on; budget is exactly 3. */
	static const char *count_src =
		"#include <stdio.h>\n"
		"#include <stdlib.h>\n"
		"#include <unistd.h>\n"
		"int main(void){\n"
		"  FILE*f=fopen(getenv(\"TASK_COUNT_FILE\"),\"r+\"); if(!f)return 2;\n"
		"  long c; if(fscanf(f,\"%ld\",&c)!=1)return 2;\n"
		"  rewind(f); ftruncate(fileno(f),0); fprintf(f,\"%ld\",c+1); fclose(f);\n"
		"  return c<3?0:1;}\n";
	char oracle[256], in_path[256], out_path[256], count_path[256];
	char json[256], body[512];
	struct reduce_run rr;
	int exit_code = -1;
	unsigned char in[256], result[256];
	size_t n = 0, rn = 0, jn = 0;

	TASK_CHECK(compile_helper("count", count_src, oracle,
				  sizeof oracle) == 0);
	tmp_path("budin", in_path, sizeof in_path);
	tmp_path("budout", out_path, sizeof out_path);
	tmp_path("budcnt", count_path, sizeof count_path);
	TASK_CHECK(read_whole("fixtures/noisy.deflate", in, sizeof in,
			      &n) == 0);
	TASK_CHECK(write_whole(in_path, in, n) == 0);
	TASK_CHECK(write_whole(count_path, "0", 1) == 0);
	setenv("TASK_COUNT_FILE", count_path, 1);
	rr.oracle_path = oracle;
	rr.max_calls = 3;
	rr.timeout_ms = 1000;
	run_reducer(in_path, out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 2);
	TASK_CHECK(file_present(out_path));
	TASK_CHECK(read_whole(out_path, result, sizeof result, &rn) == 0);
	TASK_CHECK(rn == 11);	/* last confirmed: first reduction step */
	snprintf(json, sizeof json, "%s.json", out_path);
	TASK_CHECK(file_present(json));
	TASK_CHECK(read_whole(json, (unsigned char *)body, sizeof body - 1,
			      &jn) == 0);
	body[jn] = '\0';
	TASK_CHECK(strstr(body, "\"status\": \"budget-exhausted\"") != NULL);
	TASK_CHECK(strstr(body, "\"calls\": 3") != NULL);
	TASK_CHECK(strstr(body, "complete") == NULL);
	unlink(in_path);
	unlink(out_path);
	unlink(json);
	unlink(count_path);
	unlink(oracle);
	return 0;
}

static int
case_oracle_signal(void)
{
	static const char *src =
		"#include <signal.h>\n"
		"int main(void){raise(SIGKILL);return 0;}\n";
	char oracle[256], out_path[256], json[256];
	struct reduce_run rr;
	int exit_code = -1;

	TASK_CHECK(compile_helper("sig", src, oracle, sizeof oracle) == 0);
	tmp_path("sigout", out_path, sizeof out_path);
	rr.oracle_path = oracle;
	rr.max_calls = 1000;
	rr.timeout_ms = 1000;
	run_reducer("fixtures/noisy.deflate", out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 3);
	TASK_CHECK(!file_present(out_path));
	snprintf(json, sizeof json, "%s.json", out_path);
	TASK_CHECK(!file_present(json));
	unlink(oracle);
	return 0;
}

static int
case_oracle_timeout(void)
{
	static const char *src =
		"#include <unistd.h>\n"
		"int main(void){sleep(30);return 0;}\n";
	char oracle[256], out_path[256], json[256];
	struct reduce_run rr;
	int exit_code = -1;

	TASK_CHECK(compile_helper("sleep", src, oracle, sizeof oracle) == 0);
	tmp_path("slpout", out_path, sizeof out_path);
	rr.oracle_path = oracle;
	rr.max_calls = 1000;
	rr.timeout_ms = 60;
	run_reducer("fixtures/noisy.deflate", out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 3);
	TASK_CHECK(!file_present(out_path));
	snprintf(json, sizeof json, "%s.json", out_path);
	TASK_CHECK(!file_present(json));
	unlink(oracle);
	return 0;
}

static int
case_oracle_abnormal_exit_and_missing(void)
{
	static const char *two_src = "int main(void){return 2;}\n";
	char oracle[256], out_path[256], json[256];
	struct reduce_run rr;
	int exit_code = -1;

	TASK_CHECK(compile_helper("two", two_src, oracle,
				  sizeof oracle) == 0);
	tmp_path("twoout", out_path, sizeof out_path);
	rr.max_calls = 1000;
	rr.timeout_ms = 1000;
	rr.oracle_path = oracle;
	run_reducer("fixtures/noisy.deflate", out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 3);
	TASK_CHECK(!file_present(out_path));
	unlink(oracle);

	tmp_path("missout", out_path, sizeof out_path);
	tmp_path("nosuch", oracle, sizeof oracle);
	rr.oracle_path = oracle;
	run_reducer("fixtures/noisy.deflate", out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 3);
	snprintf(json, sizeof json, "%s.json", out_path);
	TASK_CHECK(!file_present(out_path) && !file_present(json));
	return 0;
}

static int
case_oracle_infra_after_confirm(void)
{
	/* Accept initial and canonical (calls 0,1), then terminate. */
	static const char *src =
		"#include <signal.h>\n"
		"#include <stdio.h>\n"
		"#include <stdlib.h>\n"
		"#include <unistd.h>\n"
		"int main(void){\n"
		"  FILE*f=fopen(getenv(\"TASK_COUNT_FILE\"),\"r+\"); if(!f)return 2;\n"
		"  long c; if(fscanf(f,\"%ld\",&c)!=1)return 2;\n"
		"  rewind(f); ftruncate(fileno(f),0); fprintf(f,\"%ld\",c+1); fclose(f);\n"
		"  if(c<2)return 0; raise(SIGTERM); return 2;}\n";
	char oracle[256], in_path[256], out_path[256], count_path[256];
	char json[256], body[512];
	struct reduce_run rr;
	int exit_code = -1;
	unsigned char in[256], result[256];
	size_t n = 0, rn = 0, jn = 0;

	TASK_CHECK(compile_helper("latefail", src, oracle,
				  sizeof oracle) == 0);
	tmp_path("lfin", in_path, sizeof in_path);
	tmp_path("lfout", out_path, sizeof out_path);
	tmp_path("lfcnt", count_path, sizeof count_path);
	TASK_CHECK(read_whole("fixtures/noisy.deflate", in, sizeof in,
			      &n) == 0);
	TASK_CHECK(write_whole(in_path, in, n) == 0);
	TASK_CHECK(write_whole(count_path, "0", 1) == 0);
	setenv("TASK_COUNT_FILE", count_path, 1);
	rr.oracle_path = oracle;
	rr.max_calls = 1000;
	rr.timeout_ms = 1000;
	run_reducer(in_path, out_path, &rr, &exit_code);
	TASK_CHECK(exit_code == 3);
	TASK_CHECK(file_present(out_path));
	TASK_CHECK(read_whole(out_path, result, sizeof result, &rn) == 0);
	TASK_CHECK(rn == 12);	/* canonical fixed block of the full stream */
	snprintf(json, sizeof json, "%s.json", out_path);
	TASK_CHECK(read_whole(json, (unsigned char *)body, sizeof body - 1,
			      &jn) == 0);
	body[jn] = '\0';
	TASK_CHECK(strstr(body,
			  "\"status\": \"infrastructure-error\"") != NULL);
	TASK_CHECK(strstr(body, "complete") == NULL);
	unlink(in_path);
	unlink(out_path);
	unlink(json);
	unlink(count_path);
	unlink(oracle);
	return 0;
}

/* ========================================================================== */
/*                              registration                                  */
/* ========================================================================== */

const struct task_case task_cases[] = {
	{ "trace", "stored", case_trace_stored },
	{ "trace", "fixed", case_trace_fixed },
	{ "trace", "dynamic", case_trace_dynamic },
	{ "trace", "mixed_blocks", case_trace_mixed_blocks },
	{ "trace", "capacity_and_errors", case_trace_capacity_and_errors },
	{ "trace", "matches_decompressor", case_trace_matches_decompressor },

	{ "dependency", "overlap_self_copy", case_dep_overlap_self_copy },
	{ "dependency", "gap_distance_rewrite", case_dep_gap_distance_rewrite },
	{ "dependency", "cross_token_cascade", case_dep_cross_token_cascade },
	{ "dependency", "cross_block_sources", case_dep_cross_block_sources },
	{ "dependency", "local_minimum_exhaustive",
	  case_dep_local_minimum_exhaustive },
	{ "dependency", "recovery_after_rejection",
	  case_dep_recovery_after_rejection },

	{ "oracle", "keep_and_reject", case_oracle_keep_and_reject },
	{ "oracle", "budget_exact", case_oracle_budget_exact },
	{ "oracle", "signal", case_oracle_signal },
	{ "oracle", "timeout", case_oracle_timeout },
	{ "oracle", "abnormal_exit_and_missing",
	  case_oracle_abnormal_exit_and_missing },
	{ "oracle", "infra_after_confirm", case_oracle_infra_after_confirm },
};

const size_t task_case_count =
	sizeof(task_cases) / sizeof(task_cases[0]);
