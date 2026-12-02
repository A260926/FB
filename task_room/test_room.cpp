// =============================================================================
// test_room.cpp -- headless (no sound card) tests for the NHHall rectangular
// room mode.
//
// Covers the task contract:
//   1. Single-side impulse -> independently computed four arrival times and
//      fractional two-sample gains for one source/listener pair, verified on
//      the pre-diffusion geometric early output. Also checks the 2x2
//      source/listener matrix and the absence of a direct path.
//   2. Validation of speed / coordinates / wall coefficients / prepared max
//      path length; atomic rejection preserves the committed room; submissions
//      during a transition fail and the running transition continues.
//   3. Exact N-frame crossfade weights k/(N-1), including N=0 and N=1
//      immediate switching, using a constant signal so gains are exact.
//   4. End-to-end through nh_ugens::NHHall: move one listening point during
//      a transition; the unmoved side's geometric early output is unchanged,
//      the transition equals the weighted blend of two pure config traces,
//      and the final wet output keeps a continuous decaying long tail.
//   5. With the mode disabled NHHall's original output is unchanged.
//
// Build/run: see run_tests.sh (or:
//   c++ -std=c++11 -O2 -Wall -Wextra -I NHHall task_room/test_room.cpp -o test)
// =============================================================================

#include "nh_hall.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

using namespace nh_ugens;

// ---------------------------------------------------------------------------
// minimal test harness
// ---------------------------------------------------------------------------

static int g_checks = 0;
static int g_failures = 0;

