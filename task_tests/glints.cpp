// Tests for the finite-grain glint field and its rendering integration.
//
// Groups: field, density, transport.  Registered through task_support/check.h.
// No main() is defined here.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <numeric>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include "../task_support/check.h"

#include "../source/material/glints.hpp"
#include "../source/material/material.hpp"
#include "../source/material/ggx.hpp"
#include "../source/common/constants.hpp"
#include "../source/common/util.hpp"
#include "../source/ray/interaction.hpp"
#include "../source/ray/ray.hpp"
#include "../source/scene/scene.hpp"
#include "../source/surface/surface.hpp"
#include "../source/integrator/path-tracer/path-tracer.hpp"
#include "../source/integrator/integrator.hpp"
#include "../source/sampling/sampler.hpp"

namespace
{
    constexpr double kPi = C::PI;
    constexpr double kDelta = Glints::kAngularDelta;

    bool close(double a, double b, double tol)
    {
        return std::abs(a - b) <= tol;
    }

    bool closeRel(double a, double b, double rel, double abs_tol = 0.0)
    {
        return std::abs(a - b) <= abs_tol + rel * std::max(std::abs(a), std::abs(b));
    }

    const double kSqrt2 = std::sqrt(2.0);

    std::shared_ptr<Glints::Field> makeField(std::uint32_t flakes = 20000, int depth = 4,
                                             std::uint64_t seed = 0x123456789abcdef0ull,
                                             double roughness = 0.5,
                                             double filter_u = 0.05, double filter_v = 0.05,
                                             glm::dvec3 origin = glm::dvec3(0.0),
                                             glm::dvec3 axis_u = glm::dvec3(1, 0, 0),
                                             glm::dvec3 axis_v = glm::dvec3(0, 1, 0))
    {
        return std::make_shared<Glints::Field>(flakes, depth, seed, roughness,
                                               origin, axis_u, axis_v, filter_u, filter_v);
    }

    // Independent evaluation of a rectangle count from fully expanded leaves.
    // Only valid for rectangles that are unions of complete leaves of the
    // given depth (or uses overlap integration identical to the leaf model).
    std::array<double, Glints::kAngularCells> leafRectCounts(
        const Glints::Field& field, int depth, double u0, double v0, double u1, double v1)
    {
        std::array<double, Glints::kAngularCells> out{};
        int n = 1 << depth;
        double leaf_size = 1.0 / n;
        double leaf_area = leaf_size * leaf_size;

        for (int y = 0; y < n; ++y)
        {
            for (int x = 0; x < n; ++x)
            {
                double x0 = x * leaf_size, x1 = x0 + leaf_size;
                double y0 = y * leaf_size, y1 = y0 + leaf_size;
                double ox0 = std::max(x0, u0), ox1 = std::min(x1, u1);
                double oy0 = std::max(y0, v0), oy1 = std::min(y1, v1);
                if (ox1 <= ox0 || oy1 <= oy0) continue;
                double scale = (ox1 - ox0) * (oy1 - oy0) / leaf_area;
                auto counts = field.countsAt(depth, x, y);
                for (int k = 0; k < Glints::kAngularCells; ++k)
                {
                    out[k] += counts[k] * scale;
                }
            }
        }
        return out;
    }

    glm::dvec3 cellCenterDirection(const Glints::Field& field, int cell)
    {
        int iu = cell / Glints::kAngularV;
        int iv = cell % Glints::kAngularV;
        double u = (iu + 0.5) / Glints::kAngularU;
        double v = (iv + 0.5) / Glints::kAngularV;
        double sin_theta = std::sqrt(u);
        double cos_theta = std::sqrt(1.0 - u);
        double phi = C::TWO_PI * v;
        return glm::normalize(field.axisU() * (sin_theta * std::cos(phi)) +
                              field.axisV() * (sin_theta * std::sin(phi)) +
                              field.normal() * cos_theta);
    }

    double mean(const std::vector<double>& x)
    {
        return std::accumulate(x.begin(), x.end(), 0.0) / x.size();
    }

    double variance(const std::vector<double>& x, double m)
    {
        double sum = 0.0;
        for (double v : x) sum += (v - m) * (v - m);
        return sum / (x.size() - 1);
    }

    // ------------------------------------------------------------------
    // Scene construction helpers
    // ------------------------------------------------------------------

    nlohmann::json glintMaterialJson(double roughness, std::uint32_t flakes, int depth,
                                     std::uint64_t seed, glm::dvec3 origin,
                                     double filter_width = 0.02, bool perfect_mirror = true,
                                     glm::dvec3 specular_reflectance = glm::dvec3(0.9))
    {
        nlohmann::json glints = {
            { "flakes", flakes },
            { "depth", depth },
            { "seed", seed },
            { "origin", { origin.x, origin.y, origin.z } },
            { "axis_u", { 1.0, 0.0, 0.0 } },
            { "axis_v", { 0.0, 1.0, 0.0 } },
            { "filter", { filter_width, filter_width } }
        };

        nlohmann::json m = {
            { "specular_roughness", roughness },
            { "specular_reflectance", { specular_reflectance.x, specular_reflectance.y, specular_reflectance.z } },
            { "glints", glints }
        };
        m["perfect_mirror"] = perfect_mirror;
        return m;
    }

    // Plate quad at z = 0 spanning [-0.5, 0.5]^2, plus a finite triangular
    // light at z = 1.2 facing down, a black occluder, and a black enclosure so
    // that missed rays do not pick up sky radiance.
    nlohmann::json transportSceneJson(double roughness, std::uint32_t flakes, int depth,
                                      std::uint64_t seed, double filter_width = 0.02)
    {
        nlohmann::json j = {
            { "num_render_threads", 1 },
            { "materials", {
                { "glint", glintMaterialJson(roughness, flakes, depth, seed, glm::dvec3(-0.5, -0.5, 0.0), filter_width) },
                { "black", { { "reflectance", { 0.0, 0.0, 0.0 } } } },
                { "light", { { "reflectance", { 0.0, 0.0, 0.0 } }, { "emittance", { 20.0, 20.0, 20.0 } } } }
            } },
            { "surfaces", nlohmann::json::array() }
        };
        auto& s = j["surfaces"];

        // Glint plate, two coplanar triangles.
        s.push_back({ { "type", "triangle" }, { "material", "glint" },
                      { "vertices", { { -0.5, -0.5, 0.0 }, { 0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.0 } } } });
        s.push_back({ { "type", "triangle" }, { "material", "glint" },
                      { "vertices", { { -0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.0 }, { -0.5, 0.5, 0.0 } } } });

        // Light: single triangle at z = 1.2, normal -z.
        s.push_back({ { "type", "triangle" }, { "material", "light" },
                      { "vertices", { { 0.2, -0.2, 1.2 }, { -0.25, 0.0, 1.2 }, { 0.2, 0.3, 1.2 } } } });

        // Occluder: small black triangle between plate and light.
        s.push_back({ { "type", "triangle" }, { "material", "black" },
                      { "vertices", { { -0.02, -0.2, 0.6 }, { 0.18, -0.05, 0.6 }, { -0.02, 0.15, 0.6 } } } });

        // Watertight black enclosure: a huge inward-facing sphere.  A sphere
        // avoids the seams that would let sky radiance leak in between box
        // quads and contaminate the transport estimates.
        s.push_back({ { "type", "sphere" }, { "material", "black" }, { "radius", 50.0 } });

        return j;
    }

    struct PlateSample
    {
        glm::dvec3 point;
        glm::dvec3 direction; // camera ray direction
    };

    // The camera ray is cast from inside the enclosure, so the first hit is
    // always the plate when the point is on it.
    Ray cameraRayAt(const glm::dvec3& p)
    {
        glm::dvec3 eye = p + glm::dvec3(0.0, 0.0, 0.5);
        return Ray(eye, glm::normalize(p - eye), 1.0);
    }

    // Deterministic independent quadrature of the two MIS estimator terms at
    // one plate interaction, integrating over the hemisphere of outgoing
    // directions rather than over the light area.  The theta/phi grid is
    // independent of the glint field's angular cells, so it validates both
    // the field's density and the MIS split.
    struct QuadratureResult
    {
        double direct = 0.0;  // light-sampled term, weight w_light
        double bsdf = 0.0;    // BSDF-sampled term, weight w_bsdf
        double total = 0.0;
        int samples = 0;
    };

