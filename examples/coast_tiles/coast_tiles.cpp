// Coastline tile server smoke run: build a GeoJSONVT index from a feature file,
// serve a list of z/x/y requests, print a digest per tile and resource counters.
//
// usage: coast_tiles <features.txt> <requests.txt> [maxZoom]
#include <mapbox/geojsonvt.hpp>

#include <atomic>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <new>
#include <sstream>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <libproc.h>
#include <malloc/malloc.h>
#include <unistd.h>
#define USABLE_SIZE(p) malloc_size(p)
#else
#include <malloc.h>
#define USABLE_SIZE(p) malloc_usable_size(p)
#endif

static std::atomic<uint64_t> g_calls{0}, g_bytes{0}, g_live{0}, g_peak{0};

static void* counted_alloc(std::size_t n) {
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    std::size_t s = USABLE_SIZE(p);
    g_calls++;
    g_bytes += n;
    uint64_t live = (g_live += s);
    uint64_t pk = g_peak.load();
    while (live > pk && !g_peak.compare_exchange_weak(pk, live)) {
    }
    return p;
}
static void counted_free(void* p) noexcept {
    if (!p) return;
    g_live -= USABLE_SIZE(p);
    std::free(p);
}
void* operator new(std::size_t n) { return counted_alloc(n); }
void* operator new[](std::size_t n) { return counted_alloc(n); }
void operator delete(void* p) noexcept { counted_free(p); }
void operator delete[](void* p) noexcept { counted_free(p); }
void operator delete(void* p, std::size_t) noexcept { counted_free(p); }
void operator delete[](void* p, std::size_t) noexcept { counted_free(p); }

using namespace mapbox;
using Coll = geojsonvt::feature_collection;

static geometry::linear_ring<double> read_ring(std::istringstream& in) {
    std::size_t n;
    in >> n;
    geometry::linear_ring<double> r;
    r.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        double x, y;
        in >> x >> y;
        r.emplace_back(x, y);
    }
    return r;
}

static Coll load(const char* path) {
    std::ifstream f(path);
    if (!f) {
        std::fprintf(stderr, "cannot open %s\n", path);
        std::exit(2);
    }
    Coll out;
    std::string line;
    static const char* kinds[] = { "coast", "poi", "road", "islet" };
    while (std::getline(f, line)) {
        if (line.empty()) continue;
        std::istringstream in(line);
        std::string t;
        uint64_t id;
        in >> t >> id;
        geojsonvt::geometry g;
        if (t == "pt") {
            double x, y;
            in >> x >> y;
            g = geometry::point<double>(x, y);
        } else if (t == "ln") {
            std::size_t n;
            in >> n;
            geometry::line_string<double> l;
            for (std::size_t i = 0; i < n; ++i) {
                double x, y;
                in >> x >> y;
                l.emplace_back(x, y);
            }
            g = std::move(l);
        } else if (t == "pg") {
            std::size_t nr;
            in >> nr;
            geometry::polygon<double> p;
            for (std::size_t i = 0; i < nr; ++i) p.push_back(read_ring(in));
            g = std::move(p);
        } else {
            continue;
        }
        feature::property_map props;
        props["kind"] = std::string(kinds[id == 1 ? 0 : 1 + id % 3]);
        props["rank"] = static_cast<int64_t>(id % 7);
        out.emplace_back(std::move(g), std::move(props), feature::identifier(id));
    }
    return out;
}

struct Fnv {
    uint64_t h = 1469598103934665603ull;
    void add(const void* p, std::size_t n) {
        auto b = static_cast<const unsigned char*>(p);
        for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    }
    template <class T> void v(T x) { add(&x, sizeof x); }
};

