#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include "cyVector.h"
#include "cySampleElim.h"

namespace {

typedef cy::Vec2d V;
typedef cy::WeightedSampleElimination2d Elim;

struct Ctx {
    std::vector<V> pts;
    std::vector<int> layers;
    std::vector<int> slots;
    std::vector<size_t> fixed;
    double dmax;
    bool tiling;
    V bmin, bmax;
};

// Coordinate-based, asymmetric in p0 vs p1, and non-negative.
double Weight(V const &p0, V const &p1, double d2, double dmax)
{
    double d = std::sqrt(d2);
    double base = 1.0 - d / dmax;
    if (base < 0) base = 0;
    double dir = 0.2 + 0.6 * p0[0] + 0.15 * p1[1]; // depends on both, asymmetric
    return base * base * dir;
}

double ShortestDist2(Ctx const &c, size_t i, size_t j)
{
    if (!c.tiling) return (c.pts[i] - c.pts[j]).LengthSquared();
    double best = 1e300;
    for (int dx = -2; dx <= 2; ++dx) {
        for (int dy = -2; dy <= 2; ++dy) {
            V q = c.pts[j];
            q[0] += dx * (c.bmax[0] - c.bmin[0]);
            q[1] += dy * (c.bmax[1] - c.bmin[1]);
            V d = c.pts[i] - q;
            double l = d.LengthSquared();
            if (l < best) best = l;
        }
    }
    return best;
}

void Recompute(Ctx const &c, std::vector<char> const &alive, size_t i, double &out)
{
    out = 0;
    for (size_t j = 0; j < c.pts.size(); ++j) {
        if (j == i || !alive[j]) continue;
        double d2 = ShortestDist2(c, i, j);
        if (d2 < c.dmax * c.dmax) out += Weight(c.pts[i], c.pts[j], d2, c.dmax);
    }
}

bool Reference(Ctx const &c, std::vector<size_t> &out)
{
    size_t n = c.pts.size();
    size_t fixedSize = c.fixed.size();
    size_t maxLayer = 0;
    for (size_t i = 0; i < n; ++i) if ((size_t)c.layers[i] > maxLayer) maxLayer = c.layers[i];
    for (size_t s = 0; s < c.slots.size(); ++s) if ((size_t)c.slots[s] > maxLayer) maxLayer = c.slots[s];
    std::vector<size_t> target(maxLayer + 1, 0), fixedc(maxLayer + 1, 0);
    for (size_t s = 0; s < c.slots.size(); ++s) target[(size_t)c.slots[s]]++;

    std::vector<char> isFixed(n, 0);
    for (size_t k = 0; k < fixedSize; ++k) {
        size_t fi = c.fixed[k];
        if (fi >= n) return false;
        if (isFixed[fi]) return false;
        if (c.layers[fi] != c.slots[k]) return false;
        isFixed[fi] = 1;
        fixedc[(size_t)c.layers[fi]]++;
    }
    std::vector<char> movable(n, 1);
    for (size_t i = 0; i < n; ++i) if (isFixed[i]) movable[i] = 0;
    std::vector<size_t> movableAlive(maxLayer + 1, 0);
    for (size_t i = 0; i < n; ++i) if (movable[i]) movableAlive[(size_t)c.layers[i]]++;
    for (size_t l = 0; l <= maxLayer; ++l)
        if (fixedc[l] + movableAlive[l] < target[l]) return false;

    std::vector<char> alive(n, 1);
    std::vector<double> sc(n, 0);
    for (size_t i = 0; i < n; ++i) Recompute(c, alive, i, sc[i]);

    // Phase 1.
    while (true) {
        std::vector<char> active(maxLayer + 1, 0);
        size_t activeCount = 0;
        for (size_t l = 0; l <= maxLayer; ++l)
            if (fixedc[l] + movableAlive[l] > target[l]) { active[l] = 1; activeCount++; }
        if (activeCount == 0) break;
        size_t best = n;
        bool have = false;
        for (size_t i = 0; i < n; ++i) {
            if (!movable[i] || !alive[i] || !active[(size_t)c.layers[i]]) continue;
            if (!have || sc[i] > sc[best] || (sc[i] == sc[best] && i < best)) { best = i; have = true; }
        }
        if (!have) return false;
        alive[best] = 0;
        movableAlive[(size_t)c.layers[best]]--;
        for (size_t i = 0; i < n; ++i) if (alive[i]) Recompute(c, alive, i, sc[i]);
    }

    // Phase 2.
    out.assign(c.slots.size(), (size_t)-1);
    for (size_t s = 0; s < fixedSize; ++s) out[s] = c.fixed[s];
    std::vector<char> available(n, 0);
    for (size_t i = 0; i < n; ++i) if (alive[i] && movable[i]) available[i] = 1;
    for (size_t s = c.slots.size(); s > fixedSize; ) {
        --s;
        int layer = c.slots[s];
        size_t best = n;
        bool have = false;
        for (size_t i = 0; i < n; ++i) {
            if (!available[i] || c.layers[i] != layer) continue;
            if (!have || sc[i] > sc[best] || (sc[i] == sc[best] && i < best)) { best = i; have = true; }
        }
        if (!have) return false;
        available[best] = 0;
        out[s] = best;
    }
    return true;
}

auto WF = [](V const &p0, V const &p1, double d2, double dmax) {
    return Weight(p0, p1, d2, dmax);
};

void Setup(Elim &e, Ctx const &c)
{
    e.SetTiling(c.tiling);
    e.SetWeightLimiting(false);
    e.SetBoundsMin(c.bmin);
    e.SetBoundsMax(c.bmax);
}

bool RunScheduled(Elim &e, Ctx const &c, std::vector<size_t> &out)
{
    return e.EliminateScheduled(c.pts.data(), c.pts.size(), c.layers.data(), c.slots.data(),
                                c.slots.size(), c.fixed.data(), c.fixed.size(), out.data(),
                                c.dmax, WF);
}

void Dump(char const *tag, std::vector<size_t> const &v)
{
    std::printf("%s:", tag);
    for (size_t x : v) std::printf(" %zu", x);
    std::printf("\n");
}

} // namespace