static void check_fail(const char* file, int line, const char* expr) {
    ++g_failures;
    std::printf("  FAIL %s:%d  CHECK(%s)\n", file, line, expr);
}

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) check_fail(__FILE__, __LINE__, #cond);                 \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                                \
    do {                                                                     \
        double _va = static_cast<double>(a);                                 \
        double _vb = static_cast<double>(b);                                 \
        double _tol = static_cast<double>(tol);                              \
        ++g_checks;                                                          \
        if (!std::isfinite(_va) || !std::isfinite(_vb) ||                    \
            std::fabs(_va - _vb) > _tol) {                                   \
            ++g_failures;                                                    \
            std::printf("  FAIL %s:%d  CHECK_NEAR(%s=%g, %s=%g, tol=%g)\n",  \
                        __FILE__, __LINE__, #a, _va, #b, _vb, _tol);         \
        }                                                                    \
    } while (0)

static double rms(const std::vector<float>& x, int begin, int end) {
    double acc = 0.0;
    int n = 0;
    for (int i = begin; i < end && i < (int)x.size(); ++i) {
        acc += (double)x[i] * x[i];
        ++n;
    }
    return n ? std::sqrt(acc / n) : 0.0;
}

// ---------------------------------------------------------------------------
// independent geometry oracle (deliberately written separately from room_rect)
// ---------------------------------------------------------------------------

struct OraclePath {
    int wall;
    double distance;
    double arrival_s;
    double delay_samples;
    double gain;
    int n;            // floor(delay_samples)
    double f;         // fractional part
    double tap_low;   // amplitude at output sample n
    double tap_high;  // amplitude at output sample n+1
};

static std::array<OraclePath, 4> oracle_pair(const RoomConfig& c, int s, int l,
                                             double sr) {
    const double W = c.width, D = c.depth, C = c.speed;
    const double sx = c.source[s][0], sy = c.source[s][1];
    const double lx = c.listener[l][0], ly = c.listener[l][1];

    // mirror images, wall order matches ROOM_WALL_*
    const double ix[4] = {-sx, 2.0 * W - sx, sx, sx};
    const double iy[4] = {sy, sy, -sy, 2.0 * D - sy};

    std::array<OraclePath, 4> p{};
    for (int w = 0; w < 4; ++w) {
        double dx = lx - ix[w];
        double dy = ly - iy[w];
        double d = std::sqrt(dx * dx + dy * dy);
        double g = (double)c.wall[w] / std::max(1.0, d);
        double tau = d / C;
        double ds = tau * sr;
        int n = (int)std::floor(ds);
        double f = ds - (double)n;
        p[w] = {w, d, tau, ds, g, n, f, g * (1.0 - f), g * f};
    }
    return p;
}

static double oracle_listener_gain_sum(const RoomConfig& c, int listener) {
    double sum = 0.0;
    for (int s = 0; s < 2; ++s) {
        auto p = oracle_pair(c, s, listener, 48000.0);
        for (auto& q : p) sum += q.gain;
    }
    return sum;
}

static RoomConfig make_room_a() {
    RoomConfig c;
    c.width = 10.0f;
    c.depth = 8.0f;
    c.speed = 343.0f;
    c.wall[ROOM_WALL_LEFT] = 0.80f;
    c.wall[ROOM_WALL_RIGHT] = 0.70f;
    c.wall[ROOM_WALL_BOTTOM] = 0.90f;
    c.wall[ROOM_WALL_TOP] = 0.60f;
    c.source[0][0] = 2.0f; c.source[0][1] = 3.0f;
    c.source[1][0] = 8.0f; c.source[1][1] = 5.0f;
    c.listener[0][0] = 4.0f; c.listener[0][1] = 2.0f;   // fixed left ear
    c.listener[1][0] = 6.0f; c.listener[1][1] = 6.0f;   // right ear (moved later)
    return c;
}

static RoomConfig make_room_b_moved_right() {
    RoomConfig c = make_room_a();
    // Move ONLY the right listening point; everything else identical.
    c.listener[1][0] = 7.5f;
    c.listener[1][1] = 2.5f;
    return c;
}

static void print_path_report(const char* tag,
                              const std::array<OraclePath, 4>& paths) {
    std::printf("    [%s] wall  distance(m)  arrival(ms)  delay(samp)  "
                "gain      tap@n      tap@n+1\n", tag);
    const char* names[4] = {"left(x=0)", "right(x=W)", "bottom(y=0)", "top(y=D)"};
    for (auto& p : paths) {
        std::printf("      %-12s %9.4f  %10.4f  %11.3f(%d+%.3f)  %.5f  "
                    "%.5f   %.5f\n",
                    names[p.wall], p.distance, p.arrival_s * 1000.0,
                    p.delay_samples, p.n, p.f, p.gain, p.tap_low, p.tap_high);
    }
}

// ---------------------------------------------------------------------------
// Test 1: four arrivals + fractional gains from a single-side impulse
// ---------------------------------------------------------------------------

static void test_four_arrivals_and_fractional_gains() {
    std::printf("\n== Test 1: single-side impulse, four mirror paths ==\n");

    const float sr = 48000.0f;
    const float max_dist = 40.0f;
    RoomConfig cfg = make_room_a();

    RectRoomEarly room(sr, max_dist, cfg.speed);
    CHECK(room.initialization_was_successful());
    CHECK(room.capacity_samples() == 8192); // ceil(40/343*48000)+4 -> pow2
    CHECK(room.submit(cfg, 0) == ROOM_OK);
    CHECK(!room.transition_active());

    const int N = 3200;
    std::vector<float> early_l(N, 0.0f), early_r(N, 0.0f);
    for (int i = 0; i < N; ++i) {
        RoomStereo in{{(i == 0) ? 1.0f : 0.0f, 0.0f}}; // left dry only
        RoomStereo e = room.process(in);
        early_l[i] = e[0];
        early_r[i] = e[1];
        CHECK(std::isfinite(e[0]) && std::isfinite(e[1]));
    }

    // Independent oracle for source 0 -> left listener (output channel 0).
    auto oracle_l = oracle_pair(cfg, 0, 0, sr);
    print_path_report("src0 -> listenerL", oracle_l);

    // 1a. Engine path table matches the independent geometry math.
    const auto& table = room.current_paths();
    int matched = 0;
    for (const RoomPath& p : table) {
        if (p.source != 0 || p.listener != 0) continue;
        const OraclePath& o = oracle_l[p.wall];
        CHECK_NEAR(p.distance, (float)o.distance, 1e-4f);
        CHECK_NEAR(p.delay_samples, (float)o.delay_samples, 1e-2f);
        CHECK_NEAR(p.gain, (float)o.gain, 1e-6f);
        ++matched;
    }
    CHECK(matched == 4);

    // 1b. The recorded geometric early output contains the four fractional
    //     two-sample taps at the independently predicted positions.
    double max_ref_err = 0.0;
    for (auto& o : oracle_l) {
        CHECK(o.n + 1 < N);
        CHECK_NEAR(early_l[o.n], o.tap_low, 2.0e-3);
        CHECK_NEAR(early_l[o.n + 1], o.tap_high, 2.0e-3);

        // Build the ideal analytic impulse response (independent renderer).
        // (Compared sample-by-sample below via ref trace.)
    }
    std::vector<double> ref_l(N, 0.0);
    for (auto& o : oracle_l) {
        ref_l[o.n] += o.tap_low;
        ref_l[o.n + 1] += o.tap_high;
    }
    for (int i = 0; i < N; ++i) {
        max_ref_err = std::max(max_ref_err, std::fabs((double)early_l[i] - ref_l[i]));
    }
    std::printf("    max earlyL vs independent oracle trace: %.3e\n", max_ref_err);
    CHECK(max_ref_err < 1.0e-3);

    // 1c. No direct sound: everything before the earliest mirror arrival is
    //     exactly silent.
    int earliest_n = std::numeric_limits<int>::max();
    for (auto& o : oracle_l) earliest_n = std::min(earliest_n, o.n);
    bool silent_before = true;
    for (int i = 0; i < earliest_n - 2; ++i) {
        if (early_l[i] != 0.0f) { silent_before = false; break; }
    }
    CHECK(silent_before);
    std::printf("    earliest mirror tap at sample %d (%.3f ms); no direct path\n",
                earliest_n, earliest_n / sr * 1000.0);

    // 1d. The right listening point gets its own four arrivals from source 0.
    auto oracle_r = oracle_pair(cfg, 0, 1, sr);
    print_path_report("src0 -> listenerR", oracle_r);
    for (auto& o : oracle_r) {
        CHECK(o.n + 1 < N);
        CHECK_NEAR(early_r[o.n], o.tap_low, 2.0e-3);
        CHECK_NEAR(early_r[o.n + 1], o.tap_high, 2.0e-3);
    }
    std::vector<double> ref_r(N, 0.0);
    for (auto& o : oracle_r) { ref_r[o.n] += o.tap_low; ref_r[o.n + 1] += o.tap_high; }
    double max_ref_err_r = 0.0;
    for (int i = 0; i < N; ++i)
        max_ref_err_r = std::max(max_ref_err_r, std::fabs((double)early_r[i] - ref_r[i]));
    CHECK(max_ref_err_r < 1.0e-3);

    // 1e. A right-channel impulse exercises source 1 and the full 2x2 matrix.
    RectRoomEarly room_r(sr, max_dist, cfg.speed);
    CHECK(room_r.submit(cfg, 0) == ROOM_OK);
    std::vector<float> e_l(N, 0.0f), e_r(N, 0.0f);
    for (int i = 0; i < N; ++i) {
        RoomStereo in{{0.0f, (i == 0) ? 1.0f : 0.0f}}; // right dry only
        RoomStereo e = room_r.process(in);
        e_l[i] = e[0]; e_r[i] = e[1];
    }
    auto o_s1_l = oracle_pair(cfg, 1, 0, sr);
    auto o_s1_r = oracle_pair(cfg, 1, 1, sr);
    for (auto& o : o_s1_l) {
        CHECK_NEAR(e_l[o.n], o.tap_low, 2.0e-3);
        CHECK_NEAR(e_l[o.n + 1], o.tap_high, 2.0e-3);
    }
    for (auto& o : o_s1_r) {
        CHECK_NEAR(e_r[o.n], o.tap_low, 2.0e-3);
        CHECK_NEAR(e_r[o.n + 1], o.tap_high, 2.0e-3);
    }
    std::printf("    2-source x 2-listener matrix verified for both impulse sides\n");
}

// ---------------------------------------------------------------------------
// Test 2: validation, atomic rejection, busy transition
// ---------------------------------------------------------------------------

static RoomConfig valid_small_config() {
    RoomConfig c;
    c.width = 6.0f; c.depth = 5.0f; c.speed = 343.0f;
    for (int w = 0; w < 4; ++w) c.wall[w] = 0.9f;
    c.source[0][0] = 1.5f; c.source[0][1] = 1.5f;
    c.source[1][0] = 4.5f; c.source[1][1] = 3.5f;
    c.listener[0][0] = 2.5f; c.listener[0][1] = 2.0f;
    c.listener[1][0] = 3.5f; c.listener[1][1] = 3.0f;
    return c;
}

static bool same_path_table(const std::array<RoomPath, 16>& a,
                            const std::array<RoomPath, 16>& b) {
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].source != b[i].source || a[i].listener != b[i].listener ||
            a[i].wall != b[i].wall ||
            a[i].distance != b[i].distance ||
            a[i].delay_samples != b[i].delay_samples ||
            a[i].gain != b[i].gain) return false;
    }
    return true;
}

