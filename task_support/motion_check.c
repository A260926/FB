// task_support/motion_check.c
//
// Acceptance / verification program for the jc_voronoi motion event API
// (src/jc_voronoi_motion.h). It uses ONLY the public C API of both headers
// (plus the single-header implementation inclusion) and independently calls
// the original jcv Delaunay / Voronoi entries to cross-check every segment.
//
// Fixed trajectories (all coordinates in double, normalized time [0,1],
// common rectangle [-8,8]^2 unless noted):
//
//   A  single flip ............ n=4, one site crosses a circle once
//                              event t = 3/7, diagonals (0,1) <-> (2,3)
//   B  two close swaps ........ n=4, same quadruple crosses a short chord
//                              twice at t ~= 0.49473 / 0.50527 (gap 0.0105),
//                              the middle diagonal is a narrow-lived edge
//   C  tangent cocircularity .. n=4, mover runs along the circle tangent at
//                              t=0.5: one double-root cocircularity, NO event
//   F  blocked cocircularity .. n=5, outer square cocircular at t=0.5 while
//                              an interior site sits inside the circle:
//                              one cocircularity, NO adjacency event
//
// Plus reverse playback symmetry, original-path checks on both sides of every
// event window, and explicit failure cases (continuous cocircular segment,
// site collision, whole/transient triple collinearity, rectangle violation,
// unresolvable tolerance overlap, bad arguments).

#include <stdio.h>
#include <math.h>
#include <string.h>

#define JC_VORONOI_IMPLEMENTATION
#define JCV_MOTION_IMPLEMENTATION
#include "jc_voronoi_motion.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...) do { \
    ++g_checks; \
    if (!(cond)) { \
        ++g_failures; \
        printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); \
        printf("\n"); \
    } \
} while (0)

static int pair_key(int a, int b)
{
    if (a > b) { int t = a; a = b; b = t; }
    return a * 32 + b;
}

/* ---- independent static queries through the ORIGINAL jcv entry ---------- */

typedef struct
{
    uint32_t bits[JCV_MOTION_MAX_SITES];
} tc_set;

static void tc_set_init(tc_set* s) { memset(s, 0, sizeof(*s)); }

static void tc_set_add(tc_set* s, int a, int b)
{
    if (a > b) { int t = a; a = b; b = t; }
    s->bits[a] |= (uint32_t)1u << b;
}

static int tc_set_has(const tc_set* s, int a, int b)
{
    if (a > b) { int t = a; a = b; b = t; }
    return (int)((s->bits[a] >> b) & 1u);
}

static void tc_positions(int n, const jcv_motion_point* s, const jcv_motion_point* e,
                         double t, jcv_point* out)
{
    for (int i = 0; i < n; ++i)
    {
        out[i].x = (jcv_real)(s[i].x + t * (e[i].x - s[i].x));
        out[i].y = (jcv_real)(s[i].y + t * (e[i].y - s[i].y));
    }
}

static void tc_rect_to_jcv(const jcv_motion_rect* r, jcv_rect* out)
{
    if (r == NULL) { out->min.x = out->min.y = out->max.x = out->max.y = 0; return; }
    out->min.x = (jcv_real)r->min.x;
    out->min.y = (jcv_real)r->min.y;
    out->max.x = (jcv_real)r->max.x;
    out->max.y = (jcv_real)r->max.y;
}

static void tc_delaunay_pairs(int n, const jcv_motion_point* s, const jcv_motion_point* e,
                              double t, const jcv_motion_rect* r, tc_set* out)
{
    jcv_point pts[JCV_MOTION_MAX_SITES];
    jcv_rect jr;
    tc_positions(n, s, e, t, pts);
    tc_rect_to_jcv(r, &jr);
    jcv_diagram d;
    memset(&d, 0, sizeof(d));
    jcv_delaunay_generate(n, pts, r ? &jr : NULL, NULL, &d);
    tc_set_init(out);
    jcv_delaunay_iter it;
    jcv_delaunay_edge edge;
    jcv_delaunay_begin(&d, &it);
    while (jcv_delaunay_next(&it, &edge))
    {
        if (edge.sites[0] && edge.sites[1])
            tc_set_add(out, (int)edge.sites[0]->index, (int)edge.sites[1]->index);
    }
    jcv_diagram_free(&d);
}

