/*
 * fastdist.c -- fast, dtype-agnostic euclidean trajectory distances.
 *
 * Hand-written CPython extension (no numpy / Cython headers required at
 * build time).  Inputs are consumed through the CPython buffer protocol, so
 * float64, float32, int32 and int64 n x 2 arrays can be passed directly.
 * Every coordinate is widened to C double before the arithmetic, which makes
 * the results identical to converting the array to float64 beforehand.
 *
 * Numeric design
 * --------------
 * The kernels replicate the operation order of the original Cython modules
 * (basic_euclidean.pyx / sspd.pyx / hausdorff.pyx / discret_frechet.pyx):
 *
 *   * Trajectory geometry (coordinates, segment deltas, squared segment
 *     lengths) is prepared once and reused for every query point, instead of
 *     recomputing segment lengths inside the innermost loop.
 *   * Min/max selections are performed on squared distances.  sqrt is
 *     strictly monotonic and correctly rounded (sqrt(x*x) == x), so the
 *     selected value after a final sqrt is the exact same double the
 *     distance-space Cython implementation produced.
 *   * Discrete Frechet runs the whole DP on squared distances and takes one
 *     sqrt at the end; only two rolling rows are allocated, so memory is
 *     linear in trajectory length instead of an (n+1) x (m+1) matrix.
 *
 * Batch entry points (cdist_batch / pdist_batch) run on a persistent pool of
 * parked native worker threads with the GIL released; small batches run
 * inline to avoid wake-up overhead.
 */
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <stdint.h>

/* ------------------------------------------------------------------ */
/* Input buffers                                                       */
/* ------------------------------------------------------------------ */

enum val_kind {
    VD_FLOAT64 = 0,
    VD_FLOAT32,
    VD_INT8,
    VD_INT16,
    VD_INT32,
    VD_INT64,
    VD_UINT8,
    VD_UINT16,
    VD_UINT32,
    VD_UINT64
};

typedef struct {
    Py_buffer view;
    PyObject *owner;          /* non-NULL when an ascontiguousarray copy was made */
    enum val_kind kind;
    int itemsize;
    Py_ssize_t n;             /* number of rows (points) */
} TrajBuf;

static PyObject *module_numpy = NULL;   /* borrowed reference, numpy or NULL */

static int parse_format(const char *fmt, enum val_kind *kind, int *itemsize)
{
    const char *c = fmt;
    while (*c && !(('a' <= *c && *c <= 'z') || ('A' <= *c && *c <= 'Z')))
        c++;
    switch (*c) {
    case 'd': *kind = VD_FLOAT64; *itemsize = (int)sizeof(double); return 0;
    case 'f': *kind = VD_FLOAT32; *itemsize = (int)sizeof(float); return 0;
    case 'b': *kind = VD_INT8;  *itemsize = 1; return 0;
    case 'h': *kind = VD_INT16; *itemsize = 2; return 0;
    case 'i': *kind = VD_INT32; *itemsize = 4; return 0;
    case 'l': /* platform long: decide by itemsize below */
    case 'q': *kind = VD_INT64; *itemsize = 8;
              if (*c == 'l' && (int)sizeof(long) != 8) {
                  *kind = VD_INT32; *itemsize = 4;
              }
              return 0;
    case 'B': *kind = VD_UINT8;  *itemsize = 1; return 0;
    case 'H': *kind = VD_UINT16; *itemsize = 2; return 0;
    case 'I': *kind = VD_UINT32; *itemsize = 4; return 0;
    case 'L':
    case 'Q': *kind = VD_UINT64; *itemsize = 8;
              if (*c == 'L' && (int)sizeof(long) != 8) {
                  *kind = VD_UINT32; *itemsize = 4;
              }
              return 0;
    default:
        return -1;
    }
}

static inline double traj_get(const TrajBuf *t, Py_ssize_t i, int col)
{
    const char *p = (const char *)t->view.buf + (i * 2 + col) * t->itemsize;
    switch (t->kind) {
    case VD_FLOAT64: return *(const double *)p;
    case VD_FLOAT32: return (double)(*(const float *)p);
    case VD_INT8:    return (double)(*(const int8_t *)p);
    case VD_INT16:   return (double)(*(const int16_t *)p);
    case VD_INT32:   return (double)(*(const int32_t *)p);
    case VD_INT64:   return (double)(*(const int64_t *)p);
    case VD_UINT8:  return (double)(*(const uint8_t *)p);
    case VD_UINT16: return (double)(*(const uint16_t *)p);
    case VD_UINT32: return (double)(*(const uint32_t *)p);
    case VD_UINT64: return (double)(*(const uint64_t *)p);
    }
    return 0.0; /* unreachable */
}

static void release_traj(TrajBuf *t)
{
    if (t->view.obj != NULL)
        PyBuffer_Release(&t->view);
    Py_XDECREF(t->owner);
    t->owner = NULL;
    t->view.obj = NULL;
}