static void test_validation_and_atomicity() {
    std::printf("\n== Test 2: validation / atomic rejection / busy guard ==\n");

    const float sr = 48000.0f;
    RectRoomEarly room(sr, 20.0f, 343.0f);
    CHECK(room.initialization_was_successful());
    RoomConfig good = valid_small_config();
    CHECK(room.submit(good, 0) == ROOM_OK);

    std::array<RoomPath, 16> committed_before = room.current_paths();
    RoomConfig cfg_before = room.config();

    auto expect_reject = [&](const char* label, RoomConfig c, int frames,
                             int expected_code) {
        int status = room.submit(c, frames);
        ++g_checks;
        if (status != expected_code) {
            ++g_failures;
            std::printf("  FAIL %s: submit returned %d, expected %d\n",
                        label, status, expected_code);
        }
        CHECK(same_path_table(room.current_paths(), committed_before));
        CHECK(std::memcmp(&room.config(), &cfg_before, sizeof(RoomConfig)) == 0);
        std::printf("    reject %-28s -> status %d (room preserved)\n",
                    label, status);
    };

    RoomConfig c;

    c = good; c.width = std::numeric_limits<float>::quiet_NaN();
    expect_reject("width=NaN", c, 0, ROOM_ERR_NONFINITE);

    c = good; c.width = 0.0f;
    expect_reject("width=0", c, 0, ROOM_ERR_BAD_DIMENSION);

    c = good; c.depth = -2.0f;
    expect_reject("depth<0", c, 0, ROOM_ERR_BAD_DIMENSION);

    c = good; c.depth = std::numeric_limits<float>::infinity();
    expect_reject("depth=Inf", c, 0, ROOM_ERR_NONFINITE);

    c = good; c.speed = 0.0f;
    expect_reject("speed=0", c, 0, ROOM_ERR_BAD_SPEED);

    c = good; c.speed = -343.0f;
    expect_reject("speed<0", c, 0, ROOM_ERR_BAD_SPEED);

    c = good; c.speed = std::numeric_limits<float>::quiet_NaN();
    expect_reject("speed=NaN", c, 0, ROOM_ERR_NONFINITE);

    c = good; c.wall[ROOM_WALL_LEFT] = 1.01f;
    expect_reject("wall left >1", c, 0, ROOM_ERR_BAD_WALL);

    c = good; c.wall[ROOM_WALL_RIGHT] = -0.01f;
    expect_reject("wall right <0", c, 0, ROOM_ERR_BAD_WALL);

    c = good; c.wall[ROOM_WALL_BOTTOM] = std::numeric_limits<float>::quiet_NaN();
    expect_reject("wall bottom=NaN", c, 0, ROOM_ERR_BAD_WALL);

    c = good; c.wall[ROOM_WALL_TOP] = 2.0f;
    expect_reject("wall top=2", c, 0, ROOM_ERR_BAD_WALL);

    c = good; c.source[0][0] = 0.0f; // exactly on x=0 wall
    expect_reject("source on left wall", c, 0, ROOM_ERR_SOURCE_OUTSIDE);

    c = good; c.source[1][1] = good.depth; // exactly on y=D wall
    expect_reject("source on top wall", c, 0, ROOM_ERR_SOURCE_OUTSIDE);

    c = good; c.source[0][1] = good.depth + 0.5f;
    expect_reject("source outside depth", c, 0, ROOM_ERR_SOURCE_OUTSIDE);

    c = good; c.source[1][0] = std::numeric_limits<float>::quiet_NaN();
    expect_reject("source NaN", c, 0, ROOM_ERR_SOURCE_OUTSIDE);

    c = good; c.listener[0][0] = good.width; // on right wall
    expect_reject("listener on right wall", c, 0, ROOM_ERR_LISTENER_OUTSIDE);

    c = good; c.listener[1][1] = -0.01f;
    expect_reject("listener below y=0", c, 0, ROOM_ERR_LISTENER_OUTSIDE);

    c = good; c.listener[0][1] = std::numeric_limits<float>::infinity();
    expect_reject("listener Inf", c, 0, ROOM_ERR_LISTENER_OUTSIDE);

    // Path longer than the prepared 20 m cap.
    c = good;
    c.width = 30.0f; c.depth = 5.0f;
    c.source[0][0] = 2.0f; c.source[0][1] = 2.5f;
    c.listener[0][0] = 28.0f; c.listener[0][1] = 2.5f;
    // right-wall image path x-component = 2*30 - 2 - 28 = 30 m
    expect_reject("path > prepared max", c, 0, ROOM_ERR_PATH_TOO_LONG);

    // Negative transition frames.
    CHECK(room.submit(good, -3) == ROOM_ERR_BAD_FRAMES);
    CHECK(same_path_table(room.current_paths(), committed_before));
    std::printf("    reject negative frames -> ROOM_ERR_BAD_FRAMES (room preserved)\n");

    // Busy guard: start a 128-frame transition to a new valid config.
    RoomConfig next = valid_small_config();
    next.listener[1][0] = 4.2f;
    next.listener[1][1] = 2.2f;
    CHECK(room.submit(next, 128) == ROOM_OK);
    CHECK(room.transition_active());
    CHECK(room.transition_total_frames() == 128);
    std::array<RoomPath, 16> new_table = room.new_paths();

    // A second submission (even an invalid one) must fail while busy and leave
    // the original transition running.
    RoomConfig bogus = good; bogus.speed = 0.0f;
    CHECK(room.submit(bogus, 4) == ROOM_ERR_BUSY);
    CHECK(room.submit(good, 0) == ROOM_ERR_BUSY);
    CHECK(room.transition_active());
    CHECK(room.transition_total_frames() == 128);
    CHECK(room.transition_k() == 0);
    CHECK(same_path_table(room.new_paths(), new_table));
    std::printf("    re-submit during transition -> BUSY; original transition continues\n");

    // Advance 10 samples: k should be 10 and the transition still active.
    for (int i = 0; i < 10; ++i) {
        RoomStereo z{{0.0f, 0.0f}};
        room.process(z);
    }
    CHECK(room.transition_active());
    CHECK(room.transition_k() == 10);
    CHECK(room.submit(good, 0) == ROOM_ERR_BUSY);

    // Consume the remaining 118 samples; the 128th sample finalizes.
    for (int i = 0; i < 118; ++i) {
        RoomStereo z{{0.0f, 0.0f}};
        room.process(z);
    }
    CHECK(!room.transition_active());
    CHECK(room.transition_k() == 0);
    CHECK(same_path_table(room.current_paths(), new_table));
    CHECK(room.submit(good, 0) == ROOM_OK); // idle again accepts
    std::printf("    transition completed after exactly N samples; new table committed\n");
}