// Calls the FULL Voronoi entry (the renderer's path) and looks for the
// interior texture edge whose two site ids are the given pair. Returns 1 and
// fills the edge endpoints when found; the edge iterator already skips
// zero-length records.
static int tc_voronoi_find_edge(int n, const jcv_motion_point* s, const jcv_motion_point* e,
                                double t, const jcv_motion_rect* r, int a, int b,
                                jcv_point* p0, jcv_point* p1)
{
    jcv_point pts[JCV_MOTION_MAX_SITES];
    jcv_rect jr;
    tc_positions(n, s, e, t, pts);
    tc_rect_to_jcv(r, &jr);
    jcv_diagram d;
    memset(&d, 0, sizeof(d));
    jcv_diagram_generate(n, pts, r ? &jr : NULL, NULL, &d);

    int found = 0;
    jcv_edge_iter it;
    jcv_edge rec;
    jcv_diagram_get_edges(&d, &it);
    while (jcv_edge_next(&it, &rec))
    {
        if (!rec.sites[0] || !rec.sites[1]) continue;
        int x = (int)rec.sites[0]->index;
        int y = (int)rec.sites[1]->index;
        if (pair_key(x, y) == pair_key(a, b))
        {
            found = 1;
            if (p0) *p0 = rec.pos[0];
            if (p1) *p1 = rec.pos[1];
            break;
        }
    }
    jcv_diagram_free(&d);
    return found;
}

static void tc_print_result(const char* name, const jcv_motion_result* r)
{
    printf("[%s] status-ok msg=\"%s\"\n", name, r->message);
    printf("[%s] initial=%d final=%d events=%d cocirc=%d intervals=%d\n",
           name, r->num_initial_edges, r->num_final_edges,
           r->num_events, r->num_cocircularities, r->num_intervals);
    for (int i = 0; i < r->num_cocircularities; ++i)
    {
        const jcv_motion_cocircularity* c = &r->cocircularities[i];
        printf("[%s]   cocirc#%d t=%.12f band=[%.6g,%.6g] quad=(%d,%d,%d,%d) "
               "changes=%d event=%d\n",
               name, i, c->t, c->t_lo, c->t_hi,
               c->quad[0], c->quad[1], c->quad[2], c->quad[3],
               c->changes_adjacency, c->event_index);
    }
    for (int i = 0; i < r->num_events; ++i)
    {
        const jcv_motion_event* ev = &r->events[i];
        printf("[%s]   event#%d t=%.12f band=[%.9f,%.9f] quad=(%d,%d,%d,%d) "
               "remove=(%d,%d) add=(%d,%d)\n",
               name, i, ev->t, ev->t_lo, ev->t_hi,
               ev->quad[0], ev->quad[1], ev->quad[2], ev->quad[3],
               ev->removed.a, ev->removed.b, ev->added.a, ev->added.b);
    }
    for (int i = 0; i < r->num_intervals; ++i)
    {
        const jcv_motion_interval* iv = &r->intervals[i];
        printf("[%s]   interval (%d,%d) [%.12f, %.12f] bornEv=%d diedEv=%d\n",
               name, iv->edge.a, iv->edge.b, iv->t_start, iv->t_end,
               iv->born_event, iv->died_event);
    }
}

