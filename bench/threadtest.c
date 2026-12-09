/* Concurrent-correctness harness: each worker drives a deterministic,
 * index-seeded input stream through both distributions and records the raw
 * bits of every result.  After joining, the main thread replays each worker's
 * exact input stream alone: bit-identical results mean per-thread isolation. */
#define MATHLIB_STANDALONE 1
#include <Rmath.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <pthread.h>

#define NTHREADS 8
#define NTESTS   4000

typedef struct { uint64_t a, b; } pair64;

typedef struct {
    int tid;
    pair64 sr[NTESTS];   /* psignrank lower / upper */
    pair64 wx[NTESTS];   /* pwilcox lower / upper */
    int    sn[NTESTS]; double sx[NTESTS];
    int    wm[NTESTS], wn[NTESTS]; double wq[NTESTS];
} work_t;

static uint64_t rng_state(uint64_t *s)
{
    uint64_t x = *s;
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    *s = x;
    return x;
}
static double unif_s(uint64_t *s)
{
    return (double)(rng_state(s) >> 11) * (1.0 / 9007199254740992.0);
}
static uint64_t bits_of(double d)
{
    uint64_t u; memcpy(&u, &d, 8); return u;
}

static void *worker(void *arg)
{
    work_t *w = (work_t *) arg;
    uint64_t s = 0x9e3779b97f4a7c15ULL ^ (uint64_t)(w->tid + 1) * 0xd1b54a32d192ed03ULL;
    int i;

    for (i = 0; i < NTESTS; i++) {
	int N = 30 + (int)(unif_s(&s) * 205);
	int n = N - (int)(unif_s(&s) * unif_s(&s) * 0.4 * N);
	if (n < 1) n = 1;
	double u = n * (n + 1) / 2.0;
	double v = floor(u * unif_s(&s));
	w->sn[i] = n; w->sx[i] = v;
	w->sr[i].a = bits_of(psignrank(v, n, 1, 0));
	w->sr[i].b = bits_of(psignrank(v - 1, n, 0, 0));
    }
    for (i = 0; i < NTESTS; i++) {
	int m = 50 + (int)(unif_s(&s) * 23);
	int n = 50 + (int)(unif_s(&s) * 23);
	double q = floor(m * n * unif_s(&s));
	w->wm[i] = m; w->wn[i] = n; w->wq[i] = q;
	w->wx[i].a = bits_of(pwilcox(q, m, n, 1, 0));
	w->wx[i].b = bits_of(pwilcox(q - 1, m, n, 0, 0));
    }
    /* half the threads exercise the cleanup API while others keep running */
    if (w->tid % 2 == 0) {
	signrank_free();
	wilcox_free();
    }
    return NULL;
}

int main(void)
{
    static work_t work[NTHREADS];
    pthread_t th[NTHREADS];
    int t, i, fails = 0;

    for (t = 0; t < NTHREADS; t++) {
	work[t].tid = t;
	if (pthread_create(&th[t], NULL, worker, &work[t]) != 0) {
	    perror("pthread_create"); return 2;
	}
    }
    for (t = 0; t < NTHREADS; t++)
	pthread_join(th[t], NULL);

    /* replay each worker's stream in this single thread */
    for (t = 0; t < NTHREADS; t++) {
	work_t *w = &work[t];
	for (i = 0; i < NTESTS; i++) {
	    uint64_t a = bits_of(psignrank(w->sx[i], w->sn[i], 1, 0));
	    uint64_t b = bits_of(psignrank(w->sx[i] - 1, w->sn[i], 0, 0));
	    if (a != w->sr[i].a || b != w->sr[i].b) {
		printf("MISMATCH sr t=%d i=%d\n", t, i); fails++;
		if (fails > 10) goto done;
	    }
	}
	for (i = 0; i < NTESTS; i++) {
	    uint64_t a = bits_of(pwilcox(w->wq[i], w->wm[i], w->wn[i], 1, 0));
	    uint64_t b = bits_of(pwilcox(w->wq[i] - 1, w->wm[i], w->wn[i], 0, 0));
	    if (a != w->wx[i].a || b != w->wx[i].b) {
		printf("MISMATCH wx t=%d i=%d\n", t, i); fails++;
		if (fails > 10) goto done;
	    }
	}
    }
done:
    signrank_free();
    wilcox_free();
    if (fails == 0)
	printf("threading: %d threads x %d tests each, all results bit-identical to single-thread\n",
	       NTHREADS, NTESTS);
    else
	printf("threading: %d FAILURES\n", fails);
    return fails ? 1 : 0;
}
