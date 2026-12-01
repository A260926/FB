#include "glints.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>

#include <glm/geometric.hpp>

#include "../common/constants.hpp"
#include "../common/util.hpp"

/*
    Reproducible random model
    -------------------------

    All randomness in the field comes from SplitMix64 streams keyed by

        mix64(seed, spatial node key, angular cell index)

    where the spatial node key packs (depth, x, y) of the *parent* node for a
    split and the root key (0, 0, 0) for the root multinomial.  A stream is
    never shared between two nodes or cells, and the path tracer Sampler is
    never touched.

    Root: 128 angular cells, cell k = 16 * iu + iv, probability

        p_k = (H((iu+1)/8) - H(iu/8)) / 16,
        H(u) = u / (a^2 + (1 - a^2) u),  a = specular_roughness.

    Counts are drawn sequentially as conditional binomials
    Binomial(remaining, p_k / remaining_probability), so the 128 integer
    counts sum to exactly N = flakes.

    Split: for every angular cell independently, the parent count n is split
    into four child counts by three conditional binomials:

        n0 ~ Binomial(n,     1/4)
        n1 ~ Binomial(n-n0,  1/3)
        n2 ~ Binomial(n-n0-n1, 1/2)
        n3 = n - n0 - n1 - n2

    The four child counts therefore sum to the parent count exactly for every
    cell.  std::binomial_distribution is used with SplitMix64 as the uniform
    random bit generator.  This is deterministic for a given build (the task's
    reproducibility requirement); the engine and algorithm are not hidden
    behind the path tracer's Sampler.
*/

namespace
{
    inline std::uint64_t mix64(std::uint64_t x)
    {
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    }

    inline std::uint64_t hashCombine64(std::uint64_t seed, std::uint64_t v)
    {
        return seed ^ (v + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2));
    }

    inline std::uint32_t binomial(std::mt19937_64& engine, std::uint32_t n, double p)
    {
        if (n == 0 || p <= 0.0) return 0;
        if (p >= 1.0) return n;
        std::binomial_distribution<std::uint32_t> distribution(n, p);
        return distribution(engine);
    }

    inline std::uint64_t streamSeed(std::uint64_t seed, std::uint32_t key, int cell)
    {
        std::uint64_t h = seed;
        h = hashCombine64(h, static_cast<std::uint64_t>(key));
        h = hashCombine64(h, static_cast<std::uint64_t>(static_cast<std::uint32_t>(cell)));
        return mix64(h);
    }
}

Glints::Field::Field(std::uint32_t flakes, int depth, std::uint64_t seed,
                     double specular_roughness, const glm::dvec3& origin,
                     const glm::dvec3& axis_u, const glm::dvec3& axis_v,
                     double filter_u, double filter_v)
    : valid_(false), flakes_(flakes), depth_(depth), seed_(seed),
      roughness_(specular_roughness), origin_(origin), axis_u_(axis_u), axis_v_(axis_v),
      normal_(glm::normalize(glm::cross(axis_u, axis_v))),
      filter_u_(filter_u), filter_v_(filter_v)
{
    valid_ = flakes_ >= 1 && flakes_ <= 1000000 && depth_ >= 0 && depth_ <= 8 &&
             filter_u_ > 0.0 && filter_v_ > 0.0 &&
             std::isfinite(filter_u_) && std::isfinite(filter_v_);
}