// Checks that on the two stable sides of every event the ORIGINAL paths
// (Delaunay sets and full Voronoi texture edges) produce the expected pairs.
static void tc_check_event_windows(const char* name, int n,
                                   const jcv_motion_point* s, const jcv_motion_point* e,
                                   const jcv_motion_rect* r, const jcv_motion_result* mr,
                                   double tol)
{
    for (int i = 0; i < mr->num_events; ++i)
    {
        const jcv_motion_event* ev = &mr->events[i];
        double prev_t = (i > 0) ? mr->events[i - 1].t : 0.0;
        double next_t = (i + 1 < mr->num_events) ? mr->events[i + 1].t : 1.0;
        double t_left  = 0.5 * (prev_t + ev->t);
        double t_right = 0.5 * (ev->t + next_t);

        tc_set sl, sr;
        tc_delaunay_pairs(n, s, e, t_left, r, &sl);
        tc_delaunay_pairs(n, s, e, t_right, r, &sr);

        CHECK(tc_set_has(&sl, ev->removed.a, ev->removed.b),
              "[%s] event %d: removed pair (%d,%d) missing on left stable side t=%.6f",
              name, i, ev->removed.a, ev->removed.b, t_left);
        CHECK(!tc_set_has(&sl, ev->added.a, ev->added.b),
              "[%s] event %d: added pair (%d,%d) already present on left side t=%.6f",
              name, i, ev->added.a, ev->added.b, t_left);
        CHECK(tc_set_has(&sr, ev->added.a, ev->added.b),
              "[%s] event %d: added pair (%d,%d) missing on right stable side t=%.6f",
              name, i, ev->added.a, ev->added.b, t_right);
        CHECK(!tc_set_has(&sr, ev->removed.a, ev->removed.b),
              "[%s] event %d: removed pair (%d,%d) still present on right side t=%.6f",
              name, i, ev->removed.a, ev->removed.b, t_right);

        // The renderer's actual entry (full Voronoi) must yield a real,
        // non-zero-length texture edge for the corresponding identity.
        jcv_point p0, p1;
        int found_l = tc_voronoi_find_edge(n, s, e, t_left, r,
                                           ev->removed.a, ev->removed.b, &p0, &p1);
        CHECK(found_l, "[%s] event %d: full Voronoi has no texture edge for removed "
                       "pair (%d,%d) on left side", name, i, ev->removed.a, ev->removed.b);
        if (found_l)
        {
            double len2 = (double)(p0.x - p1.x) * (p0.x - p1.x) +
                          (double)(p0.y - p1.y) * (p0.y - p1.y);
            CHECK(len2 > 1.0e-12, "[%s] event %d: left texture edge (%d,%d) is zero-length "
                                  "at t=%.6f (len2=%g)", name, i, ev->removed.a, ev->removed.b,
                                  t_left, len2);
        }
        int found_r = tc_voronoi_find_edge(n, s, e, t_right, r,
                                           ev->added.a, ev->added.b, &p0, &p1);
        CHECK(found_r, "[%s] event %d: full Voronoi has no texture edge for added pair "
                       "(%d,%d) on right side", name, i, ev->added.a, ev->added.b);
        if (found_r)
        {
            double len2 = (double)(p0.x - p1.x) * (p0.x - p1.x) +
                          (double)(p0.y - p1.y) * (p0.y - p1.y);
            CHECK(len2 > 1.0e-12, "[%s] event %d: right texture edge (%d,%d) is zero-length "
                                  "at t=%.6f (len2=%g)", name, i, ev->added.a, ev->added.b,
                                  t_right, len2);
        }

        // Literal tolerance-band probes: at t-=tol / t+=tol the identity must
        // already be on the correct side as well.
        double t_lo_probe = ev->t - tol;
        double t_hi_probe = ev->t + tol;
        if (t_lo_probe >= 0.0 && t_hi_probe <= 1.0)
        {
            tc_set bl, br;
            tc_delaunay_pairs(n, s, e, t_lo_probe, r, &bl);
            tc_delaunay_pairs(n, s, e, t_hi_probe, r, &br);
            CHECK(tc_set_has(&bl, ev->removed.a, ev->removed.b) &&
                  !tc_set_has(&bl, ev->added.a, ev->added.b),
                  "[%s] event %d: band-left probe t=%.9f disagrees with before-set",
                  name, i, t_lo_probe);
            CHECK(tc_set_has(&br, ev->added.a, ev->added.b) &&
                  !tc_set_has(&br, ev->removed.a, ev->removed.b),
                  "[%s] event %d: band-right probe t=%.9f disagrees with after-set",
                  name, i, t_hi_probe);
        }
    }
}

// Reverse playback: swapped frames must give the same events in reverse order
// with add/remove exchanged and times mirrored about 0.5.
static void tc_check_reverse(const char* name, int n,
                             const jcv_motion_point* s, const jcv_motion_point* e,
                             const jcv_motion_rect* r, double tol,
                             const jcv_motion_result* fwd)
{
    jcv_motion_result rev;
    memset(&rev, 0, sizeof(rev));
    jcv_motion_status st = jcv_motion_analyze(n, e, s, r, tol, &rev);
    CHECK(st == JCV_MOTION_OK, "[%s-rev] analyze status=%d (%s) msg=%s",
          name, st, jcv_motion_status_string(st), rev.message);
    if (st != JCV_MOTION_OK) { jcv_motion_result_free(&rev); return; }

    CHECK(rev.num_events == fwd->num_events,
          "[%s-rev] event count %d != forward %d", name, rev.num_events, fwd->num_events);
    CHECK(rev.num_cocircularities == fwd->num_cocircularities,
          "[%s-rev] cocirc count %d != forward %d",
          name, rev.num_cocircularities, fwd->num_cocircularities);

    for (int i = 0; i < fwd->num_events && i < rev.num_events; ++i)
    {
        const jcv_motion_event* fe = &fwd->events[i];
        const jcv_motion_event* re = &rev.events[rev.num_events - 1 - i];
        CHECK(fabs(re->t - (1.0 - fe->t)) < 1.0e-8,
              "[%s-rev] mirrored time rev[%d]=%.12f vs 1-fwd[%d]=%.12f",
              name, rev.num_events - 1 - i, re->t, i, 1.0 - fe->t);
        CHECK(pair_key(re->removed.a, re->removed.b) ==
              pair_key(fe->added.a, fe->added.b),
              "[%s-rev] reverse removed (%d,%d) != forward added (%d,%d)",
              name, re->removed.a, re->removed.b, fe->added.a, fe->added.b);
        CHECK(pair_key(re->added.a, re->added.b) ==
              pair_key(fe->removed.a, fe->removed.b),
              "[%s-rev] reverse added (%d,%d) != forward removed (%d,%d)",
              name, re->added.a, re->added.b, fe->removed.a, fe->removed.b);
        for (int q = 0; q < 4; ++q)
            CHECK(re->quad[q] == fe->quad[q], "[%s-rev] quadruple mismatch at event %d", name, i);
    }

    // Reverse initial set == forward final set (as pair sets).
    tc_set fi, ri;
    tc_set_init(&fi); tc_set_init(&ri);
    for (int k = 0; k < fwd->num_final_edges; ++k)
        tc_set_add(&fi, fwd->final_edges[k].a, fwd->final_edges[k].b);
    for (int k = 0; k < rev.num_initial_edges; ++k)
        tc_set_add(&ri, rev.initial_edges[k].a, rev.initial_edges[k].b);
    int same = (fwd->num_final_edges == rev.num_initial_edges);
    for (int a = 0; a < n && same; ++a)
        for (int b = a + 1; b < n; ++b)
            if (tc_set_has(&fi, a, b) != tc_set_has(&ri, a, b)) same = 0;
    CHECK(same, "[%s-rev] reverse initial edge set differs from forward final set", name);

    char reverse_name[128];
    snprintf(reverse_name, sizeof(reverse_name), "%s (reverse)", name);
    tc_print_result(reverse_name, &rev);
    jcv_motion_result_free(&rev);
}