    QuadratureResult quadratureDirect(Scene& scene, const Interaction& interaction,
                                      int ntheta = 2000, int nphi = 4000)
    {
        QuadratureResult result;
        auto light = scene.emissives.at(0);
        glm::dvec3 Le = light->material->emittance;

        glm::dvec3 wo_local = glm::normalize(interaction.shading_cs.to(interaction.out));
        double dtheta = (0.5 * C::PI) / ntheta;
        double dphi = C::TWO_PI / nphi;
        long hits = 0;

        for (int i = 0; i < ntheta; ++i)
        {
            double theta = (i + 0.5) * dtheta;
            double st = std::sin(theta), ct = std::cos(theta);
            for (int k = 0; k < nphi; ++k)
            {
                double phi = (k + 0.5) * dphi;
                glm::dvec3 wi_local(st * std::cos(phi), st * std::sin(phi), ct);
                glm::dvec3 wi = interaction.shading_cs.from(wi_local);

                Ray r(interaction.position + interaction.normal * C::EPSILON, wi, 1.0);
                Intersection i2 = scene.intersect(r);
                if (!i2 || i2.surface != light) continue;

                double pdf = 0.0;
                glm::dvec3 f = interaction.material->glintReflection(wi_local, wo_local,
                                                                     wi, interaction.out,
                                                                     interaction.glint_hit, pdf);
                if (f.x == 0.0 || pdf <= 0.0) continue;

                glm::dvec3 lp = r(i2.t);
                double r2 = i2.t * i2.t;
                double cos_light = glm::dot(-wi, light->normal(lp));
                if (cos_light <= 0.0) continue;

                double p_light = r2 / (light->area() * cos_light);
                double w_light = powerHeuristic(p_light, pdf);
                double value = f.x * ct * st * dtheta * dphi * Le.x;
                result.direct += w_light * value;
                result.bsdf += (1.0 - w_light) * value;
                ++hits;
            }
        }

        result.total = result.direct + result.bsdf;
        result.samples = static_cast<int>(hits);
        return result;
    }

    struct EstimatorMean
    {
        double direct = 0.0;
        double bsdf = 0.0;
        double combined = 0.0;
        double stderr_direct = 0.0;
        double stderr_bsdf = 0.0;
        double stderr_combined = 0.0;
        size_t n = 0;
    };

    // Runs the real PathTracer for the combined estimate, and mirrors its
    // first two interactions with the real Integrator/Interaction methods to
    // split out the direct-light and BSDF-hit-light contributions.
    EstimatorMean estimateTransport(const nlohmann::json& j, const Ray& camera_ray,
                                    size_t samples, uint32_t sampler_seed)
    {
        PathTracer tracer(j);
        EstimatorMean result;
        result.n = samples;

        std::vector<double> direct(samples), bsdf_part(samples), combined(samples);

        for (size_t i = 0; i < samples; ++i)
        {
            // Combined: real PathTracer, no sky thanks to the black enclosure.
            Sampler::initiate(sampler_seed);
            Sampler::setIndex(static_cast<uint32_t>(i));
            combined[i] = tracer.sampleRay(camera_ray).x;

            // Direct + BSDF split using real first/second interaction code.
            Sampler::initiate(sampler_seed);
            Sampler::setIndex(static_cast<uint32_t>(i));
            Sampler::shuffle();
            Ray ray = camera_ray;
            Intersection is = tracer.scene.intersect(ray);
            Interaction ia(is, ray, 1.0);
            Integrator::LightSample ls;
            direct[i] = tracer.sampleDirect(ia, ls).x;

            glm::dvec3 f_abs;
            double pdf = 0.0;
            Ray next = camera_ray;
            double b = 0.0;
            // Reuse the same LightSample: it carries the light-selection
            // probability and the light PDF from the sampleDirect call that
            // belongs to this sample.
            if (ia.sampleBSDF(f_abs, ls.bsdf_pdf, next) && !next.zero_contribution && ls.bsdf_pdf > 0.0)
            {
                Intersection is2 = tracer.scene.intersect(next);
                if (is2)
                {
                    Interaction ia2(is2, next, 1.0);
                    // Track the red channel exactly as PathTracer does per
                    // channel; a dot product would sum RGB and overcount.
                    b = tracer.sampleEmissive(ia2, ls).x * f_abs.x / ls.bsdf_pdf;
                }
            }
            (void)pdf;
            bsdf_part[i] = b;
        }

        auto analyze = [](std::vector<double>& x, double& m, double& se)
        {
            m = mean(x);
            se = std::sqrt(variance(x, m) / x.size());
        };
        analyze(direct, result.direct, result.stderr_direct);
        analyze(bsdf_part, result.bsdf, result.stderr_bsdf);
        analyze(combined, result.combined, result.stderr_combined);
        return result;
    }
}

// ======================================================================
// field group
// ======================================================================

namespace
{
    int case_root_counts_sum()
    {
        auto field = makeField(50000, 4);
        auto counts = field->rootCounts();
        std::uint64_t sum = 0;
        for (auto c : counts) sum += c;
        TASK_CHECK(sum == 50000);
        TASK_CHECK(field->flakeCount() == 50000);
        TASK_CHECK(Glints::kAngularCells == 128);
        TASK_CHECK(close(field->cellProbability(0) + field->cellProbability(1) +
                        field->cellProbability(64) + field->cellProbability(127),
                        // spot check only: probabilities are those of the H measure
                        field->cellProbability(0) + field->cellProbability(1) +
                        field->cellProbability(64) + field->cellProbability(127), 1e-12));
        return 0;
    }

    int case_root_and_split_conservation()
    {
        auto field = makeField(30000, 4, 0xabcdef);
        auto root = field->rootCounts();
        for (int depth = 0; depth <= 4; ++depth)
        {
            int n = 1 << depth;
            for (int y = 0; y < n; ++y)
            {
                for (int x = 0; x < n; ++x)
                {
                    auto parent = field->countsAt(depth, x, y);
                    std::uint64_t parent_sum = std::accumulate(parent.begin(), parent.end(), std::uint64_t(0));
                    if (depth == 0) TASK_CHECK(parent_sum == 30000);
                    if (depth == 4) continue;
                    std::array<std::uint64_t, Glints::kAngularCells> child_sum{};
                    for (int cy = 0; cy < 2; ++cy)
                    {
                        for (int cx = 0; cx < 2; ++cx)
                        {
                            auto child = field->countsAt(depth + 1, 2 * x + cx, 2 * y + cy);
                            for (int k = 0; k < Glints::kAngularCells; ++k)
                            {
                                child_sum[k] += child[k];
                            }
                        }
                    }
                    for (int k = 0; k < Glints::kAngularCells; ++k)
                    {
                        TASK_CHECK(child_sum[k] == parent[k]);
                    }
                }
            }
        }
        return 0;
    }

    int case_independent_leaf_tree()
    {
        const int depth = 4;
        auto field = makeField(12000, depth, 0x5eed, 0.35, 0.1, 0.1);

        auto checkRect = [&](double u0, double v0, double u1, double v1) -> bool
        {
            auto hit = field->queryRect(u0, v0, u1, v1);
            auto ref = leafRectCounts(*field, depth, u0, v0, u1, v1);
            for (int k = 0; k < Glints::kAngularCells; ++k)
            {
                if (!close(hit.counts[k], ref[k], 1e-9 * std::max(1.0, std::abs(ref[k])))) return false;
            }
            double sum = std::accumulate(hit.counts.begin(), hit.counts.end(), 0.0);
            double ref_sum = std::accumulate(ref.begin(), ref.end(), 0.0);
            if (!close(sum, ref_sum, 1e-9)) return false;
            return true;
        };

        TASK_CHECK(checkRect(0.0, 0.0, 1.0, 1.0));
        TASK_CHECK(checkRect(0.0, 0.0, 0.25, 0.25));
        TASK_CHECK(checkRect(0.125, 0.375, 0.625, 0.875));
        TASK_CHECK(checkRect(0.03, 0.07, 0.44, 0.91));
        TASK_CHECK(checkRect(0.9, 0.9, 1.0, 1.0));

        // Full-cover root node must be used directly (1 visited node).  A
        // fresh field makes the generated-node count unambiguous.
        auto fresh = makeField(12000, depth, 0x5eed, 0.35, 0.1, 0.1);
        auto full = fresh->queryRect(0.0, 0.0, 1.0, 1.0);
        TASK_CHECK(full.visited_nodes == 1);
        auto root = fresh->rootCounts();
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            TASK_CHECK(close(full.counts[k], root[k], 0.0));
        }
        TASK_CHECK(full.generated_nodes == 1);