struct GeomHash {
    Fnv& f;
    uint64_t& pts;
    void pt(const geometry::point<int16_t>& p) { f.v(p.x); f.v(p.y); ++pts; }
    template <class C> void seq(const C& c) { f.v<uint64_t>(c.size()); for (auto& p : c) pt(p); }
    void operator()(const geometry::empty&) { f.v<int>(0); }
    void operator()(const geometry::point<int16_t>& p) { f.v<int>(1); pt(p); }
    void operator()(const geometry::line_string<int16_t>& l) { f.v<int>(2); seq(l); }
    void operator()(const geometry::polygon<int16_t>& p) { f.v<int>(3); f.v<uint64_t>(p.size()); for (auto& r : p) seq(r); }
    void operator()(const geometry::multi_point<int16_t>& m) { f.v<int>(4); seq(m); }
    void operator()(const geometry::multi_line_string<int16_t>& m) { f.v<int>(5); f.v<uint64_t>(m.size()); for (auto& l : m) seq(l); }
    void operator()(const geometry::multi_polygon<int16_t>& m) {
        f.v<int>(6); f.v<uint64_t>(m.size());
        for (auto& p : m) { f.v<uint64_t>(p.size()); for (auto& r : p) seq(r); }
    }
    void operator()(const geometry::geometry_collection<int16_t>& c) {
        f.v<int>(7); f.v<uint64_t>(c.size());
        for (auto& g : c) geometry::geometry<int16_t>::visit(g, *this);
    }
};

static uint64_t instructions() {
#if defined(__APPLE__)
    rusage_info_v4 ri;
    if (proc_pid_rusage(getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&ri)) == 0) return ri.ri_instructions;
#endif
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <features.txt> <requests.txt> [maxZoom]\n", argv[0]);
        return 2;
    }
    Coll data = load(argv[1]);
    std::vector<std::array<uint32_t, 3>> reqs;
    {
        std::ifstream f(argv[2]);
        uint32_t z, x, y;
        while (f >> z >> x >> y) reqs.push_back({ z, x, y });
    }
    geojsonvt::Options opt;
    opt.maxZoom = argc > 3 ? std::atoi(argv[3]) : 14;
    opt.indexMaxZoom = 5;
    opt.indexMaxPoints = 100000;

    const uint64_t calls0 = g_calls, bytes0 = g_bytes, live0 = g_live, ins0 = instructions();
    g_peak = live0;
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t combined = 1469598103934665603ull, served_pts = 0;
    {
        geojsonvt::GeoJSONVT index(data, opt);
        for (auto& r : reqs) {
            const geojsonvt::Tile& tile = index.getTile(r[0], r[1], r[2]);
            Fnv f;
            uint64_t pts = 0;
            GeomHash gh{ f, pts };
            f.v<uint64_t>(tile.features.size());
            for (auto& feat : tile.features) {
                geometry::geometry<int16_t>::visit(feat.geometry, gh);
                f.v<uint64_t>(feat.id.is<uint64_t>() ? feat.id.get<uint64_t>() : ~0ull);
                std::vector<std::string> keys;
                for (auto& kv : feat.properties) keys.push_back(kv.first);
                std::sort(keys.begin(), keys.end());
                for (auto& k : keys) {
                    f.add(k.data(), k.size());
                    const auto& val = feat.properties.at(k);
                    if (val.is<std::string>()) f.add(val.get<std::string>().data(), val.get<std::string>().size());
                    else if (val.is<int64_t>()) f.v(val.get<int64_t>());
                    else if (val.is<uint64_t>()) f.v(val.get<uint64_t>());
                    else if (val.is<double>()) f.v(val.get<double>());
                }
            }
            served_pts += pts;
            std::printf("TILE %u/%u/%u features=%zu points=%" PRIu64 " digest=%016" PRIx64 "\n", r[0], r[1], r[2],
                        tile.features.size(), pts, f.h);
            combined = (combined ^ f.h) * 1099511628211ull;
        }
        std::printf("INDEX tiles=%u\n", index.total);
    }
    const auto t1 = std::chrono::steady_clock::now();
    std::printf("DIGEST %016" PRIx64 " requests=%zu served_points=%" PRIu64 "\n", combined, reqs.size(), served_pts);
    std::printf("COUNTERS alloc_calls=%" PRIu64 " alloc_bytes=%" PRIu64 " peak_live_bytes=%" PRIu64
                " instructions=%" PRIu64 " wall_ms=%.1f\n",
                g_calls - calls0, g_bytes - bytes0, g_peak - live0, instructions() - ins0,
                std::chrono::duration<double, std::milli>(t1 - t0).count());
    return 0;
}
