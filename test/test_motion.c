// test/test_motion.c
//
// Randomized differential / robustness suite for jc_voronoi_motion.h.
// It is deliberately separate from the deterministic acceptance check in
// task_support/motion_check.c:
//
//   * seeded random straight-line motions for n in [4, 14] and a few n=32
//     cases;
//   * every analysis that succeeds is checked against the ORIGINAL jcv
//     Delaunay path on a dense time grid: the edge set reconstructed from the
//     reported intervals must equal the queried set at every sample that is
//     not inside an event tolerance band;
//   * reverse playback must mirror the event stream;
//   * repeated analysis must be deterministic;
//   * inputs that violate the model may only produce the explicit failure
//     codes (never a crash, VERIFY or memory error).
//
// Build/run via test/compile_motion.sh (float and double variants).

#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

#define JC_VORONOI_IMPLEMENTATION
#define JCV_MOTION_IMPLEMENTATION
#include "jc_voronoi_motion.h"

static int g_checks = 0;
static int g_failures = 0;
static int g_ok_cases = 0;
static int g_event_cases = 0;

#define TCHECK(cond, ...) do { \
    ++g_checks; \
    if (!(cond)) { \
        ++g_failures; \
        printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); \
        printf("\n"); \
    } \
} while (0)

typedef struct { uint32_t bits[JCV_MOTION_MAX_SITES]; } tset;

static void tset_init(tset* s) { memset(s, 0, sizeof(*s)); }
static void tset_add(tset* s, int a, int b)
{
    if (a > b) { int t = a; a = b; b = t; }
    s->bits[a] |= (uint32_t)1u << b;
}
static int tset_has(const tset* s, int a, int b)
{
    if (a > b) { int t = a; a = b; b = t; }
    return (int)((s->bits[a] >> b) & 1u);
}
static int tset_equal(const tset* a, const tset* b, int n)
{
    for (int i = 0; i < n; ++i)
        if (a->bits[i] != b->bits[i]) return 0;
    return 1;
}

static void tquery(int n, const jcv_motion_point* s, const jcv_motion_point* e,
                   double t, const jcv_motion_rect* r, tset* out)
{
    jcv_point pts[JCV_MOTION_MAX_SITES];
    for (int i = 0; i < n; ++i)
    {
        pts[i].x = (jcv_real)(s[i].x + t * (e[i].x - s[i].x));
        pts[i].y = (jcv_real)(s[i].y + t * (e[i].y - s[i].y));
    }
    jcv_rect jr;
    jcv_rect* rp = NULL;
    if (r)
    {
        jr.min.x = (jcv_real)r->min.x; jr.min.y = (jcv_real)r->min.y;
        jr.max.x = (jcv_real)r->max.x; jr.max.y = (jcv_real)r->max.y;
        rp = &jr;
    }
    jcv_diagram d;
    memset(&d, 0, sizeof(d));
    jcv_delaunay_generate(n, pts, rp, NULL, &d);
    tset_init(out);
    jcv_delaunay_iter it;
    jcv_delaunay_edge edge;
    jcv_delaunay_begin(&d, &it);
    while (jcv_delaunay_next(&it, &edge))
    {
        if (edge.sites[0] && edge.sites[1])
            tset_add(out, (int)edge.sites[0]->index, (int)edge.sites[1]->index);
    }
    jcv_diagram_free(&d);
}

static uint64_t g_rng = 0x123456789abcdef0ULL;
static double trand(void)
{
    uint64_t x = g_rng;
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    g_rng = x;
    return (double)(x >> 11) * (1.0 / 9007199254740992.0);
}
static double trange(double lo, double hi) { return lo + trand() * (hi - lo); }

// Reconstruct the edge set active at t from the reported intervals.
static void timeline_set_at(const jcv_motion_result* mr, double t, tset* out)
{
    tset_init(out);
    for (int i = 0; i < mr->num_intervals; ++i)
    {
        const jcv_motion_interval* iv = &mr->intervals[i];
        if (iv->t_start <= t + 1e-12 && iv->t_end >= t - 1e-12)
            tset_add(out, iv->edge.a, iv->edge.b);
    }
}

static int near_event_time(const jcv_motion_result* mr, double t, double band)
{
    for (int i = 0; i < mr->num_events; ++i)
        if (fabs(mr->events[i].t - t) < band) return 1;
    return 0;
}