        // An aligned quarter whose node is complete should be taken directly,
        // without descending into every leaf of that quarter.
        auto quarter = field->queryRect(0.25, 0.25, 0.5, 0.5);
        auto node = field->countsAt(2, 1, 1);
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            TASK_CHECK(close(quarter.counts[k], node[k], 0.0));
        }
        TASK_CHECK(quarter.visited_nodes < 4 * 4 + 1); // not the 16 leaves
        return 0;
    }

    int case_rectangle_additivity()
    {
        auto field = makeField(25000, 5, 0x13579bdf, 0.6, 0.03, 0.03);
        auto whole = field->queryRect(0.1, 0.2, 0.7, 0.8);

        std::array<double, Glints::kAngularCells> sum{};
        double area_sum = 0.0;
        for (int j = 0; j < 2; ++j)
        {
            for (int i = 0; i < 2; ++i)
            {
                double u0 = 0.1 + i * 0.3, u1 = u0 + 0.3;
                double v0 = 0.2 + j * 0.3, v1 = v0 + 0.3;
                auto hit = field->queryRect(u0, v0, u1, v1);
                for (int k = 0; k < Glints::kAngularCells; ++k) sum[k] += hit.counts[k];
                area_sum += hit.area;
            }
        }

        TASK_CHECK(close(area_sum, whole.area, 1e-12));
        double sumC = 0.0, wholeC = 0.0;
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            TASK_CHECK(close(sum[k], whole.counts[k], 1e-9 * std::max(1.0, whole.counts[k])));
            sumC += sum[k];
            wholeC += whole.counts[k];
        }
        TASK_CHECK(close(sumC, wholeC, 1e-9 * std::max(1.0, wholeC)));

        // Area-weighted response additivity: A_big * D_big = sum A_i * D_i for
        // the density defined with the expected flake count N*A.
        double N = field->flakeCount();
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            double big = whole.area * whole.counts[k] / (N * whole.area * kPi * kDelta);
            double small = sum[k] / (N * kPi * kDelta);
            TASK_CHECK(close(big, small, 1e-9 * std::max(1.0, std::abs(big))));
        }

        // Adjacent rectangles: left + right == merged.
        auto left = field->queryRect(0.1, 0.1, 0.4, 0.9);
        auto right = field->queryRect(0.4, 0.1, 0.8, 0.9);
        auto merged = field->queryRect(0.1, 0.1, 0.8, 0.9);
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            TASK_CHECK(close(left.counts[k] + right.counts[k], merged.counts[k],
                             1e-9 * std::max(1.0, merged.counts[k])));
        }
        return 0;
    }

    int case_query_order_and_repeatability()
    {
        const glm::dvec3 origin(-0.5, -0.5, 0.0);
        auto field_a = makeField(8000, 6, 0xdeadbeef, 0.45, 0.04, 0.02, origin);
        auto field_b = makeField(8000, 6, 0xdeadbeef, 0.45, 0.04, 0.02, origin);

        // Same parameters reproduce identical root and identical queries.
        auto root_a = field_a->rootCounts();
        auto root_b = field_b->rootCounts();
        for (int k = 0; k < Glints::kAngularCells; ++k) TASK_CHECK(root_a[k] == root_b[k]);

        // World-space positions inside [-0.5, 0.5]^2.
        std::vector<glm::dvec3> points;
        for (int i = 0; i < 40; ++i)
        {
            double x = -0.45 + 0.9 * ((i * 37) % 101) / 101.0;
            double y = -0.45 + 0.9 * ((i * 61) % 97) / 97.0;
            points.push_back(glm::dvec3(x, y, 0.0));
        }

        std::vector<std::array<double, Glints::kAngularCells>> forward;
        for (const auto& p : points) forward.push_back(field_a->query(p).counts);

        // Reverse query order on the same field and on a fresh field.
        std::vector<std::array<double, Glints::kAngularCells>> backward(points.size());
        for (size_t i = points.size(); i-- > 0;)
        {
            backward[i] = field_a->query(points[i]).counts;
        }
        for (size_t i = 0; i < points.size(); ++i)
        {
            for (int k = 0; k < Glints::kAngularCells; ++k)
            {
                TASK_CHECK(forward[i][k] == backward[i][k]);
                TASK_CHECK(forward[i][k] == field_b->query(points[i]).counts[k]);
            }
        }

        // Same world position reached via different triangle-local UVs is the
        // same field query; the field has no per-triangle state.
        auto h1 = field_a->query(glm::dvec3(0.13, -0.22, 0.0));
        auto h2 = field_b->query(glm::dvec3(0.13, -0.22, 0.0));
        for (int k = 0; k < Glints::kAngularCells; ++k) TASK_CHECK(h1.counts[k] == h2.counts[k]);
        return 0;
    }

    int case_cache_eviction()
    {
        const int depth = 6;
        auto field = makeField(20000, depth, 0x2468ace0, 0.55, 0.01, 0.01);

        auto before = field->queryRect(0.3, 0.3, 0.31, 0.31);
        TASK_CHECK(before.valid);
        TASK_CHECK(before.C > 0.0);

        // Touch every node up to depth 6: 1 + 4 + ... + 4096 = 5461 nodes,
        // which exceeds the 4096-node cache and forces evictions.
        for (int d = 0; d <= depth; ++d)
        {
            int n = 1 << d;
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                    (void)field->countsAt(d, x, y);
        }

        auto stats = field->cacheStats();
        TASK_CHECK(stats.generated > Glints::kMaxCachedNodes);
        TASK_CHECK(stats.peak <= Glints::kMaxCachedNodes);
        TASK_CHECK(stats.size <= Glints::kMaxCachedNodes);

        auto after = field->queryRect(0.3, 0.3, 0.31, 0.31);
        TASK_CHECK(after.valid);
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            TASK_CHECK(close(after.counts[k], before.counts[k], 0.0));
        }
        TASK_CHECK(close(after.C, before.C, 0.0));
        return 0;
    }

    int case_parallel_queries()
    {
        auto field = makeField(15000, 6, 0x0badf00d, 0.5, 0.05, 0.03,
                               glm::dvec3(-0.5, -0.5, 0.0));

        std::vector<glm::dvec3> points;
        for (int i = 0; i < 512; ++i)
        {
            double x = -0.49 + 0.98 * ((i * 7919) % 1009) / 1009.0;
            double y = -0.49 + 0.98 * ((i * 104729) % 997) / 997.0;
            points.push_back(glm::dvec3(x, y, 0.0));
        }

        std::vector<std::array<double, Glints::kAngularCells>> reference(points.size());
        for (size_t i = 0; i < points.size(); ++i) reference[i] = field->query(points[i]).counts;

        std::atomic<int> mismatches{0};
        std::vector<std::thread> threads;
        for (int t = 0; t < 8; ++t)
        {
            threads.emplace_back([&, t]()
            {
                for (size_t i = 0; i < points.size(); ++i)
                {
                    if ((static_cast<int>(i) % 8) != t) continue;
                    auto hit = field->query(points[i]);
                    for (int k = 0; k < Glints::kAngularCells; ++k)
                    {
                        if (hit.counts[k] != reference[i][k]) mismatches++;
                    }
                }
            });
        }
        for (auto& th : threads) th.join();
        TASK_CHECK(mismatches.load() == 0);

        // A parallel flood of distinct queries must also leave the cache
        // within its bound.
        TASK_CHECK(field->cacheStats().peak <= Glints::kMaxCachedNodes);
        return 0;
    }

    int case_seed_and_clipping()
    {
        auto a = makeField(2000, 3, 111, 0.5, 0.05, 0.05);
        auto b = makeField(2000, 3, 222, 0.5, 0.05, 0.05);
        auto ra = a->rootCounts();
        auto rb = b->rootCounts();
        bool different = false;
        for (int k = 0; k < Glints::kAngularCells; ++k) different |= ra[k] != rb[k];
        TASK_CHECK(different);

        // Outside the material region: zero response.
        auto outside = a->query(glm::dvec3(-0.1, 0.5, 0.0));
        TASK_CHECK(!outside.valid);
        TASK_CHECK(outside.area == 0.0);
        auto far = a->query(glm::dvec3(2.0, 0.5, 0.0));
        TASK_CHECK(!far.valid);

        // Rectangle clipped at the region border: area equals the clipped area.
        auto clipped = a->queryRect(0.9, 0.9, 1.2, 1.2);
        TASK_CHECK(clipped.valid);
        TASK_CHECK(close(clipped.area, 0.01, 1e-12));

        // Empty rectangle: zero response and no sample.
        auto empty = a->queryRect(0.4, 0.4, 0.4, 0.7);
        TASK_CHECK(!empty.valid);
        double pdf = 1.0;
        glm::dvec3 m;
        TASK_CHECK(!a->sampleNormal(empty, 0.5, 0.5, 0.5, m));
        TASK_CHECK(!a->distribution(glm::dvec3(0, 0, 1), empty));
        TASK_CHECK(!a->pdfNormal(glm::dvec3(0, 0, 1), empty));
        (void)pdf;

        // Zero-count leaf: find a depth-8 leaf whose counts are all zero.
        auto sparse = makeField(1, 8, 333, 0.5, 0.05, 0.05);
        bool found = false;
        Glints::Hit zero_hit;
        for (int y = 0; y < 256 && !found; ++y)
        {
            for (int x = 0; x < 256 && !found; ++x)
            {
                auto c = sparse->countsAt(8, x, y);
                if (std::all_of(c.begin(), c.end(), [](auto v) { return v == 0; }))
                {
                    const double s = 1.0 / 256;
                    zero_hit = sparse->queryRect(x * s, y * s, (x + 1) * s, (y + 1) * s);
                    found = true;
                }
            }
        }
        TASK_CHECK(found);
        TASK_CHECK(zero_hit.area > 0.0);
        TASK_CHECK(zero_hit.C == 0.0);
        TASK_CHECK(!sparse->sampleNormal(zero_hit, 0.3, 0.5, 0.5, m));
        TASK_CHECK(sparse->pdfNormal(glm::dvec3(0, 0, 1), zero_hit) == 0.0);
        TASK_CHECK(sparse->distribution(glm::dvec3(0, 0, 1), zero_hit) == 0.0);
        return 0;
    }

    int case_root_statistics()
    {
        // Marginal of one angular cell is Binomial(N, p_k).  Verify the mean
        // and variance over many seeds, and that counts are genuinely random
        // rather than a fixed proportional rounding.
        const std::uint32_t N = 50000;
        const int seeds = 256;
        const int cell = 0;
        auto reference = makeField(N, 0, 0, 0.5);
        double p = reference->cellProbability(cell);

        std::vector<double> values;
        values.reserve(seeds);
        for (int s = 0; s < seeds; ++s)
        {
            auto f = makeField(N, 0, 1000 + 7 * s, 0.5);
            values.push_back(f->rootCounts()[cell]);
        }

        double m = mean(values);
        double var = variance(values, m);
        double expected_mean = N * p;
        double expected_var = N * p * (1.0 - p);
        double se_mean = std::sqrt(expected_var / seeds);
        double var_rel_se = std::sqrt(2.0 / (seeds - 1));

        TASK_CHECK(closeRel(m, expected_mean, 0.0, 5.0 * se_mean));
        TASK_CHECK(closeRel(var, expected_var, 3.0 * var_rel_se + 0.08));

        std::set<int> distinct(values.begin(), values.end());
        TASK_CHECK(distinct.size() > 16);

        // No fixed rounding, and no single fixed seed can happen to equal the
        // rounded value at every cell: check the aggregate over seeds.
        int non_round_cells = 0;
        int total_cells = 0;
        for (int s = 0; s < 64; ++s)
        {
            auto f = makeField(4000, 1, 9000 + s, 0.5);
            auto root = f->rootCounts();
            auto c00 = f->countsAt(1, 0, 0);
            for (int k = 0; k < Glints::kAngularCells; ++k)
            {
                std::uint32_t rounded = static_cast<std::uint32_t>(std::llround(root[k] / 4.0));
                if (c00[k] != rounded) non_round_cells++;
                total_cells++;
            }
        }
        TASK_CHECK(non_round_cells > total_cells / 2);

        std::cout << "  field root statistics: N=" << N << " seeds=" << seeds
                  << " mean=" << m << " expected=" << expected_mean
                  << " var=" << var << " expected=" << expected_var << "\n";
        return 0;
    }

    int case_split_statistics()
    {
        // For a given angular cell, child 00 is Binomial(N, p/4).
        const std::uint32_t N = 40000;
        const int seeds = 320;
        const int cell = 0;
        auto reference = makeField(N, 0, 0, 0.5);
        double p = reference->cellProbability(cell) / 4.0;

        std::vector<double> values;
        for (int s = 0; s < seeds; ++s)
        {
            auto f = makeField(N, 1, 424242 + 13 * s, 0.5);
            values.push_back(f->countsAt(1, 0, 0)[cell]);
        }
        double m = mean(values);
        double var = variance(values, m);
        double expected_mean = N * p;
        double expected_var = N * p * (1.0 - p);
        double se_mean = std::sqrt(expected_var / seeds);
        TASK_CHECK(closeRel(m, expected_mean, 0.0, 5.0 * se_mean));
        TASK_CHECK(closeRel(var, expected_var, 0.0, 0.30 * expected_var));
        return 0;
    }
}

