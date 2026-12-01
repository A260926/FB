#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

/*
    Finite-grain glint field.

    The field is a fixed, deterministic random model of small mirror flakes on a
    world-space material patch.  It is deliberately independent of the path
    tracing sampler: every random draw is derived from the material seed, a
    spatial node identity and an angular cell index.  The same build therefore
    always produces the same counts, regardless of query order, thread or cache
    eviction.
*/
namespace Glints
{
    // Angular discretization of the upper hemisphere:
    //   u = sin^2(theta), v = phi / (2*pi), 8 x 16 cells.
    inline constexpr int kAngularU = 8;
    inline constexpr int kAngularV = 16;
    inline constexpr int kAngularCells = kAngularU * kAngularV; // 128
    inline constexpr double kAngularDelta = 1.0 / kAngularCells;

    inline constexpr size_t kMaxCachedNodes = 4096;

    using CountArray = std::array<std::uint32_t, kAngularCells>;

    // Read-only result of a single spatial/angular query.
    struct Hit
    {
        bool valid = false;

        // Clipped rectangle in material coordinates [0,1]^2.
        double u0 = 0.0, v0 = 0.0, u1 = 0.0, v1 = 0.0;
        double area = 0.0;

        // Effective angular counts (fractional when the rectangle partially
        // overlaps a leaf).
        std::array<double, kAngularCells> counts{};
        double C = 0.0;

        // Diagnostics for this query.
        std::size_t visited_nodes = 0;
        std::size_t generated_nodes = 0;
        std::size_t cache_peak = 0;
    };

    // SplitMix64. Small, self-contained and reproducible.
    class SplitMix64
    {
    public:
        using result_type = std::uint64_t;

        explicit SplitMix64(std::uint64_t seed) : state(seed) { }

        static constexpr result_type min() { return 0; }
        static constexpr result_type max() { return ~result_type(0); }

        result_type operator()()
        {
            std::uint64_t z = (state += 0x9e3779b97f4a7c15ull);
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
            return z ^ (z >> 31);
        }

    private:
        std::uint64_t state;
    };

    class Field
    {
    public:
        Field() = default;

        Field(std::uint32_t flakes, int depth, std::uint64_t seed,
              double specular_roughness, const glm::dvec3& origin,
              const glm::dvec3& axis_u, const glm::dvec3& axis_v,
              double filter_u, double filter_v);

        // Parses and validates the glints object.  specular_roughness is the
        // material's nominal roughness, which defines the angular distribution.
        static std::shared_ptr<Field> fromJson(const nlohmann::json& j,
                                               double specular_roughness);

        bool valid() const { return valid_; }

        std::uint32_t flakeCount() const { return flakes_; }
        int depth() const { return depth_; }
        std::uint64_t seed() const { return seed_; }
        double roughness() const { return roughness_; }
        const glm::dvec3& origin() const { return origin_; }
        const glm::dvec3& axisU() const { return axis_u_; }
        const glm::dvec3& axisV() const { return axis_v_; }
        glm::dvec3 normal() const { return normal_; }
        double filterU() const { return filter_u_; }
        double filterV() const { return filter_v_; }

        // Queries the filter rectangle centred at the world-space hit point.
        // Returns valid=false when the projected point is outside [0,1]^2 or
        // when the clipped rectangle is empty.
        Hit query(const glm::dvec3& position) const;

        // Queries an explicit rectangle.  Coordinates are clipped to [0,1]^2.
        Hit queryRect(double u0, double v0, double u1, double v1) const;

        // Spatial node counts (quadtree over [0,1]^2).  Used by tests and
        // diagnostics; node counts are produced lazily and cached.
        CountArray rootCounts() const;
        CountArray countsAt(int depth, int x, int y) const;

        // Angular distribution helpers.  m is a world-space direction.
        double distribution(const glm::dvec3& m, const Hit& hit) const;
        double pdfNormal(const glm::dvec3& m, const Hit& hit) const;

        // Samples a microfacet normal from the filter NDF.  s_cell selects the
        // angular cell by c_k / C, s_u/s_v are uniform inside the cell.
        bool sampleNormal(const Hit& hit, double s_cell, double s_u, double s_v,
                          glm::dvec3& m_world) const;

        // Cell index for a world-space direction, or -1 if below the surface.
        int cellOf(const glm::dvec3& m_world) const;

        // Probability of an angular cell in the root multinomial.
        double cellProbability(int cell) const;

        // Snapshot of the shared node cache.
        struct CacheStats
        {
            std::size_t size = 0;
            std::size_t peak = 0;
            std::size_t generated = 0;
        };
        CacheStats cacheStats() const;

    private:
        struct Node
        {
            CountArray counts{};
        };

        struct CacheEntry
        {
            Node node;
            std::list<std::uint32_t>::iterator lru;
        };

        static std::uint32_t nodeKey(int depth, int x, int y)
        {
            return (static_cast<std::uint32_t>(depth) << 16) |
                   (static_cast<std::uint32_t>(x) << 8) |
                   static_cast<std::uint32_t>(y);
        }

        static int keyDepth(std::uint32_t key) { return static_cast<int>(key >> 16); }
        static int keyX(std::uint32_t key) { return static_cast<int>((key >> 8) & 0xff); }
        static int keyY(std::uint32_t key) { return static_cast<int>(key & 0xff); }

        std::uint64_t streamSeed(std::uint32_t key, int cell) const;

        CountArray getCountsLocked(std::uint32_t key) const;
        CountArray generateRootLocked() const;
        std::array<CountArray, 4> splitLocked(std::uint32_t parent_key,
                                              const CountArray& parent) const;
        CountArray& insertLocked(std::uint32_t key, CountArray&& counts,
                                 std::size_t& generated, std::size_t& peak) const;
        void touchLocked(std::unordered_map<std::uint32_t, CacheEntry>::iterator it) const;

        void traverseLocked(int depth, int x, int y,
                            double nx0, double ny0, double nx1, double ny1,
                            double qu0, double qv0, double qu1, double qv1,
                            Hit& hit, std::size_t& peak) const;

        void addCounts(Hit& hit, const CountArray& counts, double scale) const
        {
            for (int k = 0; k < kAngularCells; ++k)
            {
                hit.counts[k] += static_cast<double>(counts[k]) * scale;
            }
        }

        bool valid_ = false;
        std::uint32_t flakes_ = 0;
        int depth_ = 0;
        std::uint64_t seed_ = 0;
        double roughness_ = 0.0;

        glm::dvec3 origin_{0.0};
        glm::dvec3 axis_u_{1.0, 0.0, 0.0};
        glm::dvec3 axis_v_{0.0, 1.0, 0.0};
        glm::dvec3 normal_{0.0, 0.0, 1.0};

        double filter_u_ = 0.0;
        double filter_v_ = 0.0;

        mutable std::mutex mutex_;
        mutable std::unordered_map<std::uint32_t, CacheEntry> cache_;
        mutable std::list<std::uint32_t> lru_;
        mutable std::size_t cache_peak_ = 0;
        mutable std::size_t generated_total_ = 0;
    };
}