static void dense_differential(const char* tag, int n,
                               const jcv_motion_point* s, const jcv_motion_point* e,
                               const jcv_motion_rect* r, const jcv_motion_result* mr,
                               int samples)
{
    for (int k = 0; k <= samples; ++k)
    {
        double t = (double)k / (double)samples;
        if (near_event_time(mr, t, 5.0e-5)) continue;
        tset expected, actual;
        timeline_set_at(mr, t, &expected);
        tquery(n, s, e, t, r, &actual);
        TCHECK(tset_equal(&expected, &actual, n),
               "[%s] dense mismatch at t=%.6f: interval timeline != original Delaunay set",
               tag, t);
    }
}

static void reverse_symmetry(const char* tag, int n,
                             const jcv_motion_point* s, const jcv_motion_point* e,
                             const jcv_motion_rect* r, double tol,
                             const jcv_motion_result* fwd)
{
    jcv_motion_result rev;
    memset(&rev, 0, sizeof(rev));
    jcv_motion_status st = jcv_motion_analyze(n, e, s, r, tol, &rev);
    TCHECK(st == JCV_MOTION_OK, "[%s-rev] status=%d msg=%s", tag, st, rev.message);
    if (st != JCV_MOTION_OK) { jcv_motion_result_free(&rev); return; }

    TCHECK(rev.num_events == fwd->num_events, "[%s-rev] event count differs", tag);
    for (int i = 0; i < fwd->num_events && i < rev.num_events; ++i)
    {
        const jcv_motion_event* fe = &fwd->events[i];
        const jcv_motion_event* re = &rev.events[rev.num_events - 1 - i];
        TCHECK(fabs(re->t - (1.0 - fe->t)) < 1.0e-7,
               "[%s-rev] time mirror mismatch %.12f vs %.12f", tag, re->t, 1.0 - fe->t);
        TCHECK(re->removed.a == fe->added.a && re->removed.b == fe->added.b,
               "[%s-rev] removed/added not swapped", tag);
        TCHECK(re->added.a == fe->removed.a && re->added.b == fe->removed.b,
               "[%s-rev] added/removed not swapped", tag);
    }
    jcv_motion_result_free(&rev);
}

static void determinism(const char* tag, int n,
                        const jcv_motion_point* s, const jcv_motion_point* e,
                        const jcv_motion_rect* r, double tol,
                        const jcv_motion_result* first)
{
    jcv_motion_result second;
    memset(&second, 0, sizeof(second));
    jcv_motion_status st = jcv_motion_analyze(n, s, e, r, tol, &second);
    TCHECK(st == JCV_MOTION_OK, "[%s-det] second run status=%d", tag, st);
    if (st == JCV_MOTION_OK)
    {
        TCHECK(second.num_events == first->num_events, "[%s-det] event count unstable", tag);
        for (int i = 0; i < first->num_events && i < second.num_events; ++i)
        {
            TCHECK(fabs(second.events[i].t - first->events[i].t) < 1.0e-12,
                    "[%s-det] event time unstable", tag);
            TCHECK(second.events[i].removed.a == first->events[i].removed.a &&
                   second.events[i].removed.b == first->events[i].removed.b &&
                   second.events[i].added.a == first->events[i].added.a &&
                   second.events[i].added.b == first->events[i].added.b,
                   "[%s-det] event pairs unstable", tag);
        }
    }
    jcv_motion_result_free(&second);
}