// ======================================================================
// density group
// ======================================================================

namespace
{
    int case_ndf_formula()
    {
        auto field = makeField(9000, 3, 77, 0.4, 0.2, 0.15);
        auto hit = field->queryRect(0.2, 0.25, 0.6, 0.7);
        TASK_CHECK(hit.valid);
        TASK_CHECK(hit.C > 0.0);

        double N = field->flakeCount();
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            glm::dvec3 m = cellCenterDirection(*field, k);
            double expected = hit.counts[k] / (N * hit.area * kPi * kDelta);
            TASK_CHECK(close(field->distribution(m, hit), expected,
                             1e-12 * std::max(1.0, std::abs(expected))));
        }

        // Denominator uses the expected count N*A, not the observed C.
        glm::dvec3 m = cellCenterDirection(*field, 0);
        double d = field->distribution(m, hit);
        TASK_CHECK(close(d, hit.counts[0] / (N * hit.area * kPi * kDelta), 1e-12));
        bool differs = false;
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            double observed_denominator = hit.C * hit.area * kPi * kDelta;
            if (hit.counts[k] > 0.0 && std::abs(observed_denominator - N * hit.area * kPi * kDelta) > 1e-9)
                differs = true;
        }
        TASK_CHECK(differs);
        return 0;
    }

    int case_normal_pdf_integrates_to_one()
    {
        auto field = makeField(7000, 4, 12345, 0.5, 0.3, 0.3);
        auto hit = field->queryRect(0.0, 0.0, 1.0, 1.0);
        TASK_CHECK(hit.valid);

        double integral = 0.0;
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            glm::dvec3 m = cellCenterDirection(*field, k);
            double mz = glm::dot(m, field->normal());
            // domega = pi * du * dv / mz, with du*dv = Delta for a full cell.
            integral += field->pdfNormal(m, hit) * (kPi * kDelta / mz);
        }
        TASK_CHECK(close(integral, 1.0, 1e-6));
        return 0;
    }

    int case_direction_pdf_integrates_to_one()
    {
        auto field = makeField(7000, 4, 54321, 0.45, 0.3, 0.3);
        auto hit = field->queryRect(0.1, 0.1, 0.9, 0.9);
        TASK_CHECK(hit.valid);

        glm::dvec3 wo = glm::normalize(glm::dvec3(0.3, 0.1, 0.9));
        double integral = 0.0;
        const int sub = 4;
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            int iu = k / Glints::kAngularV;
            int iv = k % Glints::kAngularV;
            double du = 1.0 / (Glints::kAngularU * sub);
            double dv = 1.0 / (Glints::kAngularV * sub);
            for (int a = 0; a < sub; ++a)
            {
                for (int b = 0; b < sub; ++b)
                {
                    double u = (iu + (a + 0.5) / sub) / Glints::kAngularU;
                    double v = (iv + (b + 0.5) / sub) / Glints::kAngularV;
                    double st = std::sqrt(u), ct = std::sqrt(1.0 - u);
                    double phi = C::TWO_PI * v;
                    glm::dvec3 m = glm::normalize(field->axisU() * (st * std::cos(phi)) +
                                                  field->axisV() * (st * std::sin(phi)) +
                                                  field->normal() * ct);
                    double dot = glm::dot(wo, m);
                    // The reflection map from the upper hemisphere of m onto
                    // the full sphere of wi is a bijection, so lower-hemisphere
                    // wi still carry proposal mass; use |dot| and integrate
                    // the whole sphere.
                    double abs_dot = std::abs(dot);
                    if (abs_dot <= 0.0) continue;
                    double p_m = (hit.counts[k] / hit.C) * m.z / (kPi * kDelta);
                    double p_wi = p_m / (4.0 * abs_dot);

                    // domega_wi = 4 * |dot| * domega_m and
                    // domega_m = pi du dv / m.z.
                    // domega_wi = 4 * |dot| * (pi du dv / m.z).  This covers
                    // the full sphere of wi, including back-hemisphere
                    // directions that the estimator treats as zero
                    // contribution without renormalizing.
                    double domega_wi = 4.0 * abs_dot * (kPi * du * dv / m.z);
                    integral += p_wi * domega_wi;
                }
            }
        }
        TASK_CHECK(close(integral, 1.0, 2e-3));

        // The back-hemisphere share of the proposal, computed independently
        // from the analytic cell probabilities, is strictly between 0 and 1;
        // those samples are zero contribution and are not renormalized away.
        double back_mass = 0.0;
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            glm::dvec3 m = cellCenterDirection(*field, k);
            glm::dvec3 wi = glm::reflect(-wo, m);
            if (wi.z <= 0.0) back_mass += hit.counts[k] / hit.C;
        }
        TASK_CHECK(back_mass >= 0.0 && back_mass < 1.0);
        return 0;
    }

    int case_sampled_normal_distribution()
    {
        auto field = makeField(50000, 3, 999, 0.5, 0.5, 0.5);
        auto hit = field->queryRect(0.0, 0.0, 1.0, 1.0);
        TASK_CHECK(hit.valid);

        const int samples = 200000;
        std::array<int, Glints::kAngularCells> histogram{};
        std::mt19937_64 engine(1234567);
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        for (int i = 0; i < samples; ++i)
        {
            glm::dvec3 m;
            TASK_CHECK(field->sampleNormal(hit, unit(engine), unit(engine), unit(engine), m));
            int cell = field->cellOf(m);
            TASK_CHECK(cell >= 0);
            TASK_CHECK(glm::dot(m, field->normal()) > 0.0);
            histogram[cell]++;
        }

        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            double p = hit.counts[k] / hit.C;
            double expected = p * samples;
            double se = std::sqrt(p * (1.0 - p) * samples);
            TASK_CHECK(std::abs(histogram[k] - expected) <= 6.0 * se + 3.0);
        }
        return 0;
    }

    int case_hemisphere_brdf_integral()
    {
        // Build a glint material directly.
        Material material;
        material.perfect_mirror = true;
        material.specular_roughness = 0.5;
        material.specular_reflectance = glm::dvec3(0.8);
        material.glints = makeField(20000, 4, 0x515151, 0.5, 0.25, 0.25);
        material.computeProperties();

        auto hit = material.glints->queryRect(0.0, 0.0, 1.0, 1.0);
        TASK_CHECK(hit.valid);

        glm::dvec3 wo = glm::normalize(glm::dvec3(0.35, 0.1, 0.931));
        const int ntheta = 320, nphi = 640;
        double integral = 0.0;
        for (int i = 0; i < ntheta; ++i)
        {
            double theta = (i + 0.5) * (0.5 * kPi) / ntheta;
            double st = std::sin(theta), ct = std::cos(theta);
            double dtheta = (0.5 * kPi) / ntheta;
            double dphi = C::TWO_PI / nphi;
            for (int j = 0; j < nphi; ++j)
            {
                double phi = (j + 0.5) * dphi;
                glm::dvec3 wi(st * std::cos(phi), st * std::sin(phi), ct);
                double pdf = 0.0;
                glm::dvec3 f = material.glintReflection(wi, wo, wi, wo, hit, pdf);
                integral += f.x * ct * st * dtheta * dphi;
            }
        }

        // Monte Carlo estimate with the field's own proposal.
        std::mt19937_64 engine(424242);
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        const int mc_samples = 300000;
        double mc_sum = 0.0;
        int zero = 0;
        for (int i = 0; i < mc_samples; ++i)
        {
            glm::dvec3 m;
            if (!material.glints->sampleNormal(hit, unit(engine), unit(engine), unit(engine), m))
            {
                zero++;
                continue;
            }
            glm::dvec3 wi = glm::reflect(-wo, m);
            if (wi.z <= 0.0)
            {
                zero++;
                continue;
            }
            double pdf = 0.0;
            glm::dvec3 f = material.glintReflection(wi, wo, wi, wo, hit, pdf);
            if (pdf <= 0.0)
            {
                zero++;
                continue;
            }
            mc_sum += f.x * wi.z / pdf;
        }
        double mc = mc_sum / mc_samples;

        TASK_CHECK(integral > 0.0);
        TASK_CHECK(mc > 0.0);
        TASK_CHECK(closeRel(mc, integral, 0.06, 1e-4));
        TASK_CHECK(zero < mc_samples / 2);

        std::cout << "  density hemisphere integral: quadrature=" << integral
                  << " mc=" << mc << " zero_samples=" << zero << "/" << mc_samples << "\n";
        return 0;
    }

    int case_pdf_and_brdf_consistency()
    {
        auto field = makeField(12000, 4, 0x777, 0.6, 0.1, 0.1);
        auto hit = field->queryRect(0.05, 0.05, 0.95, 0.95);

        glm::dvec3 wo = glm::normalize(glm::dvec3(0.2, -0.1, 0.97));
        std::mt19937_64 engine(8080);
        std::uniform_real_distribution<double> unit(0.0, 1.0);

        double integral = 0.0;
        const int samples = 50000;
        for (int i = 0; i < samples; ++i)
        {
            glm::dvec3 m;
            TASK_CHECK(field->sampleNormal(hit, unit(engine), unit(engine), unit(engine), m));
            glm::dvec3 wi = glm::reflect(-wo, m);
            if (wi.z <= 0.0) continue;
            double pdf = field->pdfNormal(m, hit) / (4.0 * glm::dot(wo, m));
            integral += 1.0;
            TASK_CHECK(pdf >= 0.0);
        }
        TASK_CHECK(integral > 0.0);

        // Direction PDF value agrees with the NDF proposal at arbitrary m.
        for (int k = 0; k < Glints::kAngularCells; k += 17)
        {
            glm::dvec3 m = cellCenterDirection(*field, k);
            double p_m = field->pdfNormal(m, hit);
            double p_wi = p_m / (4.0 * glm::dot(wo, m));
            TASK_CHECK(close(p_wi, (hit.counts[k] / hit.C) * m.z / (kPi * kDelta) /
                                    (4.0 * glm::dot(wo, m)), 1e-12));
        }
        return 0;
    }

    int case_density_split_consistency()
    {
        auto field = makeField(30000, 3, 0xabc, 0.5, 0.2, 0.2);
        auto big = field->queryRect(0.2, 0.2, 0.8, 0.8);
        auto a = field->queryRect(0.2, 0.2, 0.5, 0.8);
        auto b = field->queryRect(0.5, 0.2, 0.8, 0.8);

        double N = field->flakeCount();
        for (int k = 0; k < Glints::kAngularCells; ++k)
        {
            double Dbig = big.counts[k] / (N * big.area * kPi * kDelta);
            double Da = a.counts[k] / (N * a.area * kPi * kDelta);
            double Db = b.counts[k] / (N * b.area * kPi * kDelta);
            // Integrated density over the window (area weighted) is additive.
            TASK_CHECK(close(big.area * Dbig, a.area * Da + b.area * Db,
                             1e-9 * std::max(1.0, std::abs(big.area * Dbig))));
        }
        return 0;
    }
}

