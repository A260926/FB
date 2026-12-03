#include <cstdio>
#include <cmath>
#include <vector>
#include <random>
#include "cyVector.h"
#include "cySampleElim.h"

namespace {
typedef cy::Vec2d V;
typedef cy::WeightedSampleElimination2d E;

struct Case {
    std::vector<V> p;
    std::vector<int> lay, sl;
    std::vector<size_t> fx;
    double dm;
    bool tiling;
    V mn, mx;
};

double W(V const &a, V const &b, double d2, double dm) {
    double t = 1.0 - std::sqrt(d2) / dm;
    if (t < 0) t = 0;
    // asymmetric in a vs b, non-negative
    return t * t * (0.15 + 0.7 * a[0] + 0.2 * b[1]);
}

double D2(Case const &c, size_t i, size_t j) {
    if (!c.tiling) return (c.p[i] - c.p[j]).LengthSquared();
    double best = 1e300;
    for (int x = -3; x <= 3; ++x)
        for (int y = -3; y <= 3; ++y) {
            V q = c.p[j];
            q[0] += x * (c.mx[0] - c.mn[0]);
            q[1] += y * (c.mx[1] - c.mn[1]);
            V d = c.p[i] - q;
            double l = d.LengthSquared();
            if (l < best) best = l;
        }
    return best;
}

void Recompute(Case const &c, std::vector<char> const &alive, size_t i, double &out) {
    out = 0;
    for (size_t j = 0; j < c.p.size(); ++j) {
        if (j == i || !alive[j]) continue;
        double d2 = D2(c, i, j);
        if (d2 < c.dm * c.dm) out += W(c.p[i], c.p[j], d2, c.dm);
    }
}

bool Reference(Case const &c, std::vector<size_t> &out, bool &feasible) {
    size_t n = c.p.size(), fs = c.fx.size();
    feasible = true;
    size_t maxL = 0;
    for (int l : c.lay) if ((size_t)l > maxL) maxL = l;
    for (int l : c.sl) if ((size_t)l > maxL) maxL = l;
    std::vector<size_t> tg(maxL + 1, 0), fc(maxL + 1, 0);
    for (int l : c.sl) tg[l]++;
    std::vector<char> isf(n, 0);
    for (size_t k = 0; k < fs; ++k) {
        size_t f = c.fx[k];
        if (f >= n || isf[f] || c.lay[f] != c.sl[k]) { feasible = false; return false; }
        isf[f] = 1; fc[c.lay[f]]++;
    }
    std::vector<char> mv(n, 1), alive(n, 1);
    for (size_t i = 0; i < n; ++i) if (isf[i]) mv[i] = 0;
    std::vector<size_t> ma(maxL + 1, 0);
    for (size_t i = 0; i < n; ++i) if (mv[i]) ma[c.lay[i]]++;
    for (size_t l = 0; l <= maxL; ++l)
        if (fc[l] + ma[l] < tg[l]) { feasible = false; return false; }
    std::vector<double> sc(n, 0);
    for (size_t i = 0; i < n; ++i) Recompute(c, alive, i, sc[i]);
    while (true) {
        std::vector<char> act(maxL + 1, 0); size_t ac = 0;
        for (size_t l = 0; l <= maxL; ++l) if (fc[l] + ma[l] > tg[l]) { act[l] = 1; ac++; }
        if (!ac) break;
        size_t b = n; bool h = false;
        for (size_t i = 0; i < n; ++i) {
            if (!mv[i] || !alive[i] || !act[c.lay[i]]) continue;
            if (!h || sc[i] > sc[b] || (sc[i] == sc[b] && i < b)) { b = i; h = true; }
        }
        if (!h) return false;
        alive[b] = 0; ma[c.lay[b]]--;
        for (size_t i = 0; i < n; ++i) if (alive[i]) Recompute(c, alive, i, sc[i]);
    }
    out.assign(c.sl.size(), (size_t)-1);
    for (size_t k = 0; k < fs; ++k) out[k] = c.fx[k];
    std::vector<char> av(n, 0);
    for (size_t i = 0; i < n; ++i) if (alive[i] && mv[i]) av[i] = 1;
    for (size_t s = c.sl.size(); s > fs;) {
        --s; int l = c.sl[s];
        size_t b = n; bool h = false;
        for (size_t i = 0; i < n; ++i) {
            if (!av[i] || c.lay[i] != l) continue;
            if (!h || sc[i] > sc[b] || (sc[i] == sc[b] && i < b)) { b = i; h = true; }
        }
        if (!h) return false;
        av[b] = 0; out[s] = b;
    }
    return true;
}

auto WF = [](V const &a, V const &b, double d2, double dm) { return W(a, b, d2, dm); };
} // namespace