std::shared_ptr<Glints::Field> Glints::Field::fromJson(const nlohmann::json& j,
                                                       double specular_roughness)
{
    if (!j.is_object())
    {
        throw std::runtime_error("glints: expected an object");
    }

    auto require = [&](const char* field) -> const nlohmann::json&
    {
        auto it = j.find(field);
        if (it == j.end())
        {
            throw std::runtime_error(std::string("glints: missing required field '") + field + "'");
        }
        return *it;
    };

    const nlohmann::json& flakes_json = require("flakes");
    if (!flakes_json.is_number_integer())
    {
        throw std::runtime_error("glints: 'flakes' must be an integer");
    }
    long long flakes_ll = flakes_json.get<long long>();
    if (flakes_ll < 1 || flakes_ll > 1000000)
    {
        throw std::runtime_error("glints: 'flakes' must be in [1, 1000000]");
    }

    const nlohmann::json& depth_json = require("depth");
    if (!depth_json.is_number_integer())
    {
        throw std::runtime_error("glints: 'depth' must be an integer");
    }
    long long depth_ll = depth_json.get<long long>();
    if (depth_ll < 0 || depth_ll > 8)
    {
        throw std::runtime_error("glints: 'depth' must be in [0, 8]");
    }

    const nlohmann::json& seed_json = require("seed");
    if (!seed_json.is_number_unsigned())
    {
        // Also accept non-negative integers that nlohmann stores as signed.
        if (!seed_json.is_number_integer() || seed_json.get<long long>() < 0)
        {
            throw std::runtime_error("glints: 'seed' must be an unsigned 64-bit integer");
        }
    }
    std::uint64_t seed;
    try
    {
        seed = seed_json.get<std::uint64_t>();
    }
    catch (const std::exception&)
    {
        throw std::runtime_error("glints: 'seed' must be an unsigned 64-bit integer");
    }

    const nlohmann::json& origin_json = require("origin");
    const nlohmann::json& axis_u_json = require("axis_u");
    const nlohmann::json& axis_v_json = require("axis_v");
    const nlohmann::json& filter_json = require("filter");

    if (!origin_json.is_array() || origin_json.size() != 3)
    {
        throw std::runtime_error("glints: 'origin' must be an array of three numbers");
    }
    if (!axis_u_json.is_array() || axis_u_json.size() != 3)
    {
        throw std::runtime_error("glints: 'axis_u' must be an array of three numbers");
    }
    if (!axis_v_json.is_array() || axis_v_json.size() != 3)
    {
        throw std::runtime_error("glints: 'axis_v' must be an array of three numbers");
    }
    if (!filter_json.is_array() || filter_json.size() != 2)
    {
        throw std::runtime_error("glints: 'filter' must be an array of two numbers");
    }

    glm::dvec3 origin = origin_json.get<glm::dvec3>();
    glm::dvec3 axis_u = axis_u_json.get<glm::dvec3>();
    glm::dvec3 axis_v = axis_v_json.get<glm::dvec3>();
    double filter_u = filter_json.at(0).get<double>();
    double filter_v = filter_json.at(1).get<double>();

    for (int i = 0; i < 3; ++i)
    {
        if (!std::isfinite(origin[i]) || !std::isfinite(axis_u[i]) || !std::isfinite(axis_v[i]))
        {
            throw std::runtime_error("glints: origin and axes must be finite");
        }
    }
    if (!std::isfinite(filter_u) || !std::isfinite(filter_v) || filter_u <= 0.0 || filter_v <= 0.0)
    {
        throw std::runtime_error("glints: 'filter' widths must be positive and finite");
    }

    constexpr double tol = 1e-6;
    if (std::abs(glm::length(axis_u) - 1.0) > tol || std::abs(glm::length(axis_v) - 1.0) > tol ||
        std::abs(glm::dot(axis_u, axis_v)) > tol)
    {
        throw std::runtime_error("glints: 'axis_u' and 'axis_v' must be unit orthogonal vectors");
    }

    return std::make_shared<Field>(static_cast<std::uint32_t>(flakes_ll),
                                   static_cast<int>(depth_ll), seed,
                                   specular_roughness, origin, axis_u, axis_v,
                                   filter_u, filter_v);
}

std::uint64_t Glints::Field::streamSeed(std::uint32_t key, int cell) const
{
    return ::streamSeed(seed_, key, cell);
}

double Glints::Field::cellProbability(int cell) const
{
    int iu = cell / kAngularV;
    int iv = cell % kAngularV;
    (void)iv;

    auto H = [&](double u)
    {
        double a2 = roughness_ * roughness_;
        return u / (a2 + (1.0 - a2) * u);
    };

    double u0 = static_cast<double>(iu) / kAngularU;
    double u1 = static_cast<double>(iu + 1) / kAngularU;
    return (H(u1) - H(u0)) / static_cast<double>(kAngularV);
}

Glints::CountArray Glints::Field::generateRootLocked() const
{
    // Root multinomial as 128 conditional binomials.  The final cell receives
    // the exact remainder so that sum(counts) == flakes.
    CountArray counts{};
    std::uint32_t remaining = flakes_;
    double remaining_probability = 1.0;

    for (int k = 0; k < kAngularCells - 1; ++k)
    {
        double p_k = cellProbability(k);
        double p = remaining_probability > 0.0 ? p_k / remaining_probability : 0.0;
        p = std::clamp(p, 0.0, 1.0);

        std::mt19937_64 engine(streamSeed(nodeKey(0, 0, 0), k));
        std::uint32_t c = binomial(engine, remaining, p);
        counts[k] = c;
        remaining -= c;
        remaining_probability -= p_k;
    }
    counts[kAngularCells - 1] = remaining;
    return counts;
}

std::array<Glints::CountArray, 4> Glints::Field::splitLocked(std::uint32_t parent_key,
                                                             const CountArray& parent) const
{
    std::array<CountArray, 4> children{};
    for (int k = 0; k < kAngularCells; ++k)
    {
        std::uint32_t n = parent[k];
        if (n == 0) continue;

        std::mt19937_64 engine(streamSeed(parent_key, k));
        std::uint32_t n0 = binomial(engine, n, 0.25);
        std::uint32_t n1 = binomial(engine, n - n0, 1.0 / 3.0);
        std::uint32_t n2 = binomial(engine, n - n0 - n1, 0.5);
        std::uint32_t n3 = n - n0 - n1 - n2;

        children[0][k] = n0;
        children[1][k] = n1;
        children[2][k] = n2;
        children[3][k] = n3;
    }
    return children;
}