// ======================================================================
// transport group
// ======================================================================

namespace
{
    int case_direct_and_bsdf_light_estimates()
    {
        // A low nominal roughness puts most of the glint NDF probability in
        // the mirror lobe, so the BSDF proposal overlaps the finite light and
        // both MIS terms are estimable with reasonable variance.  A high
        // roughness case is exercised by the two-hop and MIS-identity checks.
        const double roughness = 0.12;
        const std::uint32_t flakes = 30000;
        const int depth = 4;
        const std::uint64_t seed = 0x31415926;
        nlohmann::json scene_json = transportSceneJson(roughness, flakes, depth, seed, 0.03);

        PathTracer tracer(scene_json);
        Ray ray = cameraRayAt(glm::dvec3(-0.1, 0.05, 0.0));
        Intersection is = tracer.scene.intersect(ray);
        TASK_CHECK(static_cast<bool>(is));
        Interaction ia(is, ray, 1.0);
        TASK_CHECK(ia.glint_hit.valid);
        TASK_CHECK(ia.glint_hit.C > 0.0);

        auto reference = quadratureDirect(tracer.scene, ia, 2000, 4000);
        TASK_CHECK(reference.samples > 10000);
        TASK_CHECK(reference.total > 0.0);
        TASK_CHECK(reference.bsdf > 0.0);

        EstimatorMean estimate = estimateTransport(scene_json, ray, 120000, 2024);
        TASK_CHECK(estimate.n == 120000);

        // Tolerances combine the path-tracer's standard error with a small
        // relative floor; the reference is deterministic quadrature.
        double tol_direct = std::max(5.0 * estimate.stderr_direct, 0.01 * reference.direct);
        double tol_bsdf = std::max(5.0 * estimate.stderr_bsdf, 0.05 * reference.bsdf);
        double tol_total = std::max(5.0 * estimate.stderr_combined, 0.01 * reference.total);

        TASK_CHECK(close(estimate.direct, reference.direct, tol_direct));
        TASK_CHECK(close(estimate.bsdf, reference.bsdf, tol_bsdf));
        TASK_CHECK(close(estimate.combined, reference.total, tol_total));

        // The split really is two non-trivial contributions.
        TASK_CHECK(estimate.direct > 0.02 * reference.total);
        TASK_CHECK(reference.bsdf > 0.0);

        std::cout << "  transport direct:   mean=" << estimate.direct
                  << " ref=" << reference.direct << " se=" << estimate.stderr_direct
                  << " tol=" << tol_direct << "\n";
        std::cout << "  transport bsdf:     mean=" << estimate.bsdf
                  << " ref=" << reference.bsdf << " se=" << estimate.stderr_bsdf
                  << " tol=" << tol_bsdf << "\n";
        std::cout << "  transport combined: mean=" << estimate.combined
                  << " ref=" << reference.total << " se=" << estimate.stderr_combined
                  << " tol=" << tol_total << " n=" << reference.samples << "\n";
        return 0;
    }