int main() {
    std::mt19937 rng(12345);
    std::uniform_real_distribution<double> U(0.0, 1.0);
    int okCount = 0, infeasible = 0;

    for (int trial = 0; trial < 400; ++trial) {
        Case c;
        c.tiling = (trial % 3) != 0;
        double base = (trial % 5) * 0.3 - 0.6;
        c.mn = V(base, -base);
        c.mx = V(base + 0.8 + 0.5 * (trial % 4), -base + 0.8 + 0.3 * (trial % 3));
        size_t n = 5 + rng() % 16;
        for (size_t i = 0; i < n; ++i) {
            V q;
            q[0] = c.mn[0] + U(rng) * (c.mx[0] - c.mn[0]);
            q[1] = c.mn[1] + U(rng) * (c.mx[1] - c.mn[1]);
            c.p.push_back(q);
            c.lay.push_back((int)(rng() % 4));
        }
        size_t slots = 1 + rng() % n;
        for (size_t s = 0; s < slots; ++s) c.sl.push_back((int)(rng() % 4));
        // fixed prefix consistent with slot layers: pick candidates whose layer == slot layer.
        size_t fs = rng() % (slots + 1);
        std::vector<char> used(n, 0);
        bool bad = false;
        for (size_t k = 0; k < fs; ++k) {
            int l = c.sl[k];
            std::vector<size_t> cand;
            for (size_t i = 0; i < n; ++i)
                if (!used[i] && c.lay[i] == l) cand.push_back(i);
            if (cand.empty()) { bad = true; break; }
            size_t pick = cand[rng() % cand.size()];
            used[pick] = 1; c.fx.push_back(pick);
        }
        (void)bad;
        double span = std::max(c.mx[0] - c.mn[0], c.mx[1] - c.mn[1]);
        c.dm = (0.02 + U(rng) * 1.1) * span; // can exceed period

        std::vector<size_t> ref;
        bool feasible = false;
        bool refOk = Reference(c, ref, feasible);
        E e; e.SetTiling(c.tiling); e.SetWeightLimiting(false); e.SetBoundsMin(c.mn); e.SetBoundsMax(c.mx);
        std::vector<size_t> got(c.sl.size(), 999);
        bool gotOk = e.EliminateScheduled(c.p.data(), c.p.size(), c.lay.data(), c.sl.data(),
                                          c.sl.size(), c.fx.data(), c.fx.size(), got.data(), c.dm, WF);
        if (!feasible) {
            infeasible++;
            if (gotOk) { std::printf("trial %d: expected failure but succeeded\n", trial); return 1; }
            continue;
        }
        if (!refOk) { std::printf("trial %d: reference failed on feasible\n", trial); return 2; }
        if (!gotOk) { std::printf("trial %d: unexpected failure\n", trial); return 3; }
        if (ref != got) {
            std::printf("trial %d mismatched tiling=%d dm=%.17g\n", trial, (int)c.tiling, c.dm);
            std::printf("bounds min=(%.17g,%.17g) max=(%.17g,%.17g)\n", c.mn[0], c.mn[1], c.mx[0], c.mx[1]);
            std::printf("layers:"); for (int v : c.lay) std::printf(" %d", v);
            std::printf("\nslots:"); for (int v : c.sl) std::printf(" %d", v);
            std::printf("\nfixed:"); for (size_t v : c.fx) std::printf(" %zu", v);
            std::printf("\npoints:\n");
            for (size_t i = 0; i < c.p.size(); ++i) std::printf("  %zu: %.17g %.17g\n", i, c.p[i][0], c.p[i][1]);
            std::printf("ref:"); for (size_t v : ref) std::printf(" %zu", v);
            std::printf("\ngot:"); for (size_t v : got) std::printf(" %zu", v);
            std::printf("\n");
            return 4;
        }
        okCount++;
    }
    std::printf("FUZZ OK feasible=%d infeasible=%d\n", okCount, infeasible);
    return 0;
}