static int acquire_traj(PyObject *obj, TrajBuf *out)
{
    memset(out, 0, sizeof(*out));
    out->owner = NULL;

    if (PyObject_GetBuffer(obj, &out->view,
                           PyBUF_C_CONTIGUOUS | PyBUF_FORMAT | PyBUF_STRIDES) < 0) {
        PyErr_Clear();
        if (module_numpy == NULL) {
            PyErr_Format(PyExc_ValueError,
                         "expected a C-contiguous 2D buffer of coordinates, got %.200s",
                         Py_TYPE(obj)->tp_name);
            return -1;
        }
        /* Non-contiguous (or exotic) object: let numpy make a contiguous copy. */
        PyObject *copied = PyObject_CallMethod(module_numpy, "ascontiguousarray", "O", obj);
        if (copied == NULL)
            return -1;
        if (PyObject_GetBuffer(copied, &out->view,
                               PyBUF_C_CONTIGUOUS | PyBUF_FORMAT | PyBUF_STRIDES) < 0) {
            Py_DECREF(copied);
            return -1;
        }
        out->owner = copied;
    }

    if (out->view.ndim != 2 || out->view.shape[1] != 2) {
        PyErr_SetString(PyExc_ValueError,
                        "Trajectories should be in 2D with two coordinates per point");
        release_traj(out);
        return -1;
    }
    if (out->view.shape[0] < 1) {
        PyErr_SetString(PyExc_ValueError, "Trajectories should contain at least one point");
        release_traj(out);
        return -1;
    }
    if (out->view.format == NULL ||
        parse_format(out->view.format, &out->kind, &out->itemsize) < 0) {
        PyErr_Format(PyExc_TypeError,
                     "unsupported coordinate buffer format %.50s (supported: float64, "
                     "float32, int32, int64 and compatible integer types)",
                     out->view.format ? out->view.format : "NULL");
        release_traj(out);
        return -1;
    }
    out->n = out->view.shape[0];
    return 0;
}

/* ------------------------------------------------------------------ */
/* Prepared geometry                                                   */
/* ------------------------------------------------------------------ */

/*
 * One malloc block holding, in order:
 *   x[0..n-1], y[0..n-1], segl2[0..n-2], dpx[0..n-2], dpy[0..n-2]
 * all doubles; total count = 2*n + 3*(n-1) = 5*n - 3.
 */
typedef struct {
    Py_ssize_t n;
    double *block;
    double *x;
    double *y;
    double *segl2;
    double *dpx;
    double *dpy;
} TrajGeom;

static int geom_build(const TrajBuf *buf, TrajGeom *g)
{
    Py_ssize_t n = buf->n, i;
    Py_ssize_t count = 5 * n - 3;
    double *block;

    if (n < 1) {
        PyErr_SetString(PyExc_ValueError, "empty trajectory");
        return -1;
    }
    block = (double *)malloc((size_t)count * sizeof(double));
    if (block == NULL) {
        PyErr_NoMemory();
        return -1;
    }
    g->n = n;
    g->block = block;
    g->x = block;
    g->y = block + n;
    g->segl2 = block + 2 * n;
    g->dpx = block + 3 * n - 1;
    g->dpy = block + 4 * n - 2;

    for (i = 0; i < n; i++) {
        g->x[i] = traj_get(buf, i, 0);
        g->y[i] = traj_get(buf, i, 1);
    }
    for (i = 0; i < n - 1; i++) {
        double dx = g->x[i + 1] - g->x[i];
        double dy = g->y[i + 1] - g->y[i];
        g->dpx[i] = dx;
        g->dpy[i] = dy;
        /* dx*dx+dy*dy is exactly the square of the Cython eucl_dist result. */
        g->segl2[i] = dx * dx + dy * dy;
    }
    return 0;
}

/* Number of doubles a geometry of n points occupies in a shared arena. */
static inline Py_ssize_t geom_doubles(Py_ssize_t n)
{
    return 5 * n - 3;
}

/* Build geometry into a caller-owned arena at *cursor, advancing it. */
static int geom_build_arena(const TrajBuf *buf, TrajGeom *g, double **cursor)
{
    Py_ssize_t n = buf->n, i;
    double *block;

    if (n < 1) {
        PyErr_SetString(PyExc_ValueError, "empty trajectory");
        return -1;
    }
    block = *cursor;
    *cursor += geom_doubles(n);

    g->n = n;
    g->block = block;
    g->x = block;
    g->y = block + n;
    g->segl2 = block + 2 * n;
    g->dpx = block + 3 * n - 1;
    g->dpy = block + 4 * n - 2;

    for (i = 0; i < n; i++) {
        g->x[i] = traj_get(buf, i, 0);
        g->y[i] = traj_get(buf, i, 1);
    }
    for (i = 0; i < n - 1; i++) {
        double dx = g->x[i + 1] - g->x[i];
        double dy = g->y[i + 1] - g->y[i];
        g->dpx[i] = dx;
        g->dpy[i] = dy;
        g->segl2[i] = dx * dx + dy * dy;
    }
    return 0;
}

static void geom_free(TrajGeom *g)
{
    if (g->block != NULL) {
        free(g->block);
        g->block = NULL;
    }
}

/* Reusable DP scratch for the discrete Frechet kernel. */
typedef struct {
    double *buf;
    Py_ssize_t cap;     /* number of doubles held */
} Scratch;