void Glints::Field::touchLocked(
    std::unordered_map<std::uint32_t, CacheEntry>::iterator it) const
{
    lru_.splice(lru_.end(), lru_, it->second.lru);
}

Glints::CountArray& Glints::Field::insertLocked(std::uint32_t key, CountArray&& counts,
                                                std::size_t& generated, std::size_t& peak) const
{
    auto it = cache_.find(key);
    if (it != cache_.end())
    {
        it->second.node.counts = std::move(counts);
        touchLocked(it);
        return it->second.node.counts;
    }

    if (cache_.size() >= kMaxCachedNodes)
    {
        std::uint32_t victim = lru_.front();
        lru_.pop_front();
        cache_.erase(victim);
    }

    lru_.push_back(key);
    auto inserted = cache_.emplace(key, CacheEntry{Node{std::move(counts)}, std::prev(lru_.end())});
    ++generated;
    ++generated_total_;
    peak = std::max(peak, cache_.size());
    cache_peak_ = std::max(cache_peak_, cache_.size());
    return inserted.first->second.node.counts;
}

Glints::CountArray Glints::Field::getCountsLocked(std::uint32_t key) const
{
    auto it = cache_.find(key);
    if (it != cache_.end())
    {
        touchLocked(it);
        return it->second.node.counts;
    }

    int depth = keyDepth(key);
    int x = keyX(key);
    int y = keyY(key);

    std::size_t generated = 0, peak = 0;

    CountArray counts;
    if (depth == 0)
    {
        counts = generateRootLocked();
    }
    else
    {
        std::uint32_t parent_key = nodeKey(depth - 1, x >> 1, y >> 1);
        CountArray parent = getCountsLocked(parent_key);
        std::array<CountArray, 4> children = splitLocked(parent_key, parent);
        counts = children[(x & 1) + 2 * (y & 1)];
    }

    return insertLocked(key, std::move(counts), generated, peak);
}

Glints::CountArray Glints::Field::rootCounts() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return getCountsLocked(nodeKey(0, 0, 0));
}