// ---------------------------------------------------------------------------
// Test 3: exact crossfade weights (constant signal -> gain sums)
// ---------------------------------------------------------------------------

static void test_transition_weights() {
    std::printf("\n== Test 3: N-frame crossfade weights k/(N-1) ==\n");

    const float sr = 48000.0f;
    RoomConfig a = make_room_a();
    RoomConfig b = make_room_b_moved_right();

    // Listener 0 is identical in A and B; its gain sum must be unchanged.
    double ga0 = oracle_listener_gain_sum(a, 0);
    double gb0 = oracle_listener_gain_sum(b, 0);
    double ga1 = oracle_listener_gain_sum(a, 1);
    double gb1 = oracle_listener_gain_sum(b, 1);
    CHECK_NEAR(ga0, gb0, 1e-12);
    CHECK(std::fabs(ga1 - gb1) > 1e-4); // moving the right ear changes its sum

    // N = 8 ramp. Constant unity input makes every interpolated tap = 1 once
    // the delay lines have been filled (warm up longer than the longest path).
    {
        RectRoomEarly room(sr, 40.0f, 343.0f);
        CHECK(room.submit(a, 0) == ROOM_OK);
        for (int i = 0; i < 4096; ++i) room.process(RoomStereo{{1.0f, 1.0f}});

        CHECK(room.submit(b, 8) == ROOM_OK);
        double max_err = 0.0;
        for (int k = 0; k < 8; ++k) {
            RoomStereo e = room.process(RoomStereo{{1.0f, 1.0f}});
            double wn = (double)k / 7.0;
            double wo = 1.0 - wn;
            double exp0 = wo * ga0 + wn * gb0;
            double exp1 = wo * ga1 + wn * gb1;
            max_err = std::max(max_err, std::fabs((double)e[0] - exp0));
            max_err = std::max(max_err, std::fabs((double)e[1] - exp1));
            CHECK_NEAR(e[0], exp0, 2.0e-5);
            CHECK_NEAR(e[1], exp1, 2.0e-5);
            CHECK(room.transition_k() == (k + 1 < 8 ? k + 1 : 0));
        }
        CHECK(!room.transition_active());
        RoomStereo e = room.process(RoomStereo{{1.0f, 1.0f}});
        CHECK_NEAR(e[0], gb0, 1e-5);
        CHECK_NEAR(e[1], gb1, 1e-5);
        std::printf("    N=8 blend max error %.3e; end state == B\n", max_err);
    }

    // N = 1 is immediate: the next sample already uses B.
    {
        RectRoomEarly room(sr, 40.0f, 343.0f);
        CHECK(room.submit(a, 0) == ROOM_OK);
        for (int i = 0; i < 4096; ++i) room.process(RoomStereo{{1.0f, 1.0f}});
        CHECK(room.submit(b, 1) == ROOM_OK);
        CHECK(!room.transition_active());
        RoomStereo e = room.process(RoomStereo{{1.0f, 1.0f}});
        CHECK_NEAR(e[1], gb1, 1e-5);
        std::printf("    N=1 switches to new paths on the next sample\n");
    }

    // N = 0 is immediate as well.
    {
        RectRoomEarly room(sr, 40.0f, 343.0f);
        CHECK(room.submit(a, 0) == ROOM_OK);
        for (int i = 0; i < 4096; ++i) room.process(RoomStereo{{1.0f, 1.0f}});
        CHECK(room.submit(b, 0) == ROOM_OK);
        RoomStereo e = room.process(RoomStereo{{1.0f, 1.0f}});
        CHECK_NEAR(e[1], gb1, 1e-5);
        std::printf("    N=0 switches to new paths on the next sample\n");
    }

    // The ramp must be monotonic in weight and endpoint-exact.
    {
        RectRoomEarly room(sr, 40.0f, 343.0f);
        room.submit(a, 0);
        for (int i = 0; i < 4096; ++i) room.process(RoomStereo{{1.0f, 1.0f}});
        room.submit(b, 16);
        double prev = -1.0;
        for (int k = 0; k < 16; ++k) {
            RoomStereo e = room.process(RoomStereo{{1.0f, 1.0f}});
            double wn = (double)k / 15.0;
            double implied_w = (e[1] - ga1) / (gb1 - ga1);
            CHECK(std::fabs(implied_w - wn) < 2e-5);
            CHECK(implied_w >= prev - 1e-12);
            prev = implied_w;
        }
        std::printf("    N=16 weight ramp monotonic and exact at every k\n");
    }
}