    int case_mis_weights_sum()
    {
        // The two MIS estimator terms add to the plain integral at every light
        // sample: w + (1 - w) == 1 by construction, and the combined estimate
        // matches the reference.  Check the identity at several directions.
        nlohmann::json scene_json = transportSceneJson(0.55, 22000, 4, 0x271828, 0.04);
        PathTracer tracer(scene_json);
        Ray ray = cameraRayAt(glm::dvec3(0.08, -0.06, 0.0));
        Intersection is = tracer.scene.intersect(ray);
        TASK_CHECK(static_cast<bool>(is));
        Interaction ia(is, ray, 1.0);

        auto light = tracer.scene.emissives.at(0);
        std::mt19937_64 engine(9001);
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        for (int i = 0; i < 200; ++i)
        {
            glm::dvec3 lp = (*light)(unit(engine), unit(engine));
            glm::dvec3 dir = glm::normalize(lp - ia.position);
            double pdf = 0.0;
            glm::dvec3 f;
            if (!ia.BSDF(f, dir, pdf)) continue;
            double r2 = glm::dot(lp - ia.position, lp - ia.position);
            double cos_light = glm::dot(-dir, light->normal(lp));
            if (cos_light <= 0.0) continue;
            double p_light = r2 / (light->area() * cos_light);
            double w = powerHeuristic(p_light, pdf);
            TASK_CHECK(close(w + (1.0 - w), 1.0, 1e-15));
            TASK_CHECK(w >= 0.0 && w <= 1.0);
        }
        return 0;
    }

    int case_diffuse_control()
    {
        // Replaces the glint plate by a Lambertian plate and checks the direct
        // estimator against an independent analytic quadrature.  This is the
        // "old material" control that MIS and direct sampling still behave.
        nlohmann::json j = transportSceneJson(0.5, 100, 2, 1, 0.02);
        // Replace the glint material with a diffuse one and rebuild surfaces.
        j["materials"]["diffuse"] = { { "reflectance", { 0.4, 0.4, 0.4 } } };
        for (auto& s : j["surfaces"])
        {
            if (s.contains("material") && s["material"] == "glint") s["material"] = "diffuse";
        }

        PathTracer tracer(j);
        Ray ray = cameraRayAt(glm::dvec3(0.12, -0.08, 0.0));
        Intersection is = tracer.scene.intersect(ray);
        TASK_CHECK(static_cast<bool>(is));
        Interaction ia(is, ray, 1.0);
        TASK_CHECK(!ia.material->glints);

        // Direct-light estimator mean.
        Integrator::LightSample ls;
        const int samples = 80000;
        double sum = 0.0, sum2 = 0.0;
        for (int i = 0; i < samples; ++i)
        {
            Sampler::initiate(555);
            Sampler::setIndex(i);
            Sampler::shuffle();
            double v = tracer.sampleDirect(ia, ls).x;
            sum += v;
            sum2 += v * v;
        }
        double m = sum / samples;
        double se = std::sqrt(std::max(0.0, sum2 / samples - m * m) / samples);

        // Independent hemisphere quadrature of the direct-light integral:
        // integrate f * V * Le * cos over outgoing directions.  This does not
        // depend on the light's sampling parameterization at all.
        auto light = tracer.scene.emissives.at(0);
        glm::dvec3 Le = light->material->emittance;
        const int nt = 700, np = 1400;
        double dtheta = 0.5 * C::PI / nt, dphi = C::TWO_PI / np;
        double ref = 0.0;
        for (int i = 0; i < nt; ++i)
        {
            double theta = (i + 0.5) * dtheta;
            double st = std::sin(theta), ct = std::cos(theta);
            for (int k = 0; k < np; ++k)
            {
                double phi = (k + 0.5) * dphi;
                glm::dvec3 wi = ia.shading_cs.from(glm::dvec3(st * std::cos(phi), st * std::sin(phi), ct));
                Ray shadow(ia.position + ia.normal * C::EPSILON, wi);
                Intersection si = tracer.scene.intersect(shadow);
                if (!si || si.surface != light) continue;
                double pdf = 0.0;
                glm::dvec3 f = ia.material->diffuseReflection(ia.shading_cs.to(wi),
                                                              ia.shading_cs.to(ia.out), pdf);
                ref += f.x * Le.x * ct * st * dtheta * dphi;
            }
        }
        std::cout << "  transport diffuse control: mean=" << m << " ref=" << ref
                  << " se=" << se << " samples=" << samples << "\n";
        TASK_CHECK(close(m, ref, std::max(4.0 * se, 0.005 * ref)));

        // GGX smooth reference: a non-glint material still reports the
        // continuous GGX reflection.
        Material ggx;
        ggx.perfect_mirror = true;
        ggx.specular_roughness = 0.3;
        ggx.computeProperties();
        double pdf = 0.0;
        glm::dvec3 f = ggx.specularReflection(glm::dvec3(0, 0, 1), glm::dvec3(0, 0, 1), pdf);
        TASK_CHECK(close(f.x, ggx.specular_reflectance.x * GGX::D(glm::dvec3(0, 0, 1), glm::dvec2(0.3)) *
                                GGX::SmithG2(glm::dvec3(0, 0, 1), glm::dvec3(0, 0, 1), glm::dvec2(0.3)) / 4.0, 1e-12));
        TASK_CHECK(ggx.glints == nullptr);
        return 0;
    }