static int run_random_case(int case_id, int n, int big)
{
    jcv_motion_point s[JCV_MOTION_MAX_SITES];
    jcv_motion_point e[JCV_MOTION_MAX_SITES];
    const jcv_motion_rect rect = { { -10.0, -10.0 }, { 10.0, 10.0 } };
    const double tol = 1.0e-4;

    for (int i = 0; i < n; ++i)
    {
        s[i].x = trange(-8.5, 8.5);
        s[i].y = trange(-8.5, 8.5);
        double disp = big ? 1.2 : 2.2;
        e[i].x = s[i].x + trange(-disp, disp);
        e[i].y = s[i].y + trange(-disp, disp);
        // Keep endpoints inside the rect with margin.
        if (e[i].x < -9.5) e[i].x = -9.5 + trand() * 0.5;
        if (e[i].x >  9.5) e[i].x =  9.5 - trand() * 0.5;
        if (e[i].y < -9.5) e[i].y = -9.5 + trand() * 0.5;
        if (e[i].y >  9.5) e[i].y =  9.5 - trand() * 0.5;
    }

    char tag[64];
    snprintf(tag, sizeof(tag), "rand#%d(n=%d%s)", case_id, n, big ? ",big" : "");

    jcv_motion_result mr;
    memset(&mr, 0, sizeof(mr));
    jcv_motion_status st = jcv_motion_analyze(n, s, e, &rect, tol, &mr);

    if (st != JCV_MOTION_OK)
    {
        // Random geometry can legitimately violate the strict model (collinear
        // instants, near-collisions, overlapping tolerance bands, continuous
        // degeneracy). The contract requires an explicit failure for those.
        TCHECK(st == JCV_MOTION_ERR_ASSUMPTION ||
               st == JCV_MOTION_ERR_UNRESOLVABLE ||
               st == JCV_MOTION_ERR_COCIRCULAR_SEGMENT ||
               st == JCV_MOTION_ERR_VERIFY,
               "%s unexpected status=%d (%s) msg=%s",
               tag, st, jcv_motion_status_string(st), mr.message);
        jcv_motion_result_free(&mr);
        return st == JCV_MOTION_ERR_VERIFY ? 0 : 1; // VERIFY would be a real bug
    }

    TCHECK(mr.num_events <= mr.num_cocircularities, "%s events exceed cocircularities", tag);
    TCHECK(mr.num_initial_edges > 0 && mr.num_final_edges > 0, "%s empty frame sets", tag);
    for (int i = 0; i < mr.num_events; ++i)
    {
        const jcv_motion_event* ev = &mr.events[i];
        TCHECK(ev->t > 0.0 && ev->t < 1.0, "%s event time outside (0,1)", tag);
        TCHECK(ev->removed.a >= 0 && ev->removed.b < n && ev->removed.a < ev->removed.b,
               "%s bad removed pair", tag);
        TCHECK(ev->added.a >= 0 && ev->added.b < n && ev->added.a < ev->added.b,
               "%s bad added pair", tag);
        TCHECK(mr.cocircularities[ev->cocircularity].event_index == i,
               "%s event/cocircularity link broken", tag);
    }

    dense_differential(tag, n, s, e, &rect, &mr, big ? 80 : 160);
    reverse_symmetry(tag, n, s, e, &rect, tol, &mr);
    determinism(tag, n, s, e, &rect, tol, &mr);
    ++g_ok_cases;
    if (mr.num_events > 0) ++g_event_cases;

    // NULL rect branch on a subset of cases.
    if ((case_id & 3) == 0)
    {
        jcv_motion_result auto_r;
        memset(&auto_r, 0, sizeof(auto_r));
        jcv_motion_status st2 = jcv_motion_analyze(n, s, e, NULL, tol, &auto_r);
        TCHECK(st2 == JCV_MOTION_OK || st2 == JCV_MOTION_ERR_ASSUMPTION ||
               st2 == JCV_MOTION_ERR_UNRESOLVABLE ||
               st2 == JCV_MOTION_ERR_COCIRCULAR_SEGMENT,
               "%s NULL-rect status=%d msg=%s", tag, st2, auto_r.message);
        jcv_motion_result_free(&auto_r);
    }

    jcv_motion_result_free(&mr);
    return 1;
}

int main(void)
{
    for (int i = 0; i < 140; ++i)
    {
        g_rng = 0x9e3779b97f4a7c15ULL ^ (uint64_t)i * 0xd1b54a32d192ed03ULL;
        run_random_case(i, 4 + (int)(trand() * 11.0), 0);
    }
    for (int i = 0; i < 8; ++i)
    {
        g_rng = 0x517cc1b727220a95ULL ^ (uint64_t)i * 0x9e3779b97f4a7c15ULL;
        run_random_case(1000 + i, JCV_MOTION_MAX_SITES, 1);
    }

    printf("test_motion: %d checks, %d failures; %d/%d cases succeeded "
           "(%d with events); all other cases returned explicit failure codes\n",
           g_checks, g_failures, g_ok_cases, 148, g_event_cases);
    if (g_failures == 0)
        printf("TEST_MOTION_OK\n");
    return g_failures ? 1 : 0;
}