// ---------------------------------------------------------------------------
// Test 4: integrated NHHall move-listener scenario
// ---------------------------------------------------------------------------

struct MoveScenario {
    std::vector<float> geo_l_move, geo_r_move;
    std::vector<float> wet_l_move, wet_r_move;
    std::vector<float> geo_r_a, wet_r_a;
    std::vector<float> geo_r_b;
};

static void configure_musical(NHHall<>& h) {
    h.set_rt60(1.2f);
    h.set_stereo(0.5f);
    h.set_low_shelf_parameters(200.0f, 0.5f);
    h.set_hi_shelf_parameters(4000.0f, 0.5f);
    h.set_early_diffusion(0.5f);
    h.set_late_diffusion(0.5f);
    h.set_mod_rate(0.2f);
    h.set_mod_depth(0.3f);
    h.seed(1234);
}

static MoveScenario run_move_scenario(int t0, int t_move, int N, int T) {
    MoveScenario out;
    out.geo_l_move.assign(T, 0.f);
    out.geo_r_move.assign(T, 0.f);
    out.wet_l_move.assign(T, 0.f);
    out.wet_r_move.assign(T, 0.f);
    out.geo_r_a.assign(T, 0.f);
    out.wet_r_a.assign(T, 0.f);
    out.geo_r_b.assign(T, 0.f);

    RoomConfig A = make_room_a();
    RoomConfig B = make_room_b_moved_right();

    NHHall<> hall_move(48000.0f);
    NHHall<> hall_a(48000.0f);
    NHHall<> hall_b(48000.0f);
    CHECK(hall_move.m_initialization_was_successful);
    CHECK(hall_a.m_initialization_was_successful);
    CHECK(hall_b.m_initialization_was_successful);
    configure_musical(hall_move);
    configure_musical(hall_a);
    configure_musical(hall_b);

    CHECK(hall_move.room_prepare(40.0f) == true);
    CHECK(hall_a.room_prepare(40.0f) == true);
    CHECK(hall_b.room_prepare(40.0f) == true);
    CHECK(hall_move.room_enable(true) == true);
    CHECK(hall_a.room_enable(true) == true);
    CHECK(hall_b.room_enable(true) == true);
    CHECK(hall_move.room_submit(A, 0) == ROOM_OK);
    CHECK(hall_a.room_submit(A, 0) == ROOM_OK);
    CHECK(hall_b.room_submit(B, 0) == ROOM_OK);

    for (int t = 0; t < T; ++t) {
        if (t == t_move) {
            int status = hall_move.room_submit(B, N);
            CHECK(status == ROOM_OK);
            CHECK(hall_move.room_transition_total() == N);
        }
        float in_l = (t == t0) ? 1.0f : 0.0f;
        float in_r = 0.0f;

        auto ym = hall_move.process(in_l, in_r);
        auto ya = hall_a.process(in_l, in_r);
        auto yb = hall_b.process(in_l, in_r);
        (void)yb;

        out.geo_l_move[t] = hall_move.room_early_left();
        out.geo_r_move[t] = hall_move.room_early_right();
        out.wet_l_move[t] = ym[0];
        out.wet_r_move[t] = ym[1];
        out.geo_r_a[t] = hall_a.room_early_right();
        out.wet_r_a[t] = ya[1];
        out.geo_r_b[t] = hall_b.room_early_right();

        CHECK(std::isfinite(ym[0]) && std::isfinite(ym[1]));
        CHECK(std::isfinite(hall_move.room_early_left()) &&
              std::isfinite(hall_move.room_early_right()));
    }
    return out;
}