int main()
{
    // 1) Interleaved layers, fixed prefix, non-tiled.
    {
        Ctx c;
        c.pts = {{0.05,0.05},{0.95,0.05},{0.30,0.30},{0.31,0.31},{0.70,0.70},{0.10,0.90},{0.45,0.55},{0.80,0.20},{0.60,0.40},{0.20,0.60}};
        c.layers = {0,1,0,1,2,0,2,1,0,2};
        c.slots  = {0,1,0,1,2,0,1,2,0};
        c.fixed  = {0};
        c.dmax = 0.25; c.tiling = false; c.bmin = {0,0}; c.bmax = {1,1};
        std::vector<size_t> ref, got(c.slots.size(), 999);
        bool okr = Reference(c, ref);
        Elim e; Setup(e, c);
        bool ok = RunScheduled(e, c, got);
        std::printf("case1 ref=%d got=%d\n", (int)okr, (int)ok);
        if (!okr || !ok) return 1;
        if (ref != got) { Dump("ref1", ref); Dump("got1", got); return 2; }
    }

    // 2) Periodic edge, radius > half period, asymmetric weights, fixed prefix.
    {
        Ctx c;
        c.pts = {{0.01,0.01},{0.99,0.01},{0.01,0.99},{0.99,0.99},{0.50,0.02},{0.02,0.50},{0.98,0.50},{0.50,0.98},{0.30,0.70},{0.70,0.30},{0.50,0.50},{0.25,0.25}};
        c.layers = {1,1,1,1,0,0,0,0,2,2,1,0};
        c.slots  = {1,0,2,1,0,1,2,1,0,1,0};
        c.fixed  = {1,4};
        c.dmax = 0.80; c.tiling = true; c.bmin = {0,0}; c.bmax = {1,1};
        std::vector<size_t> ref, got(c.slots.size(), 999);
        bool okr = Reference(c, ref);
        Elim e; Setup(e, c);
        bool ok = RunScheduled(e, c, got);
        std::printf("case2 ref=%d got=%d\n", (int)okr, (int)ok);
        if (!okr || !ok) return 3;
        if (ref != got) { Dump("ref2", ref); Dump("got2", got); return 4; }
    }

    // 3) Offset bounds (2..6 x -1..3), radius > period, and several layers.
    {
        Ctx c;
        c.pts = {{2.05,-0.95},{5.95,-0.95},{2.05,2.95},{5.95,2.95},{4.00,-0.98},{2.02,1.00},{5.98,1.00},{4.00,2.98},{3.20,1.80},{4.80,0.20},{4.00,1.00},{3.00,0.00},{2.50,2.50},{5.50,1.50}};
        c.layers = {0,0,1,1,2,2,0,0,1,2,1,2,0,1};
        c.slots  = {0,1,2,0,1,2,0,1,2,0,1};
        c.fixed  = {0,2}; // slot0 layer0 index0, slot1 layer1 index2
        c.dmax = 2.5;    // larger than the period (4 in x, 4 in y)
        c.tiling = true; c.bmin = {2,-1}; c.bmax = {6,3};
        std::vector<size_t> ref, got(c.slots.size(), 999);
        bool okr = Reference(c, ref);
        Elim e; Setup(e, c);
        bool ok = RunScheduled(e, c, got);
        std::printf("case3 ref=%d got=%d\n", (int)okr, (int)ok);
        if (!okr || !ok) return 15;
        if (ref != got) { Dump("ref3", ref); Dump("got3", got); return 16; }
    }

    // 4) Vector overload, non-tiled, and repeatability.
    {
        Ctx c;
        c.pts = {{0.1,0.1},{0.9,0.1},{0.5,0.5},{0.2,0.8},{0.8,0.8},{0.4,0.3},{0.6,0.7},{0.3,0.5}};
        c.layers = {0,0,1,1,2,2,0,1};
        c.slots  = {0,1,2,0,1,0};
        c.fixed  = {0};
        c.dmax = 0.35; c.tiling = false; c.bmin = {0,0}; c.bmax = {1,1};
        std::vector<size_t> ref, got(c.slots.size(), 999);
        bool okr = Reference(c, ref);
        Elim e; Setup(e, c);
        std::vector<int> ls = c.layers, sl = c.slots;
        std::vector<size_t> out1, out2;
        for (int r = 0; r < 2; ++r) {
            std::vector<size_t> &o = r == 0 ? out1 : out2;
            if (!e.EliminateScheduled(c.pts.data(), c.pts.size(), ls, sl, c.fixed, o, c.dmax, WF)) return 17;
        }
        std::printf("case4 ref=%d got=%d\n", (int)okr, out1 == ref);
        if (!okr) return 18;
        if (out1 != ref || out2 != ref) { Dump("ref4", ref); Dump("got4", out1); return 19; }
    }

    // 3) Failure cases leave output untouched.
    {
        Elim e; Ctx c;
        c.pts = {{0.1,0.1},{0.2,0.2},{0.3,0.3}};
        c.layers = {0,0,0}; c.slots = {0,0}; c.fixed = {};
        c.dmax = 0.1; c.tiling = false; c.bmin = {0,0}; c.bmax = {1,1};
        std::vector<size_t> sentinel = {77,88}, out = sentinel;
        auto w = [](V const&,V const&,double,double){return 1.0;};

        std::vector<size_t> dup = {0,0};
        if (e.EliminateScheduled(c.pts.data(),3,c.layers.data(),c.slots.data(),2,dup.data(),2,out.data(),c.dmax,w)) return 5;
        if (out != sentinel) return 6;

        std::vector<int> l2 = {0,1,1};
        std::vector<size_t> fix = {0,1};
        if (e.EliminateScheduled(c.pts.data(),3,l2.data(),c.slots.data(),2,fix.data(),2,out.data(),c.dmax,w)) return 7;

        if (e.EliminateScheduled(c.pts.data(),3,c.layers.data(),c.slots.data(),2,static_cast<size_t const *>(nullptr),0,out.data(),0.0,w)) return 8;

        std::vector<int> slots3 = {0,1,2};
        if (e.EliminateScheduled(c.pts.data(),3,c.layers.data(),slots3.data(),3,static_cast<size_t const *>(nullptr),0,out.data(),c.dmax,w)) return 9;

        std::vector<size_t> fidx = {5};
        if (e.EliminateScheduled(c.pts.data(),3,c.layers.data(),c.slots.data(),2,fidx.data(),1,out.data(),c.dmax,w)) return 10;

        std::vector<V> bad = {{0.1,0.1},{std::nan(""),0.2},{0.3,0.3}};
        if (e.EliminateScheduled(bad.data(),3,c.layers.data(),c.slots.data(),2,static_cast<size_t const *>(nullptr),0,out.data(),c.dmax,w)) return 11;

        e.SetTiling(true);
        std::vector<V> outside = {{0.1,0.1},{1.0,0.2},{0.3,0.3}};
        if (e.EliminateScheduled(outside.data(),3,c.layers.data(),c.slots.data(),2,static_cast<size_t const *>(nullptr),0,out.data(),c.dmax,w)) return 12;

        e.SetBoundsMax(V(0,0)); e.SetBoundsMin(V(0,0));
        if (e.EliminateScheduled(c.pts.data(),3,c.layers.data(),c.slots.data(),2,static_cast<size_t const *>(nullptr),0,out.data(),c.dmax,w)) return 13;

        if (out != sentinel) return 14;
    }

    std::puts("SCHEDULED OK");
    return 0;
}
