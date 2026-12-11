/* fragbench.c - blob-store style workload: bulk load, purge, steady ingest.
 *
 * Usage: fragbench [dbdir] [records] [ingest_txns]
 *
 * Phase "load":   records small index entries, every 4th one carrying a
 *                 medium-sized blob.
 * Phase "purge":  roughly half of the medium blobs are deleted in random
 *                 order, 50 deletes per transaction.
 * Phase "ingest": ingest_txns write transactions; each stores 8 large blobs,
 *                 rewrites 20 index entries and retires some older blobs.
 *
 * For every phase the program prints wall time, CPU time, bytes handed to
 * the OS for writing, and the size of the data file in pages.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/uio.h>
#include <unistd.h>
#include <dlfcn.h>
#include "lmdb.h"

#define CK(x) do { int rc_ = (x); if (rc_) { \
	fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, mdb_strerror(rc_)); \
	exit(1); } } while (0)

/* count bytes written to the data file */
static unsigned long long wbytes;
typedef ssize_t (*pwrite_fn)(int, const void *, size_t, off_t);
typedef ssize_t (*pwritev_fn)(int, const struct iovec *, int, off_t);
typedef ssize_t (*writev_fn)(int, const struct iovec *, int);

ssize_t pwrite(int fd, const void *buf, size_t n, off_t off)
{
	static pwrite_fn real;
	ssize_t r;
	if (!real) real = (pwrite_fn)dlsym(RTLD_NEXT, "pwrite");
	r = real(fd, buf, n, off);
	if (r > 0) wbytes += r;
	return r;
}
ssize_t pwritev(int fd, const struct iovec *iov, int cnt, off_t off)
{
	static pwritev_fn real;
	ssize_t r;
	if (!real) real = (pwritev_fn)dlsym(RTLD_NEXT, "pwritev");
	r = real(fd, iov, cnt, off);
	if (r > 0) wbytes += r;
	return r;
}
ssize_t writev(int fd, const struct iovec *iov, int cnt)
{
	static writev_fn real;
	ssize_t r;
	if (!real) real = (writev_fn)dlsym(RTLD_NEXT, "writev");
	r = real(fd, iov, cnt);
	if (r > 0) wbytes += r;
	return r;
}

static uint64_t rs = 88172645463325252ULL;
static uint64_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }

static void mkkey(uint64_t i, unsigned char *k)
{
	int b;
	for (b = 0; b < 8; b++) k[b] = (unsigned char)(i >> (56 - 8 * b));
}

static double now(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return tv.tv_sec + tv.tv_usec / 1e6;
}

static double cpu(void)
{
	struct rusage ru;
	getrusage(RUSAGE_SELF, &ru);
	return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6 +
		ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
}

static MDB_env *env;
static double t0, c0;
static unsigned long long w0;

static void mark(void) { t0 = now(); c0 = cpu(); w0 = wbytes; }

static void report(const char *phase, long txns)
{
	MDB_envinfo ei;
	mdb_env_info(env, &ei);
	printf("%-7s txns=%-6ld wall=%.3fs cpu=%.3fs written=%.1fMiB file_pages=%zu\n",
		phase, txns, now() - t0, cpu() - c0,
		(wbytes - w0) / 1048576.0, ei.me_last_pgno + 1);
}

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "fragdb";
	long N = argc > 2 ? atol(argv[2]) : 100000;
	long T = argc > 3 ? atol(argv[3]) : 800;
	MDB_txn *txn;
	MDB_dbi dbi;
	MDB_val k, v;
	MDB_stat es;
	unsigned char kb[8];
	static char buf[1 << 20];
	size_t P;
	long i, nb, *ord, t;
	char cmd[1024];

	snprintf(cmd, sizeof(cmd), "rm -rf '%s' && mkdir -p '%s'", path, path);
	if (system(cmd)) return 1;
	memset(buf, 'x', sizeof(buf));
	CK(mdb_env_create(&env));
	CK(mdb_env_set_mapsize(env, (size_t)4 << 30));
	CK(mdb_env_open(env, path, MDB_NOSYNC, 0644));
	mdb_env_stat(env, &es);
	P = es.ms_psize;

	mark();
	for (i = 0; i < N; i++) {
		if (i % 1000 == 0) {
			if (i) CK(mdb_txn_commit(txn));
			CK(mdb_txn_begin(env, NULL, 0, &txn));
			if (!i) CK(mdb_dbi_open(txn, NULL, 0, &dbi));
		}
		mkkey(i, kb);
		k.mv_size = 8; k.mv_data = kb;
		v.mv_data = buf; v.mv_size = (i % 4 == 0) ? P * 3 / 2 : 100;
		CK(mdb_put(txn, dbi, &k, &v, 0));
	}
	CK(mdb_txn_commit(txn));
	report("load", N / 1000);

	mark();
	nb = N / 4;
	ord = malloc(nb * sizeof(long));
	for (i = 0; i < nb; i++) ord[i] = i * 4;
	for (i = nb - 1; i > 0; i--) {
		long j = rnd() % (i + 1), x = ord[i];
		ord[i] = ord[j]; ord[j] = x;
	}
	for (i = 0; i < nb; i++) {
		if (i % 50 == 0) {
			if (i) CK(mdb_txn_commit(txn));
			CK(mdb_txn_begin(env, NULL, 0, &txn));
		}
		if (ord[i] % 8 == 0) continue;
		mkkey(ord[i], kb);
		k.mv_size = 8; k.mv_data = kb;
		CK(mdb_del(txn, dbi, &k, NULL));
	}
	CK(mdb_txn_commit(txn));
	report("purge", nb / 50);

	mark();
	for (t = 0; t < T; t++) {
		int m;
		CK(mdb_txn_begin(env, NULL, 0, &txn));
		for (m = 0; m < 8; m++) {
			mkkey((uint64_t)N + t * 8 + m, kb);
			k.mv_size = 8; k.mv_data = kb;
			v.mv_data = buf; v.mv_size = P * 2 + rnd() % (2 * P);
			CK(mdb_put(txn, dbi, &k, &v, 0));
		}
		for (m = 0; m < 20; m++) {
			mkkey((rnd() % N) | 1, kb);
			k.mv_size = 8; k.mv_data = kb;
			v.mv_data = buf; v.mv_size = 100;
			CK(mdb_put(txn, dbi, &k, &v, 0));
		}
		if (t >= 8) {
			for (m = 0; m < 8; m += 2) {
				mkkey((uint64_t)N + (t - 8) * 8 + m, kb);
				k.mv_size = 8; k.mv_data = kb;
				mdb_del(txn, dbi, &k, NULL);
			}
		}
		CK(mdb_txn_commit(txn));
	}
	report("ingest", T);

	mdb_env_close(env);
	free(ord);
	return 0;
}