Glints::CountArray Glints::Field::countsAt(int depth, int x, int y) const
{
    if (depth < 0 || depth > 8 || x < 0 || y < 0 || x >= (1 << depth) || y >= (1 << depth))
    {
        throw std::runtime_error("glints: countsAt coordinates out of range");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return getCountsLocked(nodeKey(depth, x, y));
}

int Glints::Field::cellOf(const glm::dvec3& m_world) const
{
    double x = glm::dot(m_world, axis_u_);
    double y = glm::dot(m_world, axis_v_);
    double z = glm::dot(m_world, normal_);
    if (z <= 0.0) return -1;

    double u = std::clamp(x * x + y * y, 0.0, 1.0);
    double phi = std::atan2(y, x) / C::TWO_PI;
    if (phi < 0.0) phi += 1.0;
    if (phi >= 1.0) phi = 0.0;

    int iu = std::min(kAngularU - 1, static_cast<int>(u * kAngularU));
    int iv = std::min(kAngularV - 1, static_cast<int>(phi * kAngularV));
    return iu * kAngularV + iv;
}

double Glints::Field::distribution(const glm::dvec3& m, const Hit& hit) const
{
    if (!hit.valid || hit.C <= 0.0 || hit.area <= 0.0) return 0.0;
    int cell = cellOf(m);
    if (cell < 0) return 0.0;
    return hit.counts[cell] / (static_cast<double>(flakes_) * hit.area * C::PI * kAngularDelta);
}

double Glints::Field::pdfNormal(const glm::dvec3& m, const Hit& hit) const
{
    if (!hit.valid || hit.C <= 0.0) return 0.0;
    int cell = cellOf(m);
    if (cell < 0) return 0.0;
    double mz = glm::dot(m, normal_);
    if (mz <= 0.0) return 0.0;
    return (hit.counts[cell] / hit.C) * mz / (C::PI * kAngularDelta);
}

bool Glints::Field::sampleNormal(const Hit& hit, double s_cell, double s_u, double s_v,
                                 glm::dvec3& m_world) const
{
    if (!hit.valid || hit.C <= 0.0) return false;

    double target = std::clamp(s_cell, 0.0, 1.0) * hit.C;
    int cell = kAngularCells - 1;
    double cumulative = 0.0;
    for (int k = 0; k < kAngularCells; ++k)
    {
        cumulative += hit.counts[k];
        if (cumulative > target)
        {
            cell = k;
            break;
        }
    }

    int iu = cell / kAngularV;
    int iv = cell % kAngularV;

    double u = (static_cast<double>(iu) + std::clamp(s_u, 0.0, 1.0)) / kAngularU;
    double v = (static_cast<double>(iv) + std::clamp(s_v, 0.0, 1.0)) / kAngularV;

    double sin_theta = std::sqrt(std::clamp(u, 0.0, 1.0));
    double cos_theta = std::sqrt(std::clamp(1.0 - u, 0.0, 1.0));
    double phi = C::TWO_PI * v;

    m_world = axis_u_ * (sin_theta * std::cos(phi)) +
              axis_v_ * (sin_theta * std::sin(phi)) +
              normal_ * cos_theta;
    m_world = glm::normalize(m_world);
    return true;
}

Glints::Hit Glints::Field::query(const glm::dvec3& position) const
{
    glm::dvec3 d = position - origin_;
    double u = glm::dot(d, axis_u_);
    double v = glm::dot(d, axis_v_);
    if (u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0)
    {
        return Hit{};
    }
    return queryRect(u - 0.5 * filter_u_, v - 0.5 * filter_v_,
                     u + 0.5 * filter_u_, v + 0.5 * filter_v_);
}

Glints::Hit Glints::Field::queryRect(double u0, double v0, double u1, double v1) const
{
    if (!(u1 > u0) || !(v1 > v0)) return Hit{};

    u0 = std::max(0.0, u0);
    v0 = std::max(0.0, v0);
    u1 = std::min(1.0, u1);
    v1 = std::min(1.0, v1);
    if (!(u1 > u0) || !(v1 > v0)) return Hit{};

    Hit hit;
    hit.valid = true;
    hit.u0 = u0; hit.v0 = v0; hit.u1 = u1; hit.v1 = v1;
    hit.area = (u1 - u0) * (v1 - v0);

    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t peak = cache_.size();
    std::size_t generated_before = generated_total_;
    traverseLocked(0, 0, 0, 0.0, 0.0, 1.0, 1.0, u0, v0, u1, v1, hit, peak);

    for (int k = 0; k < kAngularCells; ++k) hit.C += hit.counts[k];
    hit.generated_nodes = generated_total_ - generated_before;
    hit.cache_peak = peak;
    return hit;
}

void Glints::Field::traverseLocked(int depth, int x, int y,
                                   double nx0, double ny0, double nx1, double ny1,
                                   double qu0, double qv0, double qu1, double qv1,
                                   Hit& hit, std::size_t& peak) const
{
    if (qu1 <= nx0 || qu0 >= nx1 || qv1 <= ny0 || qv0 >= ny1) return;

    ++hit.visited_nodes;

    bool full = qu0 <= nx0 && qu1 >= nx1 && qv0 <= ny0 && qv1 >= ny1;
    std::uint32_t key = nodeKey(depth, x, y);

    if (full)
    {
        CountArray counts = getCountsLocked(key);
        addCounts(hit, counts, 1.0);
        peak = std::max(peak, cache_.size());
        return;
    }

    if (depth == depth_)
    {
        double ox0 = std::max(nx0, qu0);
        double oy0 = std::max(ny0, qv0);
        double ox1 = std::min(nx1, qu1);
        double oy1 = std::min(ny1, qv1);
        double overlap = (ox1 - ox0) * (oy1 - oy0);
        if (overlap <= 0.0) return;

        double leaf_area = (nx1 - nx0) * (ny1 - ny0);
        CountArray counts = getCountsLocked(key);
        addCounts(hit, counts, overlap / leaf_area);
        peak = std::max(peak, cache_.size());
        return;
    }

    double mx = 0.5 * (nx0 + nx1);
    double my = 0.5 * (ny0 + ny1);
    traverseLocked(depth + 1, 2 * x,     2 * y,     nx0, ny0, mx,  my,  qu0, qv0, qu1, qv1, hit, peak);
    traverseLocked(depth + 1, 2 * x + 1, 2 * y,     mx,  ny0, nx1, my,  qu0, qv0, qu1, qv1, hit, peak);
    traverseLocked(depth + 1, 2 * x,     2 * y + 1, nx0, my,  mx,  ny1, qu0, qv0, qu1, qv1, hit, peak);
    traverseLocked(depth + 1, 2 * x + 1, 2 * y + 1, mx,  my,  nx1, ny1, qu0, qv0, qu1, qv1, hit, peak);
}

Glints::Field::CacheStats Glints::Field::cacheStats() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    CacheStats stats;
    stats.size = cache_.size();
    stats.peak = cache_peak_;
    stats.generated = generated_total_;
    return stats;
}