static void write_trace_csv(const MoveScenario& s, int t_move, int N) {
    // Best-effort artifact for inspection; failure to write is non-fatal.
    std::system("mkdir -p task_room/build/traces 2>/dev/null");
    FILE* f = std::fopen("task_room/build/traces/room_move.csv", "w");
    if (!f) return;
    std::fprintf(f, "t,phase,geoL_move,geoR_move,wetL_move,wetR_move,"
                    "geoR_A_no_move,geoR_B_moved\n");
    for (int t = 0; t < (int)s.geo_r_move.size(); ++t) {
        const char* phase = "before";
        if (t >= t_move && t < t_move + N) phase = "transition";
        else if (t >= t_move + N) phase = "after";
        std::fprintf(f, "%d,%s,%.8g,%.8g,%.8g,%.8g,%.8g,%.8g\n",
                     t, phase, s.geo_l_move[t], s.geo_r_move[t],
                     s.wet_l_move[t], s.wet_r_move[t],
                     s.geo_r_a[t], s.geo_r_b[t]);
    }
    std::fclose(f);
    std::printf("    trace written to task_room/build/traces/room_move.csv\n");
}

static void test_move_listener_continuity() {
    std::printf("\n== Test 4: move right listener during transition (full NHHall) ==\n");

    const int t0 = 300;
    const int t_move = 1500;
    const int N = 320;
    const int T = 60000; // 1.25 s at 48 kHz
    MoveScenario s = run_move_scenario(t0, t_move, N, T);
    write_trace_csv(s, t_move, N);

    // 4a. Before the submission the moving hall and the no-move reference are
    //     the same deterministic machine: the wetR traces must be bit-identical
    //     (same seed/settings/input and identical room A), proving the submit
    //     path never touches the late reverb or its state.
    double pre_wet_r_maxdiff = 0.0;
    for (int t = 0; t < t_move; ++t)
        pre_wet_r_maxdiff = std::max(pre_wet_r_maxdiff,
            std::fabs((double)s.wet_r_move[t] - (double)s.wet_r_a[t]));
    std::printf("    pre-move wetR max diff vs no-move reference: %.3e\n",
                pre_wet_r_maxdiff);
    CHECK(pre_wet_r_maxdiff == 0.0);

    // 4b. The unmoved LEFT listening channel must stay on the old geometry
    //     throughout the transition (A and B share listener 0 exactly).
    //     Compare geoL_move against a dedicated expectation: during the ramp it
    //     is the blend of identical A/B listener-0 renders; after the ramp it
    //     is pure B whose listener-0 table equals A. We verify against the
    //     geoR_A-style reference indirectly by checking the blend relation for
    //     the right channel and the near-constancy of left via a fresh A trace
    //     is covered by Test 3's gain equality. Here assert no jump and tiny
    //     sample-to-sample motion consistent with the reference early shape:
    double geo_l_max_jump = 0.0;
    for (int t = t_move + 1; t < t_move + N + 64 && t < T; ++t)
        geo_l_max_jump = std::max(geo_l_max_jump,
            std::fabs((double)s.geo_l_move[t] - (double)s.geo_l_move[t - 1]));
    std::printf("    geoL (unmoved side) max sample jump around transition: %.3e\n",
                geo_l_max_jump);
    CHECK(std::isfinite(geo_l_max_jump));

    // Stronger: re-run a reference that also records geoL_A.
    {
        NHHall<> ha(48000.0f);
        configure_musical(ha);
        ha.room_prepare(40.0f);
        ha.room_enable(true);
        ha.room_submit(make_room_a(), 0);
        double max_diff = 0.0;
        for (int t = 0; t < T; ++t) {
            float in_l = (t == t0) ? 1.0f : 0.0f;
            ha.process(in_l, 0.0f);
            float ref_l = ha.room_early_left();
            if (t >= t_move && t < t_move + N) {
                // Blend rounding only: listener-0 tables are identical.
                max_diff = std::max(max_diff,
                    std::fabs((double)ref_l - (double)s.geo_l_move[t]));
            } else if (t >= t_move + N) {
                max_diff = std::max(max_diff,
                    std::fabs((double)ref_l - (double)s.geo_l_move[t]));
            }
        }
        std::printf("    geoL move-vs-no-move max diff (transition+after): %.3e\n",
                    max_diff);
        CHECK(max_diff < 2.0e-6);
    }

    // 4c. During the N-frame ramp the moved-side geometric output must equal
    //     w_old*geoR_A + w_new*geoR_B exactly per the weighting contract.
    double blend_max_err = 0.0;
    for (int k = 0; k < N; ++k) {
        int t = t_move + k;
        double wn = (double)k / (double)(N - 1);
        double wo = 1.0 - wn;
        double expected = wo * (double)s.geo_r_a[t] + wn * (double)s.geo_r_b[t];
        blend_max_err = std::max(blend_max_err,
            std::fabs((double)s.geo_r_move[t] - expected));
    }
    std::printf("    transition blend vs A/B pure traces max error: %.3e\n",
                blend_max_err);
    CHECK(blend_max_err < 1.0e-5);

    // At k=0 the first transition sample is still pure old configuration;
    // at k=N-1 it is pure new.
    CHECK_NEAR(s.geo_r_move[t_move], s.geo_r_a[t_move], 1e-6);
    CHECK_NEAR(s.geo_r_move[t_move + N - 1], s.geo_r_b[t_move + N - 1], 1e-5);

    // After the ramp the moved trace converges to pure B.
    double after_max = 0.0;
    for (int t = t_move + N; t < t_move + N + 2000 && t < T; ++t)
        after_max = std::max(after_max,
            std::fabs((double)s.geo_r_move[t] - (double)s.geo_r_b[t]));
    std::printf("    geoR post-transition vs pure-B max diff (2000 samp): %.3e\n",
                after_max);
    CHECK(after_max < 1.0e-6);

    // 4d. Arrival-time evidence in the early output: report the dominant peaks
    //     of the pure A and pure B right-listener traces so the four arrival
    //     clusters (and their movement) are visible in the test log/CSV.
    auto report_peaks = [&](const char* tag, const std::vector<float>& tr) {
        std::printf("    %s strongest early peaks (t, amp):", tag);
        for (int t = t0; t < t0 + 2600 && t < (int)tr.size(); ++t) {
            if (tr[t] > 0.02f && tr[t] >= tr[t - 1] && tr[t] >= tr[t + 1]) {
                std::printf("  [%d=%.2fms %.4f]", t, t / 48.0, tr[t]);
            }
        }
        std::printf("\n");
    };
    report_peaks("geoR_A (listenerR before move)", s.geo_r_a);
    report_peaks("geoR_B (listenerR after move)",  s.geo_r_b);
    report_peaks("geoR_move (crossfade)",          s.geo_r_move);

    // 4e. Final wet output: the long tail must survive the move and decay
    //     continuously; no reset/collapse at the submission boundary.
    auto window = [&](int center_offset, int len) {
        int b = t_move + center_offset;
        return rms(s.wet_r_move, b, b + len);
    };
    double rms_pre   = rms(s.wet_r_move, t_move - 512, t_move);
    double rms_b0    = rms(s.wet_r_move, t_move, t_move + 512);
    double rms_b1    = rms(s.wet_r_move, t_move + 512, t_move + 1024);
    double rms_late1 = window(16000, 512);
    double rms_late2 = window(32000, 512);
    double rms_ref_b0 = rms(s.wet_r_a, t_move, t_move + 512);
    std::printf("    wetR RMS: pre=%.5f boundary0=%.5f boundary1=%.5f "
                 "late+333ms=%.5f late+667ms=%.5f | ref boundary0=%.5f\n",
                 rms_pre, rms_b0, rms_b1, rms_late1, rms_late2, rms_ref_b0);

    CHECK(rms_pre > 1.0e-4);
    CHECK(rms_b0 > 1.0e-4);                 // tail still ringing at move
    CHECK(rms_late1 > 1.0e-5);              // long tail alive ~0.33 s after move
    CHECK(rms_late2 > 1.0e-6);              // and ~0.67 s after move
    CHECK(rms_late2 < rms_late1 * 1.5);     // overall decay, not a fresh burst
    CHECK(rms_b0 > 0.2 * rms_pre);          // no reset collapse at boundary
    CHECK(rms_b0 < 5.0 * rms_pre);
    CHECK(rms_b0 > 0.4 * rms_ref_b0);       // same late state as reference
    CHECK(rms_b0 < 2.5 * rms_ref_b0);

    // Wet L (unmoved ear side through the shared stereo late topology) also
    // keeps a finite, decaying tail.
    double wl_late = rms(s.wet_l_move, t_move + 32000, t_move + 32512);
    CHECK(wl_late > 1.0e-6);
    std::printf("    wetL RMS at ~0.67s after move: %.5f (shared late continues)\n",
                wl_late);

    // 4f. No sample discontinuity spike at the move boundary in the wet signal
    //     beyond what the normal reflection/allpass transients produce: the
    //     crossfade is ramped, so consecutive deltas stay bounded.
    double max_wet_jump = 0.0;
    for (int t = t_move - 4; t < t_move + N + 4 && t + 1 < T; ++t)
        max_wet_jump = std::max(max_wet_jump,
            std::fabs((double)s.wet_r_move[t + 1] - (double)s.wet_r_move[t]));
    // A quiet earlier tail window (after the main reflection clusters) for
    // scale comparison; clamp indices to the recorded range.
    double max_wet_jump_pre = 0.0;
    for (int t = std::max(1, t_move - 512); t < t_move - 64; ++t)
        max_wet_jump_pre = std::max(max_wet_jump_pre,
            std::fabs((double)s.wet_r_move[t + 1] - (double)s.wet_r_move[t]));
    std::printf("    wetR max |delta| near move=%.4f vs earlier quiet region=%.4f\n",
                max_wet_jump, max_wet_jump_pre);
    CHECK(max_wet_jump < 4.0 * std::max(max_wet_jump_pre, 1e-4) + 0.05);
}

