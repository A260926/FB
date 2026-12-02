/*
 * room_rect.hpp -- 2D rectangular room mode for NHHall
 * Version 2026-12-03
 *
 * A small-room geometric early-reflection front end built on the first-order
 * image-source model. For every (source, listener) pair the four walls each
 * contribute one mirror-image path:
 *
 *     path time   = path_length / speed_of_sound
 *     path gain   = wall_coefficient / max(1 m, path_length)
 *
 * No direct (dry) path is generated. Each path is read from a continuous
 * per-source sample history with linear interpolation between two adjacent
 * samples. The geometric stereo output is the pre-diffusion "early" signal;
 * NHHall's existing process_early / process_outputs / process_late routing is
 * left untouched and the single shared late reverb keeps running.
 *
 * Configuration submission is atomic: a rejected submission leaves the
 * committed room (and any in-progress transition) exactly as it was. While an
 * N-frame transition is running, another submission is explicitly rejected
 * and the running transition continues.
 *
 * Transition weighting (N >= 2), evaluated from the next output sample with
 * k = 0..N-1:
 *
 *     new weight = k / (N - 1)
 *     old weight = 1 - k / (N - 1)
 *
 * N == 0 or N == 1 switches to the new paths on the next output sample.
 * During a transition the old and new path sets share the same continuous
 * source-history ring buffers; moving a source/listener never restarts a
 * delay line.
 *
 * C++11 standard library only.
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace nh_ugens {

// Generous prepared default path cap for the NHHall integration (meters).
constexpr float kDefaultRoomMaxDistanceMeters = 64.0f;

// Stereo pair convention: index 0 = left, index 1 = right.
typedef std::array<float, 2> RoomStereo;

// Wall indices. The rectangle interior is (0, width) x (0, depth).
enum RoomWall {
    ROOM_WALL_LEFT = 0,   // x = 0
    ROOM_WALL_RIGHT = 1,  // x = width
    ROOM_WALL_BOTTOM = 2, // y = 0
    ROOM_WALL_TOP = 3     // y = depth
};

// Complete, atomically-submittable room description.
struct RoomConfig {
    // Rectangle dimensions in meters; must be finite and strictly positive.
    float width = 8.0f;
    float depth = 6.0f;

    // Speed of sound in m/s; must be finite and strictly positive.
    float speed = 343.0f;

    // Per-wall reflection coefficients, each finite in [0, 1].
    // Order: left (x=0), right (x=width), bottom (y=0), top (y=depth).
    float wall[4] = {0.90f, 0.90f, 0.90f, 0.90f};

    // One source coordinate per dry input channel: source[0] feeds the left
    // dry channel history, source[1] the right dry channel history.
    // Coordinates are (x, y) in meters and must be finite and strictly
    // inside the rectangle.
    float source[2][2] = {{2.0f, 3.0f}, {6.0f, 3.0f}};

    // The two listening points: listener[0] = left ear/output channel,
    // listener[1] = right ear/output channel. Same validation as sources.
    float listener[2][2] = {{3.0f, 2.0f}, {5.0f, 4.0f}};
};

// One first-order mirror path. There are 2 sources * 2 listeners * 4 walls
// = 16 paths per submitted configuration.
struct RoomPath {
    int source = 0;     // 0 = left dry channel source, 1 = right
    int listener = 0;    // 0 = left listening point, 1 = right
    int wall = 0;       // RoomWall index
    float distance = 0.0f;       // image-source path length in meters
    float delay_samples = 0.0f;   // distance / speed * sample_rate
    float gain = 0.0f;            // wall[wall] / max(1, distance)
};

// Status codes returned by RoomEarly::submit() and room_compute_paths().
enum RoomSubmitStatus {
    ROOM_OK = 0,
    ROOM_ERR_BUSY = -1,            // a transition is still running
    ROOM_ERR_NONFINITE = -2,       // a float parameter is NaN/Inf
    ROOM_ERR_BAD_DIMENSION = -3,   // width/depth not finite and > 0
    ROOM_ERR_BAD_SPEED = -4,       // speed not finite and > 0
    ROOM_ERR_BAD_WALL = -5,        // wall coefficient outside [0, 1]
    ROOM_ERR_SOURCE_OUTSIDE = -6,  // source not strictly inside rectangle
    ROOM_ERR_LISTENER_OUTSIDE = -7,// listener not strictly inside rectangle
    ROOM_ERR_PATH_TOO_LONG = -8,   // path exceeds prepared max distance
    ROOM_ERR_BUFFER_TOO_SMALL = -9, // fractional delay exceeds ring capacity
    ROOM_ERR_BAD_FRAMES = -10,      // negative transition frame count
    ROOM_ERR_NOT_PREPARED = -11
};

static inline bool room_is_finite(float x) {
    return std::isfinite(x);
}

static inline int room_next_power_of_two(int x) {
    int result = 1;
    while (result < x) {
        result *= 2;
    }
    return result;
}

// Independent geometry math: compute the four mirror paths for one
// source/listener pair. Exposed so tests (and other front ends) can check
// the arrival times and fractional gains without going through the DSP.
static inline void room_compute_pair_paths(
    const RoomConfig& cfg,
    int source_index,
    int listener_index,
    double sample_rate,
    RoomPath out[4])
{
    const double W = static_cast<double>(cfg.width);
    const double D = static_cast<double>(cfg.depth);
    const double c = static_cast<double>(cfg.speed);
    const double sx = static_cast<double>(cfg.source[source_index][0]);
    const double sy = static_cast<double>(cfg.source[source_index][1]);
    const double lx = static_cast<double>(cfg.listener[listener_index][0]);
    const double ly = static_cast<double>(cfg.listener[listener_index][1]);

    // Mirror-image source coordinates for the four walls.
    const double image_x[4] = {-sx, 2.0 * W - sx, sx, sx};
    const double image_y[4] = {sy, sy, -sy, 2.0 * D - sy};

    for (int w = 0; w < 4; ++w) {
        const double dx = lx - image_x[w];
        const double dy = ly - image_y[w];
        const double distance = std::sqrt(dx * dx + dy * dy);
        const double wall_coef = static_cast<double>(cfg.wall[w]);
        const double attenuation_distance = std::max(1.0, distance);
        const double gain = wall_coef / attenuation_distance;
        const double delay_samples = distance / c * sample_rate;

        out[w].source = source_index;
        out[w].listener = listener_index;
        out[w].wall = w;
        out[w].distance = static_cast<float>(distance);
        out[w].delay_samples = static_cast<float>(delay_samples);
        out[w].gain = static_cast<float>(gain);
    }
}

// Validate a full configuration and build its 16-path table.
//
// max_distance_meters is the prepared hard cap on geometric path length;
// buffer_capacity is the ring size in samples (power of two). All checks are
// pure: on failure `out` is not modified and the returned status is nonzero.
static inline int room_compute_paths(
    const RoomConfig& cfg,
    float sample_rate,
    float max_distance_meters,
    int buffer_capacity,
    std::array<RoomPath, 16>& out)
{
    if (!room_is_finite(cfg.width) || !room_is_finite(cfg.depth) ||
        !room_is_finite(cfg.speed) ||
        !room_is_finite(max_distance_meters) || !room_is_finite(sample_rate)) {
        return ROOM_ERR_NONFINITE;
    }
    if (!(cfg.width > 0.0f) || !(cfg.depth > 0.0f)) {
        return ROOM_ERR_BAD_DIMENSION;
    }
    if (!(cfg.speed > 0.0f)) {
        return ROOM_ERR_BAD_SPEED;
    }
    if (!(sample_rate > 0.0f) || !(max_distance_meters > 0.0f) ||
        buffer_capacity < 8) {
        return ROOM_ERR_NOT_PREPARED;
    }

    for (int w = 0; w < 4; ++w) {
        if (!room_is_finite(cfg.wall[w]) ||
            cfg.wall[w] < 0.0f || cfg.wall[w] > 1.0f) {
            return ROOM_ERR_BAD_WALL;
        }
    }

    for (int s = 0; s < 2; ++s) {
        for (int axis = 0; axis < 2; ++axis) {
            float v = cfg.source[s][axis];
            float bound = (axis == 0) ? cfg.width : cfg.depth;
            if (!room_is_finite(v) || !(v > 0.0f) || !(v < bound)) {
                return ROOM_ERR_SOURCE_OUTSIDE;
            }
        }
    }
    for (int l = 0; l < 2; ++l) {
        for (int axis = 0; axis < 2; ++axis) {
            float v = cfg.listener[l][axis];
            float bound = (axis == 0) ? cfg.width : cfg.depth;
            if (!room_is_finite(v) || !(v > 0.0f) || !(v < bound)) {
                return ROOM_ERR_LISTENER_OUTSIDE;
            }
        }
    }

    int idx = 0;
    for (int s = 0; s < 2; ++s) {
        for (int l = 0; l < 2; ++l) {
            RoomPath pair_paths[4];
            room_compute_pair_paths(cfg, s, l,
                                     static_cast<double>(sample_rate),
                                     pair_paths);
            for (int w = 0; w < 4; ++w) {
                const RoomPath& p = pair_paths[w];
                if (!room_is_finite(p.distance) ||
                    !room_is_finite(p.delay_samples) ||
                    !room_is_finite(p.gain)) {
                    return ROOM_ERR_NONFINITE;
                }
                if (static_cast<double>(p.distance) >
                    static_cast<double>(max_distance_meters)) {
                    return ROOM_ERR_PATH_TOO_LONG;
                }
                // Two adjacent samples are interpolated; keep the fractional
                // read safely inside the ring window.
                if (static_cast<double>(p.delay_samples) + 2.0 >=
                    static_cast<double>(buffer_capacity)) {
                    return ROOM_ERR_BUFFER_TOO_SMALL;
                }
                out[idx++] = p;
            }
        }
    }
    return ROOM_OK;
}

// The rectangular-room early reflector. Owns two continuous source-history
// rings (one per dry input channel) and the old/new path tables used during
// crossfades. All DSP state is advanced only through process(); configuration
// changes are atomic submit() calls.
class RectRoomEarly {
public:
    // sample_rate: host sample rate in Hz (finite, > 0).
    // max_distance_meters: prepared maximum geometric path length; together
    //   with buffer_speed_mps it determines the ring capacity once.
    // buffer_speed_mps: speed assumed when sizing the ring at prepare time;
    //   a submitted config using a lower speed is rejected if its delays do
    //   not fit the prepared capacity.
    RectRoomEarly(
        float sample_rate,
        float max_distance_meters = 64.0f,
        float buffer_speed_mps = 343.0f
    ) : m_sample_rate(sample_rate),
        m_max_distance(max_distance_meters),
        m_buffer_speed(buffer_speed_mps)
    {
        m_initialization_successful = prepare_buffer();
        if (m_initialization_successful) {
            // Install the built-in default configuration so process() is
            // safe before the first explicit submit().
            RoomConfig default_cfg;
            std::array<RoomPath, 16> paths;
            int status = room_compute_paths(default_cfg, m_sample_rate,
                                            m_max_distance, m_capacity, paths);
            if (status == ROOM_OK) {
                m_config = default_cfg;
                m_current_paths = paths;
            } else {
                m_initialization_successful = false;
                m_last_status = status;
            }
        }
    }

    // Re-determine the maximum distance and buffer capacity at prepare time.
    // This clears the shared source history and any running transition; it
    // is intended for setup, not for per-move updates (use submit()).
    bool prepare(float max_distance_meters, float buffer_speed_mps = 343.0f) {
        m_max_distance = max_distance_meters;
        m_buffer_speed = buffer_speed_mps;
        if (!prepare_buffer()) {
            m_initialization_successful = false;
            return false;
        }
        m_write_index = 0;
        m_transition_total = 0;
        m_transition_k = 0;
        m_old_paths.fill(RoomPath());
        m_new_paths.fill(RoomPath());

        RoomConfig cfg = m_config;
        std::array<RoomPath, 16> paths;
        int status = room_compute_paths(cfg, m_sample_rate, m_max_distance,
                                        m_capacity, paths);
        if (status != ROOM_OK) {
            m_last_status = status;
            m_initialization_successful = false;
            return false;
        }
        m_current_paths = paths;
        m_last_status = ROOM_OK;
        m_initialization_successful = true;
        return true;
    }

    bool initialization_was_successful() const {
        return m_initialization_successful;
    }

    int capacity_samples() const { return m_capacity; }
    float max_distance_meters() const { return m_max_distance; }

    // Atomically submit a new room configuration.
    // transition_frames == 0 or 1: new paths on the next output sample.
    // transition_frames >= 2: N-sample equal-weight-ramp crossfade.
    // Returns ROOM_OK or a negative ROOM_ERR_* code. On failure the committed
    // room and any transition state are preserved.
    int submit(const RoomConfig& config, int transition_frames) {
        if (!m_initialization_successful) {
            return m_last_status = ROOM_ERR_NOT_PREPARED;
        }
        if (transition_frames < 0) {
            return m_last_status = ROOM_ERR_BAD_FRAMES;
        }
        // A transition in progress owns the room; new submissions fail
        // explicitly and the running transition continues untouched.
        if (m_transition_total > 0) {
            return m_last_status = ROOM_ERR_BUSY;
        }

        std::array<RoomPath, 16> candidate;
        int status = room_compute_paths(config, m_sample_rate, m_max_distance,
                                        m_capacity, candidate);
        if (status != ROOM_OK) {
            // Keep m_config / m_current_paths and transition state intact.
            return m_last_status = status;
        }

        m_config = config;
        m_last_status = ROOM_OK;

        if (transition_frames <= 1) {
            // N == 0 or N == 1: next output sample uses the new paths.
            m_current_paths = candidate;
            m_transition_total = 0;
            m_transition_k = 0;
            m_old_paths.fill(RoomPath());
            m_new_paths.fill(RoomPath());
        } else {
            // Start the N-sample ramp on the next process() call with k = 0.
            m_old_paths = m_current_paths;
            m_new_paths = candidate;
            m_transition_total = transition_frames;
            m_transition_k = 0;
        }
        return ROOM_OK;
    }

    bool transition_active() const { return m_transition_total > 0; }
    int transition_total_frames() const { return m_transition_total; }
    int transition_k() const { return m_transition_k; }
    int last_status() const { return m_last_status; }

    const RoomConfig& config() const { return m_config; }
    const std::array<RoomPath, 16>& current_paths() const {
        return m_current_paths;
    }
    const std::array<RoomPath, 16>& old_paths() const { return m_old_paths; }
    const std::array<RoomPath, 16>& new_paths() const { return m_new_paths; }
    RoomStereo last_early() const { return m_last_early; }

    // Process one stereo dry sample pair and return the geometric pre-diffusion
    // early reflection pair (left listener, right listener).
    RoomStereo process(RoomStereo dry) {
        if (!m_initialization_successful) {
            return m_last_early = {{0.0f, 0.0f}};
        }

        // The shared continuous source history: every sample is written into
        // both per-channel rings before any read head is evaluated. The write
        // index and rings are never reset by submit()/transition changes.
        m_history[0][m_write_index] = dry[0];
        m_history[1][m_write_index] = dry[1];

        RoomStereo geo;
        if (m_transition_total >= 2) {
            const float n_minus_1 = static_cast<float>(m_transition_total - 1);
            const float w_new =
                static_cast<float>(m_transition_k) / n_minus_1;
            const float w_old = 1.0f - w_new;

            RoomStereo old_sig = render_paths(m_old_paths);
            RoomStereo new_sig = render_paths(m_new_paths);
            geo[0] = w_old * old_sig[0] + w_new * new_sig[0];
            geo[1] = w_old * old_sig[1] + w_new * new_sig[1];

            ++m_transition_k;
            if (m_transition_k >= m_transition_total) {
                // k ran 0..N-1; the final sample used the new paths at
                // weight 1. Commit the new table and end the transition.
                m_current_paths = m_new_paths;
                m_transition_total = 0;
                m_transition_k = 0;
                m_old_paths.fill(RoomPath());
                m_new_paths.fill(RoomPath());
            }
        } else {
            geo = render_paths(m_current_paths);
        }

        m_write_index = (m_write_index + 1) & m_mask;
        m_last_early = geo;
        return geo;
    }

    // Convenience overload matching NHHall's (left, right) signature.
    RoomStereo process(float dry_left, float dry_right) {
        return process(RoomStereo{{dry_left, dry_right}});
    }

private:
    bool prepare_buffer() {
        if (!room_is_finite(m_sample_rate) || !(m_sample_rate > 0.0f) ||
            !room_is_finite(m_max_distance) || !(m_max_distance > 0.0f) ||
            !room_is_finite(m_buffer_speed) || !(m_buffer_speed > 0.0f)) {
            m_last_status = ROOM_ERR_NOT_PREPARED;
            return false;
        }
        double max_delay_samples =
            static_cast<double>(m_max_distance) /
            static_cast<double>(m_buffer_speed) *
            static_cast<double>(m_sample_rate);
        if (!(max_delay_samples > 0.0) || max_delay_samples > 1.0e9) {
            m_last_status = ROOM_ERR_BUFFER_TOO_SMALL;
            return false;
        }
        int need = static_cast<int>(std::ceil(max_delay_samples)) + 4;
        m_capacity = room_next_power_of_two(need);
        if (m_capacity < 8 || m_capacity > (1 << 28)) {
            m_last_status = ROOM_ERR_BUFFER_TOO_SMALL;
            return false;
        }
        m_mask = m_capacity - 1;
        m_history[0].assign(static_cast<size_t>(m_capacity), 0.0f);
        m_history[1].assign(static_cast<size_t>(m_capacity), 0.0f);
        m_write_index = 0;
        return true;
    }

    // Evaluate a 16-path table against the current history/write position.
    // Each path uses linear interpolation of two adjacent history samples.
    RoomStereo render_paths(const std::array<RoomPath, 16>& paths) const {
        RoomStereo out = {{0.0f, 0.0f}};
        const float wp = static_cast<float>(m_write_index);
        for (size_t i = 0; i < paths.size(); ++i) {
            const RoomPath& p = paths[i];
            if (p.gain == 0.0f) {
                continue;
            }
            const float position = wp - p.delay_samples;
            const int iposition = static_cast<int>(std::floorf(position));
            const float fraction = position - static_cast<float>(iposition);

            const std::vector<float>& history = m_history[p.source & 1];
            const float y0 = history[iposition & m_mask];
            const float y1 = history[(iposition + 1) & m_mask];
            const float sample = y0 + (y1 - y0) * fraction;

            out[p.listener & 1] += p.gain * sample;
        }
        return out;
    }

    float m_sample_rate;
    float m_max_distance;
    float m_buffer_speed;

    bool m_initialization_successful = false;
    int m_last_status = ROOM_OK;

    int m_capacity = 0;
    int m_mask = 0;
    int m_write_index = 0;

    std::array<std::vector<float>, 2> m_history;

    RoomConfig m_config;
    std::array<RoomPath, 16> m_current_paths;
    std::array<RoomPath, 16> m_old_paths;
    std::array<RoomPath, 16> m_new_paths;

    int m_transition_total = 0;
    int m_transition_k = 0;

    RoomStereo m_last_early = {{0.0f, 0.0f}};
};

} // namespace nh_ugens