static int scratch_ensure(Scratch *s, Py_ssize_t need)
{
    if (s->cap >= need)
        return 0;
    double *p = (double *)realloc(s->buf, (size_t)need * sizeof(double));
    if (p == NULL)
        return -1;
    s->buf = p;
    s->cap = need;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Numeric kernels (same values as the Cython implementations)         */
/* ------------------------------------------------------------------ */

/* Squared point-to-segment distance; mirrors point_to_seg in
 * basic_euclidean.pyx, keeping the same u thresholds and branch order. */
static inline double point_to_seg_sq(const TrajGeom *g, Py_ssize_t i,
                                     double px, double py)
{
    double p1x = g->x[i];
    double p1y = g->y[i];
    double segl2 = g->segl2[i];

    /* Same degenerate-segment test as the Cython point_to_seg. */
    if (g->x[i + 1] == p1x && g->y[i + 1] == p1y) {
        double dx = px - p1x;
        double dy = py - p1y;
        return dx * dx + dy * dy;
    }

    double dpx = g->dpx[i];
    double dpy = g->dpy[i];
    double u = (((px - p1x) * dpx) + ((py - p1y) * dpy)) / segl2;

    if (u < 0.00001 || u > 1.0) {
        double d1x = px - p1x;
        double d1y = py - p1y;
        double p2x = g->x[i + 1];
        double p2y = g->y[i + 1];
        double d2x = px - p2x;
        double d2y = py - p2y;
        return fmin(d1x * d1x + d1y * d1y, d2x * d2x + d2y * d2y);
    }
    double ix = p1x + u * dpx;
    double iy = p1y + u * dpy;
    double dx = px - ix;
    double dy = py - iy;
    return dx * dx + dy * dy;
}

/* Point-to-trajectory distance.  The 9e100 sentinel is kept in squared form
 * and squared back at the return; sqrt((9e100)^2) == 9e100 exactly, so the
 * single-point behaviour matches the Cython implementation. */
static inline double point_to_trajectory(const TrajGeom *g, double px, double py)
{
    Py_ssize_t i;
    double best_sq = 9e100 * 9e100;
    for (i = 0; i < g->n - 1; i++)
        best_sq = fmin(best_sq, point_to_seg_sq(g, i, px, py));
    return sqrt(best_sq);
}

static double e_spd(const TrajGeom *t1, const TrajGeom *t2)
{
    Py_ssize_t i;
    double spd = 0.0;
    for (i = 0; i < t1->n; i++)
        spd = spd + point_to_trajectory(t2, t1->x[i], t1->y[i]);
    return spd / (double)t1->n;
}

static int kernel_sspd(const TrajGeom *t1, const TrajGeom *t2,
                       Scratch *s, double *result)
{
    (void)s;
    *result = (e_spd(t1, t2) + e_spd(t2, t1)) / 2.0;
    return 0;
}

static double directed_hausdorff(const TrajGeom *t1, const TrajGeom *t2)
{
    Py_ssize_t i;
    double dh = 0.0;
    for (i = 0; i < t1->n; i++) {
        double d = point_to_trajectory(t2, t1->x[i], t1->y[i]);
        dh = fmax(d, dh);
    }
    return dh;
}

static int kernel_hausdorff(const TrajGeom *t1, const TrajGeom *t2,
                            Scratch *s, double *result)
{
    (void)s;
    *result = fmax(directed_hausdorff(t1, t2), directed_hausdorff(t2, t1));
    return 0;
}

/*
 * Discrete Frechet on squared distances: because squaring preserves the
 * ordering of non-negative doubles, every fmin/fmax picks the same cell the
 * distance-space recurrence picked, and the final sqrt restores its exact
 * value.  Two rolling rows keep memory at O(len(t1)) instead of O(n*m).
 */
static int kernel_discret_frechet(const TrajGeom *t0, const TrajGeom *t1,
                                  Scratch *s, double *result)
{
    Py_ssize_t n0 = t0->n;
    Py_ssize_t n1 = t1->n;
    Py_ssize_t width = n1 + 1;
    Py_ssize_t i, j;
    double *prev, *cur, *swap;

    if (scratch_ensure(s, width * 2) != 0)
        return -1;
    prev = s->buf;
    cur = s->buf + width;

    /* C[0, :] = INFINITY (C[0,0] stays 0 like the original np.zeros matrix) */
    for (j = 0; j < width; j++)
        prev[j] = INFINITY;
    prev[0] = 0.0;

    for (i = 1; i <= n0; i++) {
        double x0 = t0->x[i - 1];
        double y0 = t0->y[i - 1];
        cur[0] = INFINITY;  /* C[i, 0] */
        for (j = 1; j <= n1; j++) {
            double dx = x0 - t1->x[j - 1];
            double dy = y0 - t1->y[j - 1];
            double dsq = dx * dx + dy * dy;
            cur[j] = fmax(dsq, fmin(fmin(cur[j - 1], prev[j - 1]), prev[j]));
        }
        swap = prev;
        prev = cur;
        cur = swap;
    }
    *result = sqrt(prev[n1]);
    return 0;
}

typedef int (*pair_fn)(const TrajGeom *, const TrajGeom *, Scratch *, double *);

static pair_fn resolve_pair_fn(const char *metric)
{
    if (strcmp(metric, "sspd") == 0)
        return kernel_sspd;
    if (strcmp(metric, "hausdorff") == 0)
        return kernel_hausdorff;
    if (strcmp(metric, "discret_frechet") == 0)
        return kernel_discret_frechet;
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Persistent worker pool                                              */
/* ------------------------------------------------------------------ */

#define BATCH_CHUNK 8
/* Jobs below this estimated amount of work run inline; above it the worker
 * pool is woken up.  One work unit ~ one point-to-segment / DP-cell step. */
#define INLINE_WORK 40000
#define STACK_TRAJS 64
#define STACK_ARENA_DOUBLES 8192

typedef struct {
    const TrajGeom *A;
    const TrajGeom *B;
    Py_ssize_t na;
    Py_ssize_t nb;
    int triangle;             /* 1: pdist over A, upper triangle; 0: cdist A x B */
    const Py_ssize_t *starts; /* row-start table for triangle mode, NULL otherwise */
    pair_fn fn;
    double *out;
    Py_ssize_t total;
    atomic_long next;         /* lock-free chunk dispenser */
    atomic_int failed;
    atomic_int done;          /* workers finished with this generation */
} BatchJob;

typedef struct {
    pthread_t thread;
    Scratch scratch;
    unsigned long my_seq;     /* generation already processed by this worker */
} Worker;

typedef struct {
    Worker *workers;
    int nworkers;
    BatchJob *job;
    atomic_ulong seq;         /* dispatch generation; workers wake on change */
    atomic_int shutdown;
    int sleeping;             /* workers blocked on the condition variable */
    pthread_mutex_t lock;     /* only guards sleeping/wake/done */
    pthread_cond_t wake;
    pthread_cond_t done;
} Pool;

static Pool pool = {0};

static inline void pair_indices(BatchJob *job, Py_ssize_t k,
                                Py_ssize_t *pi, Py_ssize_t *pj)
{
    if (!job->triangle) {
        *pi = k / job->nb;
        *pj = k % job->nb;
        return;
    }
    /* upper triangle, row-major: (0,1),(0,2),...; starts[i] = i*(2n-i-1)/2 */
    Py_ssize_t lo = 0, hi = job->na - 1;
    while (lo < hi) {
        Py_ssize_t mid = lo + (hi - lo + 1) / 2;
        if (job->starts[mid] <= k)
            lo = mid;
        else
            hi = mid - 1;
    }
    *pi = lo;
    *pj = lo + 1 + (k - job->starts[lo]);
}

static void run_chunks(BatchJob *job, Scratch *scratch)
{
    Py_ssize_t start, end, k;
    for (;;) {
        start = atomic_fetch_add_explicit(&job->next, BATCH_CHUNK,
                                          memory_order_relaxed);
        if (start >= job->total)
            return;
        end = start + BATCH_CHUNK;
        if (end > job->total)
            end = job->total;

        for (k = start; k < end; k++) {
            Py_ssize_t i, j;
            double v;
            pair_indices(job, k, &i, &j);
            if (job->fn(&job->A[i], &job->B[j], scratch, &v) != 0) {
                atomic_store_explicit(&job->failed, 1, memory_order_relaxed);
                return;
            }
            job->out[k] = v;
        }
    }
}

#define TIGHT_SPINS 300    /* brief user-space spin to catch immediate redispatch */
#define YIELD_SPINS 4      /* handful of yields, then park on the condition variable */

static void *pool_worker_main(void *arg)
{
    Worker *w = (Worker *)arg;
    unsigned long tight = 0;
    int yields = 0;
    /* Join at the current generation so a lazily grown worker does not
     * re-run an already completed (and possibly freed) job. */
    w->my_seq = atomic_load_explicit(&pool.seq, memory_order_acquire);
    for (;;) {
        unsigned long seq = atomic_load_explicit(&pool.seq, memory_order_acquire);
        if (seq != w->my_seq) {
            BatchJob *job = pool.job;
            w->my_seq = seq;
            tight = 0;
            yields = 0;
            run_chunks(job, &w->scratch);
            atomic_fetch_add_explicit(&job->done, 1, memory_order_release);
            pthread_cond_signal(&pool.done);
            continue;
        }
        if (atomic_load_explicit(&pool.shutdown, memory_order_acquire))
            return NULL;

        /* Hybrid waiting: short user-space spin for fast turn-over, a brief
         * yield phase, then park so idle workers do not burn CPU. */
        if (tight < TIGHT_SPINS) {
            tight++;
        } else if (yields < YIELD_SPINS) {
            yields++;
            sched_yield();
        } else {
            pthread_mutex_lock(&pool.lock);
            /* Re-check under the lock; the dispatcher may have just posted. */
            if (atomic_load_explicit(&pool.seq, memory_order_acquire) == w->my_seq &&
                !atomic_load_explicit(&pool.shutdown, memory_order_acquire)) {
                pool.sleeping++;
                pthread_cond_signal(&pool.done);
                while (atomic_load_explicit(&pool.seq, memory_order_acquire) == w->my_seq &&
                       !atomic_load_explicit(&pool.shutdown, memory_order_acquire))
                    pthread_cond_wait(&pool.wake, &pool.lock);
                pool.sleeping--;
            }
            pthread_mutex_unlock(&pool.lock);
            tight = 0;
            yields = 0;
        }
    }
}

static void pool_shutdown(void)
{
    int i;
    if (pool.workers == NULL)
        return;
    pthread_mutex_lock(&pool.lock);
    atomic_store_explicit(&pool.shutdown, 1, memory_order_release);
    pthread_cond_broadcast(&pool.wake);
    pthread_mutex_unlock(&pool.lock);
    for (i = 0; i < pool.nworkers; i++) {
        pthread_join(pool.workers[i].thread, NULL);
        free(pool.workers[i].scratch.buf);
    }
    free(pool.workers);
    pool.workers = NULL;
    pool.nworkers = 0;
    pthread_mutex_destroy(&pool.lock);
    pthread_cond_destroy(&pool.wake);
    pthread_cond_destroy(&pool.done);
}

/* Fork safety: a forked child keeps the parent's mutex state but none of the
 * worker threads, so the inherited pool must be discarded and re-initialised. */
static void atfork_prepare(void)
{
    if (pool.workers != NULL)
        pthread_mutex_lock(&pool.lock);
}

static void atfork_parent(void)
{
    if (pool.workers != NULL)
        pthread_mutex_unlock(&pool.lock);
}

static void atfork_child(void)
{
    if (pool.workers == NULL)
        return;
    pthread_mutex_destroy(&pool.lock);
    pthread_cond_destroy(&pool.wake);
    pthread_cond_destroy(&pool.done);
    free(pool.workers);
    pool.workers = NULL;
    pool.nworkers = 0;
    pool.job = NULL;
    pool.sleeping = 0;
    atomic_store(&pool.seq, 0);
    atomic_store(&pool.shutdown, 0);
    pthread_mutex_init(&pool.lock, NULL);
    pthread_cond_init(&pool.wake, NULL);
    pthread_cond_init(&pool.done, NULL);
}

static int pool_ensure(int nworkers)
{
    int i;
    pthread_attr_t attr;
    long sc = sysconf(_SC_NPROCESSORS_ONLN);
    int capacity = (int)((sc < 1) ? 1 : sc);
    if (capacity > 64)
        capacity = 64;
    if (nworkers > capacity)
        nworkers = capacity;

    if (pool.workers != NULL) {
        /* Grow the parked fleet on demand; array storage stays fixed. */
        if (nworkers <= pool.nworkers)
            return 0;
    } else {
        pool.job = NULL;
        atomic_init(&pool.seq, 0);
        atomic_init(&pool.shutdown, 0);
        pool.sleeping = 0;
        pool.nworkers = 0;
        if (pthread_mutex_init(&pool.lock, NULL) != 0 ||
            pthread_cond_init(&pool.wake, NULL) != 0 ||
            pthread_cond_init(&pool.done, NULL) != 0)
            return -1;
        pool.workers = (Worker *)calloc((size_t)capacity, sizeof(Worker));
        if (pool.workers == NULL)
            return -1;
    }

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    for (i = pool.nworkers; i < nworkers; i++) {
        if (pthread_create(&pool.workers[i].thread, &attr,
                           pool_worker_main, &pool.workers[i]) != 0) {
            pthread_attr_destroy(&attr);
            return -1;  /* existing workers keep serving with a smaller fleet */
        }
        pool.nworkers++;
    }
    pthread_attr_destroy(&attr);

    /* Wait until the whole fleet has reached its sleeping state. */
    pthread_mutex_lock(&pool.lock);
    while (pool.sleeping < pool.nworkers)
        pthread_cond_wait(&pool.done, &pool.lock);
    pthread_mutex_unlock(&pool.lock);
    return 0;
}

/* Target amount of work per participating thread; smaller batches use
 * fewer threads so tiny jobs are not oversubscribed. */
#define WORK_PER_THREAD 40000

static int resolve_worker_count(Py_ssize_t total, Py_ssize_t requested,
                                Py_ssize_t est_work)
{
    long ncpu;
    int n;
    if (requested > 0)
        n = (int)requested;
    else {
        const char *env = getenv("TRAJ_DIST_NUM_THREADS");
        if (env != NULL && *env != '\0') {
            n = atoi(env);
        } else {
            long sc = sysconf(_SC_NPROCESSORS_ONLN);
            ncpu = (sc < 1) ? 1 : sc;
            n = (int)ncpu;
        }
        /* Adapt the default pool size to the amount of work available. */
        int by_work = (int)((est_work + WORK_PER_THREAD - 1) / WORK_PER_THREAD);
        if (by_work < n)
            n = by_work;
    }
    if (n < 1)
        n = 1;
    if ((Py_ssize_t)n > total)
        n = (int)total;
    if (n > 64)
        n = 64;
    return n;
}

/* ------------------------------------------------------------------ */
/* Output containers                                                   */
/* ------------------------------------------------------------------ */

/* Build a zero-filled float64 output container; numpy ndarray when numpy is
 * importable, array.array as a stdlib-only fallback (flattened in 2D mode). */
static PyObject *make_output(Py_ssize_t *dims, int ndim)
{
    Py_ssize_t total = 1, k;
    for (k = 0; k < ndim; k++)
        total *= dims[k];

    if (module_numpy != NULL) {
        PyObject *zeros = PyObject_GetAttrString(module_numpy, "zeros");
        PyObject *shape, *result;
        if (zeros == NULL)
            return NULL;
        shape = PyTuple_New(ndim);
        if (shape == NULL) {
            Py_DECREF(zeros);
            return NULL;
        }
        for (k = 0; k < ndim; k++)
            PyTuple_SET_ITEM(shape, k, PyLong_FromSsize_t(dims[k]));
        result = PyObject_CallFunction(zeros, "Os", shape, "float64");
        Py_DECREF(shape);
        Py_DECREF(zeros);
        return result;
    } else {
        PyObject *array_mod = PyImport_ImportModule("array");
        PyObject *array_type, *blank, *result;
        if (array_mod == NULL)
            return NULL;
        array_type = PyObject_GetAttrString(array_mod, "array");
        Py_DECREF(array_mod);
        if (array_type == NULL)
            return NULL;
        blank = PyBytes_FromStringAndSize(NULL, total * (Py_ssize_t)sizeof(double));
        if (blank == NULL) {
            Py_DECREF(array_type);
            return NULL;
        }
        result = PyObject_CallFunctionObjArgs(array_type,
                                              PyUnicode_FromString("d"), blank, NULL);
        Py_DECREF(blank);
        Py_DECREF(array_type);
        return result;
    }
}

/* ------------------------------------------------------------------ */
/* Batch scheduling                                                    */
/* ------------------------------------------------------------------ */

/* Estimated unit steps for one pair: sspd/hausdorff walk both directions
 * (~2*n*m segment tests), discrete Frechet does one n*m DP sweep. */
static Py_ssize_t estimate_work(const TrajGeom *A, Py_ssize_t na,
                                const TrajGeom *B, Py_ssize_t nb,
                                int triangle, pair_fn fn)
{
    Py_ssize_t i, j;
    Py_ssize_t factor = (fn == kernel_discret_frechet) ? 1 : 2;
    if (!triangle) {
        Py_ssize_t sa = 0, sb = 0;
        for (i = 0; i < na; i++)
            sa += A[i].n;
        for (j = 0; j < nb; j++)
            sb += B[j].n;
        return factor * sa * sb;
    }
    Py_ssize_t sum_n = 0, sum_n2 = 0;
    for (i = 0; i < na; i++) {
        sum_n += A[i].n;
        sum_n2 += A[i].n * A[i].n;
    }
    return factor * (sum_n * sum_n - sum_n2) / 2;
}

static PyObject *run_batch(const TrajGeom *A, Py_ssize_t na,
                           const TrajGeom *B, Py_ssize_t nb,
                           int triangle, pair_fn fn, Py_ssize_t requested_threads)
{
    Py_ssize_t total, k;
    Py_ssize_t stack_starts[STACK_TRAJS];
    Py_ssize_t *starts = NULL;
    Py_ssize_t dims[2];
    Py_ssize_t est_work;
    int ndim, nthreads;
    PyObject *output;
    Py_buffer out_view;
    BatchJob job;
    Scratch main_scratch = {NULL, 0};

    main_scratch.buf = NULL;
    main_scratch.cap = 0;

    if (triangle) {
        total = na * (na - 1) / 2;
        dims[0] = total;
        ndim = 1;
        if (na >= 2) {
            starts = (na <= STACK_TRAJS) ? stack_starts
                                         : (Py_ssize_t *)malloc((size_t)na * sizeof(Py_ssize_t));
            if (starts == NULL)
                return PyErr_NoMemory();
            for (k = 0; k < na; k++)
                starts[k] = k * (2 * na - k - 1) / 2;
        }
    } else {
        total = na * nb;
        dims[0] = na;
        dims[1] = nb;
        ndim = 2;
    }

    est_work = estimate_work(A, na, B, nb, triangle, fn);
    output = make_output(dims, ndim);
    if (output == NULL) {
        free(starts);
        return NULL;
    }
    if (PyObject_GetBuffer(output, &out_view, PyBUF_C_CONTIGUOUS | PyBUF_WRITABLE) < 0) {
        Py_DECREF(output);
        free(starts);
        return NULL;
    }

    if (total == 0) {
        PyBuffer_Release(&out_view);
        free(starts);
        return output;
    }

    job.A = A;
    job.B = B;
    job.na = na;
    job.nb = nb;
    job.triangle = triangle;
    job.starts = starts;
    job.fn = fn;
    job.out = (double *)out_view.buf;
    job.total = total;
    atomic_init(&job.next, 0);
    atomic_init(&job.failed, 0);
    atomic_init(&job.done, 0);

    nthreads = resolve_worker_count(total, requested_threads, est_work);
    if (nthreads <= 1 || est_work <= INLINE_WORK) {
        /* Small job or single core: run inline, no thread wake-up cost. */
        PyThreadState *save = PyEval_SaveThread();
        run_chunks(&job, &main_scratch);
        PyEval_RestoreThread(save);
    } else {
        int nworkers = nthreads - 1;  /* main thread also works */
        if (pool_ensure(nworkers) != 0) {
            /* Pool unavailable: fall back to inline instead of failing. */
            PyThreadState *save = PyEval_SaveThread();
            run_chunks(&job, &main_scratch);
            PyEval_RestoreThread(save);
        } else {
            PyThreadState *save = PyEval_SaveThread();

            /* Release-ordered publish: the job pointer store is visible to
             * any worker that observes the new generation. */
            pool.job = &job;
            atomic_fetch_add_explicit(&pool.seq, 1, memory_order_release);

            /* Every fleet worker observes the generation; workers that find
             * no remaining chunks return immediately, so accounting stays
             * exact (one completion per worker per generation). */
            pthread_mutex_lock(&pool.lock);
            pthread_cond_broadcast(&pool.wake);
            pthread_mutex_unlock(&pool.lock);

            run_chunks(&job, &main_scratch);  /* main thread participates */

            /* Wait for the whole parked fleet of this generation. */
            pthread_mutex_lock(&pool.lock);
            while (atomic_load_explicit(&job.done, memory_order_acquire) < pool.nworkers)
                pthread_cond_wait(&pool.done, &pool.lock);
            pthread_mutex_unlock(&pool.lock);

            PyEval_RestoreThread(save);
        }
    }

    if (starts != NULL && starts != stack_starts)
        free(starts);
    free(main_scratch.buf);
    PyBuffer_Release(&out_view);
    if (atomic_load_explicit(&job.failed, memory_order_acquire)) {
        Py_DECREF(output);
        PyErr_NoMemory();
        return NULL;
    }
    return output;
}

static int metric_id_from_string(PyObject *metric_obj, const char **out)
{
    const char *s = PyUnicode_AsUTF8(metric_obj);
    if (s == NULL)
        return -1;
    if (strcmp(s, "sspd") != 0 && strcmp(s, "hausdorff") != 0 &&
        strcmp(s, "discret_frechet") != 0) {
        PyErr_Format(PyExc_ValueError,
                     "unknown metric '%s' (expected 'sspd', 'hausdorff' or 'discret_frechet')",
                     s);
        return -1;
    }
    *out = s;
    return 0;
}

static int acquire_all(PyObject *seq, Py_ssize_t n, TrajBuf *bufs)
{
    Py_ssize_t i;
    for (i = 0; i < n; i++) {
        if (acquire_traj(PySequence_Fast_GET_ITEM(seq, i), &bufs[i]) < 0) {
            while (i > 0)
                release_traj(&bufs[i - 1]);
            return -1;
        }
    }
    return 0;
}

static int build_geom_list(TrajBuf *bufs, Py_ssize_t n, TrajGeom *geoms, double *arena)
{
    Py_ssize_t i;
    double *cursor = arena;
    for (i = 0; i < n; i++) {
        if (geom_build_arena(&bufs[i], &geoms[i], &cursor) < 0)
            return -1;
    }
    return 0;
}

static void release_bufs(TrajBuf *bufs, Py_ssize_t n)
{
    Py_ssize_t i;
    for (i = 0; i < n; i++)
        release_traj(&bufs[i]);
}

static Py_ssize_t arena_doubles(TrajBuf *bufs, Py_ssize_t n)
{
    Py_ssize_t i, total = 0;
    for (i = 0; i < n; i++)
        total += geom_doubles(bufs[i].n);
    return total;
}

/* ------------------------------------------------------------------ */
/* Module level functions                                              */
/* ------------------------------------------------------------------ */

static PyObject *py_cdist_batch(PyObject *self, PyObject *args, PyObject *kwargs)
{
    PyObject *list1, *list2, *metric_obj;
    static char *kwlist[] = {"", "", "metric", "num_threads", NULL};
    Py_ssize_t requested = -1;
    const char *metric;
    pair_fn fn;
    Py_ssize_t n1, n2;
    TrajBuf *bufs1 = NULL, *bufs2 = NULL;
    TrajGeom *geoms1 = NULL, *geoms2 = NULL;
    double *arena1 = NULL, *arena2 = NULL;
    PyObject *result = NULL;

    (void)self;
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "OOO|n", kwlist,
                                     &list1, &list2, &metric_obj, &requested))
        return NULL;
    if (metric_id_from_string(metric_obj, &metric) < 0)
        return NULL;
    fn = resolve_pair_fn(metric);

    list1 = PySequence_Fast(list1, "first argument must be a sequence of trajectories");
    list2 = PySequence_Fast(list2, "second argument must be a sequence of trajectories");
    if (list1 == NULL || list2 == NULL) {
        Py_XDECREF(list1);
        Py_XDECREF(list2);
        return NULL;
    }
    n1 = PySequence_Fast_GET_SIZE(list1);
    n2 = PySequence_Fast_GET_SIZE(list2);

    /* Stack storage for the typical small micro-batch; heap only beyond it. */
    TrajBuf sb1[STACK_TRAJS], sb2[STACK_TRAJS];
    TrajGeom sg1[STACK_TRAJS], sg2[STACK_TRAJS];
    double sa1[STACK_ARENA_DOUBLES], sa2[STACK_ARENA_DOUBLES];

    bufs1 = (n1 <= STACK_TRAJS) ? sb1 : (TrajBuf *)calloc((size_t)n1, sizeof(TrajBuf));
    bufs2 = (n2 <= STACK_TRAJS) ? sb2 : (TrajBuf *)calloc((size_t)n2, sizeof(TrajBuf));
    geoms1 = (n1 <= STACK_TRAJS) ? sg1 : (TrajGeom *)calloc((size_t)n1, sizeof(TrajGeom));
    geoms2 = (n2 <= STACK_TRAJS) ? sg2 : (TrajGeom *)calloc((size_t)n2, sizeof(TrajGeom));
    if (bufs1 == NULL || bufs2 == NULL || geoms1 == NULL || geoms2 == NULL) {
        if (bufs1 != sb1) free(bufs1);
        if (bufs2 != sb2) free(bufs2);
        if (geoms1 != sg1) free(geoms1);
        if (geoms2 != sg2) free(geoms2);
        Py_DECREF(list1); Py_DECREF(list2);
        return PyErr_NoMemory();
    }

    if (acquire_all(list1, n1, bufs1) == 0 &&
        acquire_all(list2, n2, bufs2) == 0) {
        Py_ssize_t need1 = arena_doubles(bufs1, n1);
        Py_ssize_t need2 = arena_doubles(bufs2, n2);
        arena1 = (need1 <= STACK_ARENA_DOUBLES) ? sa1
                 : (double *)malloc((size_t)need1 * sizeof(double));
        arena2 = (need2 <= STACK_ARENA_DOUBLES) ? sa2
                 : (double *)malloc((size_t)need2 * sizeof(double));
        if ((need1 == 0 || arena1 != NULL) && (need2 == 0 || arena2 != NULL)) {
            build_geom_list(bufs1, n1, geoms1, arena1);
            build_geom_list(bufs2, n2, geoms2, arena2);
            result = run_batch(geoms1, n1, geoms2, n2, 0, fn, requested);
        } else {
            PyErr_NoMemory();
        }
    }

    if (arena2 != sa2) free(arena2);
    if (arena1 != sa1) free(arena1);
    release_bufs(bufs2, n2);
    release_bufs(bufs1, n1);
    if (bufs1 != sb1) free(bufs1);
    if (bufs2 != sb2) free(bufs2);
    if (geoms1 != sg1) free(geoms1);
    if (geoms2 != sg2) free(geoms2);
    Py_DECREF(list1);
    Py_DECREF(list2);
    return result;
}