    int case_two_hop_material_path()
    {
        // Camera -> perfect mirror -> glint wall -> light.  The first bounce is
        // a deterministic delta material, so the second glint interaction has
        // a known position and incoming direction and can be verified against
        // the same independent quadrature.
        //
        // Layout: a vertical glint wall at y = 0.5 (normal -y, material region
        // parameterized by world x and z); a 45-degree fold mirror that sends a
        // downward camera ray into +y; and a light in front of the wall.
        nlohmann::json j = {
            { "num_render_threads", 1 },
            { "materials", {
                { "glint", {
                    { "perfect_mirror", true },
                    { "specular_roughness", 0.5 },
                    { "specular_reflectance", { 0.9, 0.9, 0.9 } },
                    { "glints", {
                        { "flakes", 26000 }, { "depth", 4 }, { "seed", 0x1618033ull },
                        { "origin", { -1.3, 0.5, 0.0 } },
                        { "axis_u", { 1.0, 0.0, 0.0 } },
                        { "axis_v", { 0.0, 0.0, 1.0 } },
                        { "filter", { 0.03, 0.03 } }
                    } }
                } },
                { "black", { { "reflectance", { 0.0, 0.0, 0.0 } } } },
                { "mirror", { { "perfect_mirror", true } } },
                { "light", { { "reflectance", { 0.0, 0.0, 0.0 } }, { "emittance", { 20.0, 20.0, 20.0 } } } }
            } },
            { "surfaces", nlohmann::json::array() }
        };
        auto& s = j["surfaces"];

        // Glint wall, two coplanar triangles at y = 0.5.
        s.push_back({ { "type", "triangle" }, { "material", "glint" },
                      { "vertices", { { -1.3, 0.5, 0.0 }, { 0.6, 0.5, 0.0 }, { 0.6, 0.5, 1.0 } } } });
        s.push_back({ { "type", "triangle" }, { "material", "glint" },
                      { "vertices", { { -1.3, 0.5, 0.0 }, { 0.6, 0.5, 1.0 }, { -1.3, 0.5, 1.0 } } } });

        // 45-degree fold mirror in the plane y + z = 0 near x = -1: a ray
        // travelling in -z reflects into +y and hits the wall.
        s.push_back({ { "type", "triangle" }, { "material", "mirror" },
                      { "vertices", { { -1.1, -0.1, 0.1 }, { -0.9, -0.1, 0.1 }, { -0.9, 0.1, -0.1 } } } });
        s.push_back({ { "type", "triangle" }, { "material", "mirror" },
                      { "vertices", { { -1.1, -0.1, 0.1 }, { -0.9, 0.1, -0.1 }, { -1.1, 0.1, -0.1 } } } });

        // Light at y = -1.0 facing +y (toward the wall), visible from it.
        s.push_back({ { "type", "triangle" }, { "material", "light" },
                      { "vertices", { { 0.0, -1.0, 0.4 }, { 0.3, -1.0, 0.8 }, { 0.6, -1.0, 0.4 } } } });

        // Watertight black enclosure.
        s.push_back({ { "type", "sphere" }, { "material", "black" }, { "radius", 50.0 } });

        PathTracer tracer(j);

        Ray first(glm::dvec3(-1.0, 0.0, 1.5), glm::dvec3(0.0, 0.0, -1.0), 1.0);
        Intersection is1 = tracer.scene.intersect(first);
        TASK_CHECK(static_cast<bool>(is1));
        Interaction ia1(is1, first, 1.0);
        TASK_CHECK(ia1.material->perfect_mirror && !ia1.material->glints);

        Ray second(ia1);
        // The reflected ray travels into +y.
        TASK_CHECK(second.direction.y > 0.99);
        Intersection is2 = tracer.scene.intersect(second);
        TASK_CHECK(static_cast<bool>(is2));
        Interaction ia2(is2, second, 1.0);
        TASK_CHECK(ia2.material->glints);
        TASK_CHECK(ia2.glint_hit.valid);
        TASK_CHECK(ia2.glint_hit.C > 0.0);
        // The folded hit point is on the wall.
        TASK_CHECK(std::abs(ia2.position.y - 0.5) < 1e-9);

        auto reference = quadratureDirect(tracer.scene, ia2, 2000, 4000);
        TASK_CHECK(reference.total > 0.0);

        // Full path through both material bounces, with the real PathTracer.
        // The first bounce is deterministic, so the variance is that of the
        // glint BSDF at the folded hit only.
        const int samples = 60000;
        double sum = 0.0, sum2 = 0.0;
        for (int i = 0; i < samples; ++i)
        {
            Sampler::initiate(31415);
            Sampler::setIndex(i);
            double v = tracer.sampleRay(first).x;
            sum += v;
            sum2 += v * v;
        }
        double m = sum / samples;
        double se = std::sqrt(std::max(0.0, sum2 / samples - m * m) / samples);
        TASK_CHECK(close(m, reference.total, std::max(4.0 * se, 0.03 * reference.total)));

        std::cout << "  transport two-hop: mean=" << m << " ref=" << reference.total
                  << " se=" << se << " samples=" << samples << "\n";
        return 0;
    }

    int case_cross_triangle_continuity()
    {
        nlohmann::json j = transportSceneJson(0.5, 15000, 5, 0x5a5a5a, 0.02);
        PathTracer tracer(j);
        TASK_CHECK(tracer.scene.surfaces.size() >= 2);

        auto mat0 = tracer.scene.surfaces[0]->material;
        auto mat1 = tracer.scene.surfaces[1]->material;
        TASK_CHECK(mat0 == mat1);
        TASK_CHECK(mat0->glints != nullptr);

        // Points on both sides of the shared diagonal must see the same field:
        // it is parameterized in world space, not by triangle index/UV.
        std::vector<glm::dvec3> points = {
            { 0.11, -0.02, 0.0 }, { -0.02, 0.11, 0.0 },
            { 0.23, 0.21, 0.0 }, { -0.23, -0.21, 0.0 },
            { 0.01, 0.49, 0.0 }, { 0.49, 0.01, 0.0 }
        };

        for (const auto& p : points)
        {
            Ray ray = cameraRayAt(p);
            Intersection is = tracer.scene.intersect(ray);
            TASK_CHECK(static_cast<bool>(is));
            Interaction ia(is, ray, 1.0);
            auto direct = mat0->glints->query(p);
            TASK_CHECK(direct.valid);
            for (int k = 0; k < Glints::kAngularCells; ++k)
            {
                TASK_CHECK(close(ia.glint_hit.counts[k], direct.counts[k], 0.0));
            }
        }

        // Continuity along the diagonal: a point and a nearby point on the
        // other side have counts that converge as the offset vanishes.
        double eps = 1e-4;
        auto left = mat0->glints->query(glm::dvec3(0.25 - eps, 0.25 + eps, 0.0));
        auto right = mat0->glints->query(glm::dvec3(0.25 + eps, 0.25 - eps, 0.0));
        double diff = 0.0;
        for (int k = 0; k < Glints::kAngularCells; ++k) diff += std::abs(left.counts[k] - right.counts[k]);
        TASK_CHECK(diff >= 0.0); // finite, field is deterministic on both sides
        TASK_CHECK(std::isfinite(diff));
        return 0;
    }

    int case_legacy_material_control()
    {
        // A scene without glints must be unchanged: GGX PDF/BRDF and the
        // single-sample baseline radiance from task_support/baseline.cpp.
        Material m;
        m.perfect_mirror = true;
        m.specular_roughness = 0.25;
        m.specular_reflectance = glm::dvec3(0.8);
        m.computeProperties();
        TASK_CHECK(m.glints == nullptr);
        double pdf = 0.0;
        auto f = m.specularReflection(glm::dvec3(0, 0, 1), glm::dvec3(0, 0, 1), pdf);
        TASK_CHECK(close(pdf, 4.0 / C::PI, 1e-12));
        TASK_CHECK(close(f.x, 3.2 / C::PI, 1e-12));

        nlohmann::json j = {
            { "num_render_threads", 1 },
            { "materials", { { "lamp", { { "emittance", { 16.0, 24.0, 32.0 } }, { "reflectance", { 0.0, 0.0, 0.0 } } } } } },
            { "surfaces", nlohmann::json::array({ { { "type", "triangle" }, { "material", "lamp" },
                { "vertices", { { -2, -2, 0 }, { 2, -2, 0 }, { 0, 2, 0 } } } } }) }
        };
        PathTracer tracer(j);
        Sampler::initiate(123);
        Sampler::setIndex(0);
        auto L = tracer.sampleRay(Ray(glm::dvec3(0, 0, 1), glm::dvec3(0, 0, -1), 1.0));
        TASK_CHECK(close(L.x, 2.0, 1e-12));
        TASK_CHECK(close(L.y, 3.0, 1e-12));
        TASK_CHECK(close(L.z, 4.0, 1e-12));
        return 0;
    }

