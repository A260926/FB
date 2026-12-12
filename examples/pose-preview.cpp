#include <cstdlib>
#include "character.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

struct rng {
    uint32_t state;
    float next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) / 8388608.0f - 1.0f;
    }
    vec3 triple() { return vec3(next(), next(), next()); }
    quat rotation(float scale) {
        float x = next(), y = next(), z = next(), w = 2.0f + next();
        const float adjustment = scale / std::sqrt(x*x + y*y + z*z + w*w);
        return quat(w * adjustment, x * adjustment, y * adjustment, z * adjustment);
    }
};

struct dvec { double x, y, z; };
dvec lift(vec3 v) { return {v.x, v.y, v.z}; }
dvec add(dvec a, dvec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
dvec times(dvec v, double x) { return {x*v.x, x*v.y, x*v.z}; }
dvec cross_d(dvec a, dvec b) {
    return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}
dvec rotate_d(quat q, dvec v, bool inverse_sign) {
    const double w = inverse_sign ? -q.w : q.w;
    const dvec axis = {q.x, q.y, q.z};
    const dvec t = times(cross_d(axis, v), 2.0);
    return add(add(v, times(t, w)), cross_d(axis, t));
}
double error(vec3 observed, dvec want) {
    if (!std::isfinite(observed.x) || !std::isfinite(observed.y) || !std::isfinite(observed.z))
        return INFINITY;
    return std::max({std::abs(observed.x - want.x), std::abs(observed.y - want.y), std::abs(observed.z - want.z)});
}

struct workload {
    array1d<vec3> pos, norm, joint, posed, output_pos, output_norm;
    array1d<quat> rest, anim;
    array2d<float> weights;
    array2d<unsigned short> indices;
    int mode;

    workload(int vertices, int bones, int width, int kind, unsigned seed)
        : pos(vertices), norm(vertices), joint(bones), posed(bones), output_pos(vertices), output_norm(vertices),
          rest(bones), anim(bones), weights(vertices, width), indices(vertices, width), mode(kind) {
        rng rand{seed};
        const vec3 shift(kind == 3 ? 2048.0f : 0.0f, 0.0f, kind == 3 ? -1612.0f : 0.0f);
        for (int bone = 0; bone < bones; ++bone) {
            joint(bone) = rand.triple() + shift;
            rest(bone) = rand.rotation(kind == 2 ? 1.0f + 0.005f*rand.next() : 1.0f);
        }
        for (int v = 0; v < vertices; ++v) {
            pos(v) = 2.0f * rand.triple() + shift;
            norm(v) = vec3(0.6f, 0.8f, 0.2f) + 0.2f * rand.triple();
            for (int slot = 0; slot < width; ++slot) {
                weights(v, slot) = 0.0f;
                indices(v, slot) = 0;
            }
            if ((v % 53) == 0) continue;
            const int active = (kind == 1) ? 2 : width;
            for (int j = 0; j < active; ++j) {
                int slot = ((kind == 1) ? (v + j * 3) : j) % width;
                weights(v, slot) = (1.1f + rand.next()) / active;
                indices(v, slot) = static_cast<unsigned short>((v * (j + 7) + j * 31) % bones);
            }
        }
    }

    void pose(int phase) {
        rng rand{static_cast<uint32_t>(42491 + phase * 34897)};
        for (int bone = 0; bone < joint.size; ++bone) {
            posed(bone) = 2.0f * rand.triple();
            anim(bone) = rand.rotation(mode == 2 ? 1.0f + 0.007f*rand.next() : 1.0f);
        }
    }

    void compute() {
        linear_blend_skinning_positions(output_pos, pos, weights, indices, joint, rest, posed, anim);
        linear_blend_skinning_normals(output_norm, norm, weights, indices, rest, anim);
    }

    double compare() {
        double worst = 0.0;
        for (int v = 0; v < pos.size; ++v) {
            dvec vertex{}, normal{};
            for (int k = 0; k < weights.cols; ++k) {
                const int b = indices(v, k);
                const double w = weights(v, k);
                if (w <= 0.0) continue;
                const dvec delta = add(lift(pos(v)), times(lift(joint(b)), -1.0));
                const dvec world = rotate_d(anim(b), rotate_d(rest(b), delta, true), false);
                const dvec dir = rotate_d(anim(b), rotate_d(rest(b), lift(norm(v)), true), false);
                vertex = add(vertex, times(add(world, lift(posed(b))), w));
                normal = add(normal, times(dir, w));
            }
            const double n = std::sqrt(normal.x*normal.x + normal.y*normal.y + normal.z*normal.z);
            worst = std::max({worst, error(output_pos(v), vertex), error(output_norm(v), times(normal, 1/(n + 1.0e-8)))});
        }
        return worst;
    }
};

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    std::ifstream layouts(argv[1]);
    int vertices, bones, width, mode, repeat;
    unsigned seed;
    std::cout << std::setprecision(12);
    double worst = 0.0;
    while (layouts >> vertices >> bones >> width >> mode >> seed >> repeat) {
        workload input(vertices, bones, width, mode, seed);
        for (int phase : {1, 2, 1}) {
            input.pose(phase);
            input.compute();
            worst = std::max(worst, input.compare());
        }
        if (repeat < 10) continue;
        volatile float checksum = 0.0f;
        const auto start = std::clock();
        for (int iteration = 0; iteration < repeat; ++iteration) {
            input.pose(iteration % 7);
            input.compute();
            checksum = checksum + input.output_pos((iteration * 101) % vertices).x
                                + input.output_norm((iteration * 189) % vertices).z;
        }
        const auto seconds = double(std::clock() - start) / CLOCKS_PER_SEC;
        std::cout << "mesh CPU seconds " << mode << " (" << vertices << " vertices) " << ' ' << seconds << ' ' << checksum << '\n';
    }
    std::cout << "maximum component difference " << worst << '\n';
}