static PyObject *py_pdist_batch(PyObject *self, PyObject *args, PyObject *kwargs)
{
    PyObject *list, *metric_obj;
    static char *kwlist[] = {"", "metric", "num_threads", NULL};
    Py_ssize_t requested = -1;
    const char *metric;
    pair_fn fn;
    Py_ssize_t n;
    TrajBuf *bufs = NULL;
    TrajGeom *geoms = NULL;
    double *arena = NULL;
    PyObject *result = NULL;

    (void)self;
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "OO|n", kwlist,
                                     &list, &metric_obj, &requested))
        return NULL;
    if (metric_id_from_string(metric_obj, &metric) < 0)
        return NULL;
    fn = resolve_pair_fn(metric);

    list = PySequence_Fast(list, "argument must be a sequence of trajectories");
    if (list == NULL)
        return NULL;
    n = PySequence_Fast_GET_SIZE(list);

    TrajBuf sbufs[STACK_TRAJS];
    TrajGeom sgeoms[STACK_TRAJS];
    double sarena[STACK_ARENA_DOUBLES];

    bufs = (n <= STACK_TRAJS) ? sbufs : (TrajBuf *)calloc((size_t)n, sizeof(TrajBuf));
    geoms = (n <= STACK_TRAJS) ? sgeoms : (TrajGeom *)calloc((size_t)n, sizeof(TrajGeom));
    if (bufs == NULL || geoms == NULL) {
        if (bufs != sbufs) free(bufs);
        if (geoms != sgeoms) free(geoms);
        Py_DECREF(list);
        return PyErr_NoMemory();
    }

    if (acquire_all(list, n, bufs) == 0) {
        Py_ssize_t need = arena_doubles(bufs, n);
        arena = (need <= STACK_ARENA_DOUBLES) ? sarena
                : (double *)malloc((size_t)need * sizeof(double));
        if (need == 0 || arena != NULL) {
            build_geom_list(bufs, n, geoms, arena);
            result = run_batch(geoms, n, geoms, n, 1, fn, requested);
        } else {
            PyErr_NoMemory();
        }
    }

    if (arena != sarena) free(arena);
    release_bufs(bufs, n);
    if (bufs != sbufs) free(bufs);
    if (geoms != sgeoms) free(geoms);
    Py_DECREF(list);
    return result;
}