static void tc_check_interval_links(const char* name, const jcv_motion_result* mr)
{
    for (int i = 0; i < mr->num_intervals; ++i)
    {
        const jcv_motion_interval* iv = &mr->intervals[i];
        CHECK(iv->t_start <= iv->t_end + 1e-15, "[%s] interval %d has inverted times", name, i);
        if (iv->born_event >= 0)
        {
            const jcv_motion_event* ev = &mr->events[iv->born_event];
            CHECK(pair_key(ev->added.a, ev->added.b) == pair_key(iv->edge.a, iv->edge.b),
                  "[%s] interval %d born_event does not add its edge", name, i);
            CHECK(fabs(iv->t_start - ev->t) < 1e-12, "[%s] interval birth time != event time", name);
        }
        if (iv->died_event >= 0)
        {
            const jcv_motion_event* ev = &mr->events[iv->died_event];
            CHECK(pair_key(ev->removed.a, ev->removed.b) == pair_key(iv->edge.a, iv->edge.b),
                  "[%s] interval %d died_event does not remove its edge", name, i);
            CHECK(fabs(iv->t_end - ev->t) < 1e-12, "[%s] interval death time != event time", name);
        }
    }
}

int main(void)
{
    const jcv_motion_rect rect8 = { { -8.0, -8.0 }, { 8.0, 8.0 } };
    const double tol = 1.0e-4;

    /* ---------------- Fixture A: one flip at t = 3/7 ---------------- */
    {
        const char* name = "A_single_flip";
        const jcv_motion_point s[4] = { { -6.0, -4.0 }, { 0.0, 5.0 }, { -3.0, 4.0 }, { 3.0, 4.0 } };
        const jcv_motion_point e[4] = { {  1.0, -4.0 }, { 0.0, 5.0 }, { -3.0, 4.0 }, { 3.0, 4.0 } };

        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        jcv_motion_status st = jcv_motion_analyze(4, s, e, &rect8, tol, &mr);
        printf("=== %s ===\n", name);
        CHECK(st == JCV_MOTION_OK, "[%s] status=%d (%s) msg=%s",
              name, st, jcv_motion_status_string(st), mr.message);
        if (st == JCV_MOTION_OK)
        {
            tc_print_result(name, &mr);
            CHECK(mr.num_events == 1, "[%s] expected 1 event, got %d", name, mr.num_events);
            CHECK(mr.num_cocircularities == 1, "[%s] expected 1 cocircularity, got %d",
                  name, mr.num_cocircularities);
            CHECK(mr.num_initial_edges == 5, "[%s] n=4 hull=4 should have 5 Delaunay edges at t=0, got %d",
                  name, mr.num_initial_edges);
            CHECK(mr.num_final_edges == 5, "[%s] final edge count %d", name, mr.num_final_edges);
            if (mr.num_events == 1)
            {
                const jcv_motion_event* ev = &mr.events[0];
                CHECK(fabs(ev->t - 3.0 / 7.0) < 1.0e-9,
                      "[%s] event t=%.12f, expected 3/7=%.12f", name, ev->t, 3.0 / 7.0);
                CHECK(ev->quad[0] == 0 && ev->quad[1] == 1 && ev->quad[2] == 2 && ev->quad[3] == 3,
                      "[%s] quad=(%d,%d,%d,%d)", name,
                      ev->quad[0], ev->quad[1], ev->quad[2], ev->quad[3]);
                int rm = pair_key(ev->removed.a, ev->removed.b);
                int ad = pair_key(ev->added.a, ev->added.b);
                CHECK((rm == pair_key(0, 1) && ad == pair_key(2, 3)) ||
                      (rm == pair_key(2, 3) && ad == pair_key(0, 1)),
                      "[%s] flip pairs remove=(%d,%d) add=(%d,%d); expected diagonals (0,1)/(2,3)",
                      name, ev->removed.a, ev->removed.b, ev->added.a, ev->added.b);
                CHECK(fabs(ev->t_lo - (ev->t - tol)) < 1e-15 &&
                      fabs(ev->t_hi - (ev->t + tol)) < 1e-15,
                      "[%s] tolerance band not t+-tol", name);
                tc_check_event_windows(name, 4, s, e, &rect8, &mr, tol);
            }
            tc_check_interval_links(name, &mr);
            tc_check_reverse(name, 4, s, e, &rect8, tol, &mr);
        }
        jcv_motion_result_free(&mr);

        /* The jcv_point convenience entry must give the same answer. */
        {
            jcv_point ps[4] = { {-6.0f,-4.0f}, {0.0f,5.0f}, {-3.0f,4.0f}, {3.0f,4.0f} };
            jcv_point pe[4] = { { 1.0f,-4.0f}, {0.0f,5.0f}, {-3.0f,4.0f}, {3.0f,4.0f} };
            jcv_rect jr = { {-8.0f,-8.0f}, {8.0f,8.0f} };
            jcv_motion_result mr;
            memset(&mr, 0, sizeof(mr));
            jcv_motion_status st2 = jcv_motion_analyze_sites(4, ps, pe, &jr, tol, &mr);
            CHECK(st2 == JCV_MOTION_OK && mr.num_events == 1 &&
                  fabs(mr.events[0].t - 3.0 / 7.0) < 1.0e-6,
                  "[%s-jcvpoints] wrapper status=%d events=%d t=%.12f msg=%s",
                  name, st2, mr.num_events, mr.num_events ? mr.events[0].t : -1.0, mr.message);
            jcv_motion_result_free(&mr);
        }
    }

    /* ---------------- Fixture B: two very close swaps (same quad) -------- */
    {
        const char* name = "B_close_double_swap";
        const double y = -4.9999;
        const jcv_motion_point s[4] = { { -3.0, y }, { 0.0, 5.0 }, { -3.0, 4.0 }, { 3.0, 4.0 } };
        const jcv_motion_point e[4] = { {  3.0, y }, { 0.0, 5.0 }, { -3.0, 4.0 }, { 3.0, 4.0 } };
        const double t1_expected = 0.49472956358544073;
        const double t2_expected = 0.50527043641455930;

        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        jcv_motion_status st = jcv_motion_analyze(4, s, e, &rect8, tol, &mr);
        printf("=== %s ===\n", name);
        CHECK(st == JCV_MOTION_OK, "[%s] status=%d (%s) msg=%s",
              name, st, jcv_motion_status_string(st), mr.message);
        if (st == JCV_MOTION_OK)
        {
            tc_print_result(name, &mr);
            CHECK(mr.num_events == 2, "[%s] expected 2 events, got %d", name, mr.num_events);
            CHECK(mr.num_cocircularities == 2, "[%s] expected 2 cocircularities, got %d",
                  name, mr.num_cocircularities);
            if (mr.num_events == 2)
            {
                CHECK(mr.events[0].t < mr.events[1].t, "[%s] events not ordered", name);
                CHECK(fabs(mr.events[0].t - t1_expected) < 1.0e-8,
                      "[%s] t1=%.12f expected %.12f", name, mr.events[0].t, t1_expected);
                CHECK(fabs(mr.events[1].t - t2_expected) < 1.0e-8,
                      "[%s] t2=%.12f expected %.12f", name, mr.events[1].t, t2_expected);
                CHECK(mr.events[0].removed.a == mr.events[1].added.a &&
                      mr.events[0].removed.b == mr.events[1].added.b,
                      "[%s] second event must re-add the first removed pair", name);
                CHECK(mr.events[0].added.a == mr.events[1].removed.a &&
                      mr.events[0].added.b == mr.events[1].removed.b,
                      "[%s] second event must remove the first added (narrow) pair", name);

                // The narrow-lived edge has exactly the inter-event width.
                int narrow_key = pair_key(mr.events[0].added.a, mr.events[0].added.b);
                int found_narrow = 0;
                for (int i = 0; i < mr.num_intervals; ++i)
                {
                    const jcv_motion_interval* iv = &mr.intervals[i];
                    if (pair_key(iv->edge.a, iv->edge.b) == narrow_key)
                    {
                        found_narrow = 1;
                        double width = iv->t_end - iv->t_start;
                        CHECK(fabs(width - (t2_expected - t1_expected)) < 1.0e-6,
                              "[%s] narrow edge (%d,%d) lifetime width=%.10f expected %.10f",
                              name, iv->edge.a, iv->edge.b, width, t2_expected - t1_expected);
                    }
                }
                CHECK(found_narrow, "[%s] no interval for the narrow-lived pair key=%d",
                      name, narrow_key);

                tc_check_event_windows(name, 4, s, e, &rect8, &mr, tol);
            }
            tc_check_interval_links(name, &mr);
            tc_check_reverse(name, 4, s, e, &rect8, tol, &mr);

            // Same trajectory with a tolerance coarser than the event gap must
            // be rejected explicitly rather than emitting a guessed order.
            jcv_motion_result coarse;
            memset(&coarse, 0, sizeof(coarse));
            jcv_motion_status stc = jcv_motion_analyze(4, s, e, &rect8, 0.05, &coarse);
            CHECK(stc == JCV_MOTION_ERR_UNRESOLVABLE,
                  "[%s-coarse] expected UNRESOLVABLE, got %d (%s) msg=%s",
                  name, stc, jcv_motion_status_string(stc), coarse.message);
            printf("[%s-coarse] correctly refused: %s\n", name, coarse.message);
            jcv_motion_result_free(&coarse);
        }
        jcv_motion_result_free(&mr);
    }

    /* ---------------- Fixture C: tangent cocircularity, no event --------- */
    {
        const char* name = "C_tangent_noop";
        const jcv_motion_point s[4] = { { -2.0, -5.0 }, { 0.0, 5.0 }, { -3.0, 4.0 }, { 3.0, 4.0 } };
        const jcv_motion_point e[4] = { {  2.0, -5.0 }, { 0.0, 5.0 }, { -3.0, 4.0 }, { 3.0, 4.0 } };

        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        jcv_motion_status st = jcv_motion_analyze(4, s, e, &rect8, tol, &mr);
        printf("=== %s ===\n", name);
        CHECK(st == JCV_MOTION_OK, "[%s] status=%d (%s) msg=%s",
              name, st, jcv_motion_status_string(st), mr.message);
        if (st == JCV_MOTION_OK)
        {
            tc_print_result(name, &mr);
            CHECK(mr.num_events == 0, "[%s] tangent cocircularity must not create events, got %d",
                  name, mr.num_events);
            CHECK(mr.num_cocircularities == 1, "[%s] expected exactly 1 cocircularity record, got %d",
                  name, mr.num_cocircularities);
            if (mr.num_cocircularities == 1)
            {
                const jcv_motion_cocircularity* c = &mr.cocircularities[0];
                CHECK(fabs(c->t - 0.5) < 1.0e-9, "[%s] tangent t=%.12f expected 0.5", name, c->t);
                CHECK(c->changes_adjacency == 0 && c->event_index == -1,
                      "[%s] cocircularity must be flagged non-triggering", name);
            }
            // Independent original-path check: sets on both sides identical.
            tc_set sl, sr;
            tc_delaunay_pairs(4, s, e, 0.25, &rect8, &sl);
            tc_delaunay_pairs(4, s, e, 0.75, &rect8, &sr);
            int same = 1;
            for (int a = 0; a < 4 && same; ++a)
                for (int b = a + 1; b < 4; ++b)
                    if (tc_set_has(&sl, a, b) != tc_set_has(&sr, a, b)) same = 0;
            CHECK(same, "[%s] Delaunay sets at t=0.25 and t=0.75 differ", name);
            tc_check_interval_links(name, &mr);
            tc_check_reverse(name, 4, s, e, &rect8, tol, &mr);
        }
        jcv_motion_result_free(&mr);
    }

    /* ---------------- Fixture F: blocked cocircularity (5 sites) -------- */
    {
        const char* name = "F_blocked_cocircularity";
        const jcv_motion_point s[5] = {
            { -1.5, -1.0 }, { 1.0, -1.0 }, { 1.0, 1.0 }, { -1.0, 1.0 }, { 0.2, -0.3 } };
        const jcv_motion_point e[5] = {
            { -0.5, -1.0 }, { 1.0, -1.0 }, { 1.0, 1.0 }, { -1.0, 1.0 }, { 0.2, -0.3 } };
        const jcv_motion_rect rectF = { { -3.0, -3.0 }, { 3.0, 3.0 } };

        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        jcv_motion_status st = jcv_motion_analyze(5, s, e, &rectF, tol, &mr);
        printf("=== %s ===\n", name);
        CHECK(st == JCV_MOTION_OK, "[%s] status=%d (%s) msg=%s",
              name, st, jcv_motion_status_string(st), mr.message);
        if (st == JCV_MOTION_OK)
        {
            tc_print_result(name, &mr);
            CHECK(mr.num_events == 0, "[%s] blocked cocircularity must not create events, got %d",
                  name, mr.num_events);
            CHECK(mr.num_cocircularities == 1, "[%s] expected 1 cocircularity (outer square), got %d",
                  name, mr.num_cocircularities);
            if (mr.num_cocircularities == 1)
            {
                const jcv_motion_cocircularity* c = &mr.cocircularities[0];
                CHECK(fabs(c->t - 0.5) < 1.0e-9, "[%s] t=%.12f expected 0.5", name, c->t);
                CHECK(c->quad[0] == 0 && c->quad[1] == 1 && c->quad[2] == 2 && c->quad[3] == 3,
                      "[%s] expected outer quadruple (0,1,2,3)", name);
                CHECK(c->changes_adjacency == 0, "[%s] must be non-triggering", name);
            }
            CHECK(mr.num_initial_edges == 8 && mr.num_final_edges == 8,
                  "[%s] n=5 h=4 expects 8 Delaunay edges, got init=%d final=%d",
                  name, mr.num_initial_edges, mr.num_final_edges);
            tc_set sl, sr;
            tc_delaunay_pairs(5, s, e, 0.25, &rectF, &sl);
            tc_delaunay_pairs(5, s, e, 0.75, &rectF, &sr);
            int same = 1;
            for (int a = 0; a < 5 && same; ++a)
                for (int b = a + 1; b < 5; ++b)
                    if (tc_set_has(&sl, a, b) != tc_set_has(&sr, a, b)) same = 0;
            CHECK(same, "[%s] Delaunay sets at t=0.25/0.75 differ", name);
            // The interior site's texture edges must be produced by the full
            // Voronoi path on both sides.
            CHECK(tc_voronoi_find_edge(5, s, e, 0.25, &rectF, 4, 0, NULL, NULL),
                  "[%s] full Voronoi missing interior-site edge (4,0) at t=0.25", name);
            CHECK(tc_voronoi_find_edge(5, s, e, 0.75, &rectF, 4, 2, NULL, NULL),
                  "[%s] full Voronoi missing interior-site edge (4,2) at t=0.75", name);
            tc_check_interval_links(name, &mr);
            tc_check_reverse(name, 5, s, e, &rectF, tol, &mr);
        }
        jcv_motion_result_free(&mr);
    }

    /* ---------------- Explicit failure cases ----------------------------- */

    // D: four sites cocircular for the whole segment (common translation).
    {
        const char* name = "D_continuous_cocircular";
        const jcv_motion_point s[4] = { { -1,-1}, { 1,-1}, { 1, 1}, {-1, 1} };
        const jcv_motion_point e[4] = { {  1,-1}, { 3,-1}, { 3, 1}, { 1, 1} };
        const jcv_motion_rect rd = { { -2,-2}, { 4, 2} };
        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        jcv_motion_status st = jcv_motion_analyze(4, s, e, &rd, tol, &mr);
        printf("=== %s === status=%d msg=\"%s\"\n", name, st, mr.message);
        CHECK(st == JCV_MOTION_ERR_COCIRCULAR_SEGMENT,
              "[%s] expected COCIRCULAR_SEGMENT(%d), got %d (%s)",
              name, JCV_MOTION_ERR_COCIRCULAR_SEGMENT, st, jcv_motion_status_string(st));
        jcv_motion_result_free(&mr);
    }

    // E: two sites meet halfway.
    {
        const char* name = "E_collision";
        const jcv_motion_point s[4] = { { 0,0}, { 2,0}, { 0,2}, { 2,2} };
        const jcv_motion_point e[4] = { { 2,0}, { 0,0}, { 0,2}, { 2,2} };
        const jcv_motion_rect re = { { -2,-2}, { 4,4} };
        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        jcv_motion_status st = jcv_motion_analyze(4, s, e, &re, tol, &mr);
        printf("=== %s === status=%d msg=\"%s\"\n", name, st, mr.message);
        CHECK(st == JCV_MOTION_ERR_ASSUMPTION,
              "[%s] expected ASSUMPTION(%d), got %d (%s)",
              name, JCV_MOTION_ERR_ASSUMPTION, st, jcv_motion_status_string(st));
        jcv_motion_result_free(&mr);
    }

    // G: three sites fixed on one line (whole-segment collinearity).
    {
        const char* name = "G_always_collinear";
        const jcv_motion_point s[4] = { { 0,0}, { 2,0}, { 4,0}, { 2,3} };
        const jcv_motion_point e[4] = { { 0,0}, { 2,0}, { 4,0}, { 2,3} };
        const jcv_motion_rect rg = { { -1,-1}, { 5,4} };
        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        jcv_motion_status st = jcv_motion_analyze(4, s, e, &rg, tol, &mr);
        printf("=== %s === status=%d msg=\"%s\"\n", name, st, mr.message);
        CHECK(st == JCV_MOTION_ERR_ASSUMPTION,
              "[%s] expected ASSUMPTION(%d), got %d (%s)",
              name, JCV_MOTION_ERR_ASSUMPTION, st, jcv_motion_status_string(st));
        jcv_motion_result_free(&mr);
    }

    // H: one site crosses the line through two fixed sites at t=0.5.
    {
        const char* name = "H_transient_collinear";
        const jcv_motion_point s[4] = { { 1,0}, { 0,1}, { 2,1}, { 5,5} };
        const jcv_motion_point e[4] = { { 1,2}, { 0,1}, { 2,1}, { 5,5} };
        const jcv_motion_rect rh = { { -1,-1}, { 6,6} };
        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        jcv_motion_status st = jcv_motion_analyze(4, s, e, &rh, tol, &mr);
        printf("=== %s === status=%d msg=\"%s\"\n", name, st, mr.message);
        CHECK(st == JCV_MOTION_ERR_ASSUMPTION,
              "[%s] expected ASSUMPTION(%d), got %d (%s)",
              name, JCV_MOTION_ERR_ASSUMPTION, st, jcv_motion_status_string(st));
        jcv_motion_result_free(&mr);
    }

    // I: trajectory leaves the supplied common rectangle.
    {
        const char* name = "I_rect_violation";
        const jcv_motion_point s[4] = { { -6,-4}, { 0,5}, { -3,4}, { 3,4} };
        const jcv_motion_point e[4] = { {  1,-4}, { 0,5}, { -3,4}, { 3,4} };
        const jcv_motion_rect small = { { -2,-2}, { 2,2} };
        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        jcv_motion_status st = jcv_motion_analyze(4, s, e, &small, tol, &mr);
        printf("=== %s === status=%d msg=\"%s\"\n", name, st, mr.message);
        CHECK(st == JCV_MOTION_ERR_ASSUMPTION,
              "[%s] expected ASSUMPTION(%d), got %d (%s)",
              name, JCV_MOTION_ERR_ASSUMPTION, st, jcv_motion_status_string(st));
        jcv_motion_result_free(&mr);
    }

    // J: argument validation.
    {
        jcv_motion_result mr;
        memset(&mr, 0, sizeof(mr));
        const jcv_motion_point p[4] = { {0,0},{1,0},{0,1},{1,1} };
        CHECK(jcv_motion_analyze(3, p, p, &rect8, tol, &mr) == JCV_MOTION_ERR_TOO_MANY_SITES,
              "n=3 should be rejected");
        CHECK(jcv_motion_analyze(33, p, p, &rect8, tol, &mr) == JCV_MOTION_ERR_TOO_MANY_SITES,
              "n=33 should be rejected");
        CHECK(jcv_motion_analyze(4, p, p, &rect8, 0.0, &mr) == JCV_MOTION_ERR_INVALID_ARG,
              "tol=0 should be rejected");
        CHECK(jcv_motion_analyze(4, p, p, &rect8, NAN, &mr) == JCV_MOTION_ERR_INVALID_ARG,
              "tol=NaN should be rejected");
        CHECK(jcv_motion_analyze(4, NULL, p, &rect8, tol, &mr) == JCV_MOTION_ERR_INVALID_ARG,
              "null start should be rejected");
        CHECK(jcv_motion_analyze(4, p, p, &rect8, tol, NULL) == JCV_MOTION_ERR_INVALID_ARG,
              "null result should be rejected");
        jcv_motion_result_free(&mr);
    }

    printf("\nmotion_check: %d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0)
        printf("MOTION_CHECK_OK\n");
    return g_failures ? 1 : 0;
}