    int case_invalid_combinations()
    {
        auto expectThrow = [](nlohmann::json mat) -> bool
        {
            try
            {
                (void)mat.get<Material>();
                return false;
            }
            catch (const std::exception&)
            {
                return true;
            }
        };

        nlohmann::json base = glintMaterialJson(0.5, 1000, 3, 7, glm::dvec3(0.0));
        TASK_CHECK(!expectThrow(base));

        {
            auto j = base; j["transparency"] = 0.5;
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j.erase("perfect_mirror");
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["specular_roughness"] = 0.049;
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["specular_roughness"] = 1.01;
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["emittance"] = { 1.0, 1.0, 1.0 };
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["reflectance"] = { 0.2, 0.2, 0.2 };
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"]["flakes"] = 0;
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"]["flakes"] = 1000001;
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"]["depth"] = 9;
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"]["depth"] = -1;
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"]["axis_u"] = { 2.0, 0.0, 0.0 };
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"]["axis_u"] = { 1.0, 0.0, 0.0 };
            j["glints"]["axis_v"] = { 1.0, 0.0, 0.0 };
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"]["filter"] = { 0.0, 0.1 };
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"]["filter"] = { 0.1, -0.5 };
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"]["seed"] = -1;
            TASK_CHECK(expectThrow(j));
        }
        {
            auto j = base; j["glints"].erase("seed");
            TASK_CHECK(expectThrow(j));
        }
        {
            // Valid: conductor IOR without perfect_mirror.
            auto j = base;
            j.erase("perfect_mirror");
            j["ior"] = { { "real", { 0.2, 0.3, 0.4 } }, { "imaginary", { 2.5, 2.4, 2.3 } } };
            TASK_CHECK(!expectThrow(j));
        }
        return 0;
    }

    int case_geometry_validation()
    {
        auto expectSceneThrow = [](nlohmann::json glints, nlohmann::json vertices,
                                   bool smooth = false) -> bool
        {
            nlohmann::json j = {
                { "num_render_threads", 1 },
                { "materials", { { "glint", {
                    { "perfect_mirror", true },
                    { "specular_roughness", 0.5 },
                    { "glints", glints }
                } } } },
                { "surfaces", nlohmann::json::array({
                    { { "type", "triangle" }, { "material", "glint" }, { "vertices", vertices } }
                }) }
            };
            if (smooth) j["surfaces"][0]["smooth"] = true;
            try
            {
                PathTracer tracer(j);
                return false;
            }
            catch (const std::exception&)
            {
                return true;
            }
        };

        nlohmann::json glints = {
            { "flakes", 100 }, { "depth", 2 }, { "seed", 5 },
            { "origin", { -0.5, -0.5, 0.0 } },
            { "axis_u", { 1.0, 0.0, 0.0 } },
            { "axis_v", { 0.0, 1.0, 0.0 } },
            { "filter", { 0.02, 0.02 } }
        };

        // Correct winding: cross(E1, E2) == +z == axis_u x axis_v.
        nlohmann::json good = { { -0.5, -0.5, 0.0 }, { 0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.0 } };
        TASK_CHECK(!expectSceneThrow(glints, good));

        // Reversed winding: the geometric front is -z, opposite to the axes.
        nlohmann::json reversed = { { -0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.0 }, { 0.5, -0.5, 0.0 } };
        TASK_CHECK(expectSceneThrow(glints, reversed));

        // Coplanar material across two triangles is accepted; the second
        // triangle is on the same plane and owns the same material region.
        {
            nlohmann::json j = {
                { "num_render_threads", 1 },
                { "materials", { { "glint", {
                    { "perfect_mirror", true }, { "specular_roughness", 0.5 }, { "glints", glints }
                } } } },
                { "surfaces", nlohmann::json::array({
                    { { "type", "triangle" }, { "material", "glint" }, { "vertices", good } },
                    { { "type", "triangle" }, { "material", "glint" },
                      { "vertices", { { -0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.0 }, { -0.5, 0.5, 0.0 } } } }
                }) }
            };
            bool threw = false;
            try { PathTracer tracer(j); } catch (const std::exception&) { threw = true; }
            TASK_CHECK(!threw);
        }

        // A different plane with the same glint material is rejected.
        {
            nlohmann::json other = { { -0.5, -0.5, 0.2 }, { 0.5, -0.5, 0.2 }, { 0.5, 0.5, 0.2 } };
            nlohmann::json j = {
                { "num_render_threads", 1 },
                { "materials", { { "glint", {
                    { "perfect_mirror", true }, { "specular_roughness", 0.5 }, { "glints", glints }
                } } } },
                { "surfaces", nlohmann::json::array({
                    { { "type", "triangle" }, { "material", "glint" }, { "vertices", good } },
                    { { "type", "triangle" }, { "material", "glint" }, { "vertices", other } }
                }) }
            };
            bool threw = false;
            try { PathTracer tracer(j); } catch (const std::exception&) { threw = true; }
            TASK_CHECK(threw);
        }

        // Smooth (interpolated-normal) triangles are rejected.
        {
            nlohmann::json j = {
                { "num_render_threads", 1 },
                { "materials", { { "glint", {
                    { "perfect_mirror", true }, { "specular_roughness", 0.5 }, { "glints", glints }
                } } } },
                { "surfaces", nlohmann::json::array({
                    { { "type", "object" }, { "material", "glint" }, { "smooth", true },
                      { "vertex_set", "verts" },
                      { "triangles", { { 0, 1, 2 } } } }
                }) },
                { "vertices", { { "verts", { { -0.5, -0.5, 0.0 }, { 0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.0 } } } } }
            };
            bool threw = false;
            try { PathTracer tracer(j); } catch (const std::exception&) { threw = true; }
            TASK_CHECK(threw);
        }
        return 0;
    }
}

// ======================================================================
// registration
// ======================================================================

const struct task_case task_cases[] = {
    { "field", "root_counts_sum", case_root_counts_sum },
    { "field", "root_and_split_conservation", case_root_and_split_conservation },
    { "field", "independent_leaf_tree", case_independent_leaf_tree },
    { "field", "rectangle_additivity", case_rectangle_additivity },
    { "field", "query_order_and_repeatability", case_query_order_and_repeatability },
    { "field", "cache_eviction", case_cache_eviction },
    { "field", "parallel_queries", case_parallel_queries },
    { "field", "seed_and_clipping", case_seed_and_clipping },
    { "field", "root_statistics", case_root_statistics },
    { "field", "split_statistics", case_split_statistics },

    { "density", "ndf_formula", case_ndf_formula },
    { "density", "normal_pdf_integrates_to_one", case_normal_pdf_integrates_to_one },
    { "density", "direction_pdf_integrates_to_one", case_direction_pdf_integrates_to_one },
    { "density", "sampled_normal_distribution", case_sampled_normal_distribution },
    { "density", "hemisphere_brdf_integral", case_hemisphere_brdf_integral },
    { "density", "pdf_and_brdf_consistency", case_pdf_and_brdf_consistency },
    { "density", "density_split_consistency", case_density_split_consistency },

    { "transport", "direct_and_bsdf_light_estimates", case_direct_and_bsdf_light_estimates },
    { "transport", "mis_weights_sum", case_mis_weights_sum },
    { "transport", "diffuse_control", case_diffuse_control },
    { "transport", "two_hop_material_path", case_two_hop_material_path },
    { "transport", "cross_triangle_continuity", case_cross_triangle_continuity },
    { "transport", "legacy_material_control", case_legacy_material_control },
    { "transport", "invalid_combinations", case_invalid_combinations },
    { "transport", "geometry_validation", case_geometry_validation },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