static PyObject *pair_wrapper(PyObject *args, pair_fn fn)
{
    PyObject *o1, *o2;
    TrajBuf b1, b2;
    TrajGeom g1, g2;
    Scratch scratch = {NULL, 0};
    double value = 0.0;
    int rc;
    PyThreadState *save;

    if (!PyArg_UnpackTuple(args, "distance", 2, 2, &o1, &o2))
        return NULL;
    memset(&g1, 0, sizeof(g1));
    memset(&g2, 0, sizeof(g2));
    if (acquire_traj(o1, &b1) < 0)
        return NULL;
    if (acquire_traj(o2, &b2) < 0) {
        release_traj(&b1);
        return NULL;
    }
    if (geom_build(&b1, &g1) < 0) {
        release_traj(&b1);
        release_traj(&b2);
        return NULL;
    }
    if (geom_build(&b2, &g2) < 0) {
        geom_free(&g1);
        release_traj(&b1);
        release_traj(&b2);
        return NULL;
    }

    save = PyEval_SaveThread();
    rc = fn(&g1, &g2, &scratch, &value);
    PyEval_RestoreThread(save);

    free(scratch.buf);
    geom_free(&g1);
    geom_free(&g2);
    release_traj(&b1);
    release_traj(&b2);
    if (rc != 0)
        return PyErr_NoMemory();
    return PyFloat_FromDouble(value);
}