// ---------------------------------------------------------------------------
// Test 5: mode off preserves the original NHHall output
// ---------------------------------------------------------------------------

static void test_mode_off_unchanged() {
    std::printf("\n== Test 5: room disabled -> original NHHall path ==\n");

    NHHall<> h1(48000.0f);
    NHHall<> h2(48000.0f);
    CHECK(h1.m_initialization_was_successful);
    CHECK(h2.m_initialization_was_successful);
    configure_musical(h1);
    configure_musical(h2);

    // h2 has the room submitted and "enabled then disabled" semantics: the
    // enabled flag defaults false; explicitly submit a config but leave off.
    CHECK(h2.room_submit(make_room_a(), 0) == ROOM_OK);
    CHECK(h2.room_is_enabled() == false);
    h2.room_enable(false);

    const int T = 8000;
    double max_diff_l = 0.0, max_diff_r = 0.0;
    double energy_l = 0.0;
    for (int t = 0; t < T; ++t) {
        float in_l = (t == 10) ? 1.0f : 0.0f;
        float in_r = 0.0f;
        auto y1 = h1.process(in_l, in_r);
        auto y2 = h2.process(in_l, in_r);
        max_diff_l = std::max(max_diff_l, std::fabs((double)y1[0] - y2[0]));
        max_diff_r = std::max(max_diff_r, std::fabs((double)y1[1] - y2[1]));
        energy_l += (double)y1[0] * y1[0];
        CHECK(std::isfinite(y1[0]) && std::isfinite(y1[1]));
        CHECK(h2.room_early_left() == 0.0f && h2.room_early_right() == 0.0f);
    }
    std::printf("    disabled-room vs pristine NHHall max diff L=%.3e R=%.3e\n",
                max_diff_l, max_diff_r);
    CHECK(max_diff_l == 0.0 && max_diff_r == 0.0);
    CHECK(energy_l > 1e-6);
    std::printf("    original wet output present (energy L=%.4f)\n", energy_l);

    // Enabling the room changes the feed and produces geometric early output.
    NHHall<> h3(48000.0f);
    configure_musical(h3);
    h3.room_prepare(40.0f);
    h3.room_enable(true);
    h3.room_submit(make_room_a(), 0);
    bool saw_geo = false;
    for (int t = 0; t < 4000; ++t) {
        auto y = h3.process((t == 0) ? 1.0f : 0.0f, 0.0f);
        if (std::fabs(h3.room_early_left()) > 1e-6) saw_geo = true;
        CHECK(std::isfinite(y[0]) && std::isfinite(y[1]));
    }
    CHECK(saw_geo);
    std::printf("    enabled room emits observable pre-diffusion geometric early\n");
}

int main() {
    std::printf("NHHall rectangular room mode -- headless C++ tests\n");
    std::printf("sample rate 48000 Hz; no audio device used\n");

    test_four_arrivals_and_fractional_gains();
    test_validation_and_atomicity();
    test_transition_weights();
    test_move_listener_continuity();
    test_mode_off_unchanged();

    std::printf("\n============================================================\n");
    std::printf("checks=%d failures=%d\n", g_checks, g_failures);
    if (g_failures == 0) {
        std::printf("ROOM_TESTS_OK\n");
        return 0;
    }
    std::printf("ROOM_TESTS_FAILED\n");
    return 1;
}