static PyObject *py_sspd(PyObject *self, PyObject *args)
{
    (void)self;
    return pair_wrapper(args, kernel_sspd);
}

static PyObject *py_hausdorff(PyObject *self, PyObject *args)
{
    (void)self;
    return pair_wrapper(args, kernel_hausdorff);
}

static PyObject *py_discret_frechet(PyObject *self, PyObject *args)
{
    (void)self;
    return pair_wrapper(args, kernel_discret_frechet);
}

static PyMethodDef fastdist_methods[] = {
    {"c_e_sspd", (PyCFunction)py_sspd, METH_VARARGS,
     "Symmetrized segment-path distance between two n x 2 trajectories."},
    {"c_e_hausdorff", (PyCFunction)py_hausdorff, METH_VARARGS,
     "Hausdorff distance between two n x 2 trajectories."},
    {"c_discret_frechet", (PyCFunction)py_discret_frechet, METH_VARARGS,
     "Discrete Frechet distance between two n x 2 trajectories."},
    {"cdist_batch", (PyCFunction)py_cdist_batch, METH_VARARGS | METH_KEYWORDS,
     "Distance matrix between two sequences of trajectories."},
    {"pdist_batch", (PyCFunction)py_pdist_batch, METH_VARARGS | METH_KEYWORDS,
     "Condensed upper-triangle pairwise distances within one sequence."},
    {NULL, NULL, 0, NULL}
};

static struct PyModuleDef fastdistmodule = {
    PyModuleDef_HEAD_INIT,
    "traj_dist.cydist.fastdist",
    "Fast dtype-agnostic euclidean trajectory distance kernels.",
    -1,
    fastdist_methods,
    NULL, NULL, NULL, NULL
};

PyMODINIT_FUNC PyInit_fastdist(void)
{
    PyObject *m = PyModule_Create(&fastdistmodule);
    if (m == NULL)
        return NULL;
    module_numpy = PyImport_ImportModule("numpy");
    if (module_numpy == NULL)
        PyErr_Clear();  /* stdlib-only fallback for batch output containers */
    Py_AtExit(pool_shutdown);
    pthread_atfork(atfork_prepare, atfork_parent, atfork_child);
    PyModule_AddIntConstant(m, "METRIC_SSPD", 0);
    PyModule_AddIntConstant(m, "METRIC_HAUSDORFF", 1);
    PyModule_AddIntConstant(m, "METRIC_DISCRET_FRECHET", 2);
    return m;
}
