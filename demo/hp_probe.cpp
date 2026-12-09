// hp_probe: element-wise L2 projection of a smooth field onto the hierarchical
// H1 basis on a structured mesh of the unit square/cube, followed by point
// probing of the projected field (what a post-processing "interpolate at
// these points" step does: locate the element, evaluate the basis at the
// reference coordinates of the points, combine with the element dofs).
//
// usage: hp_probe <quad|hex> <order> <cells per side> <number of probes> [seed]
//
// Prints the L2 projection error, the largest probe error, phase timings and the
// CPU time split between basis work (build, evaluation, table extraction) and
// the driver's own arithmetic (mass matrices, solves, error and probe sums).

#include "selector.h"
#include "gausspoints.h"
#include "orientation.h"
#include "hierarchicalformfunctioncontainer.h"

#include <chrono>
#include <ctime>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{

double exactfield(double x, double y, double z)
{
    return std::exp(x) * std::sin(2.0*y + 0.5) * std::cos(z - 0.3);
}

struct lcg
{
    unsigned long long s;
    explicit lcg(unsigned long long seed) : s(seed*6364136223846793005ULL + 1442695040888963407ULL) {}
    double next(void)
    {
        s = s*6364136223846793005ULL + 1442695040888963407ULL;
        return ((s >> 11) & ((1ULL << 53) - 1)) / 9007199254740992.0;
    }
};

// Dense Cholesky factorisation and solve (row-major, in place).
bool cholesky(std::vector<double>& a, int n)
{
    for (int j = 0; j < n; j++)
    {
        double d = a[j*n+j];
        for (int k = 0; k < j; k++)
            d -= a[j*n+k]*a[j*n+k];
        if (d <= 0)
            return false;
        d = std::sqrt(d);
        a[j*n+j] = d;
        for (int i = j+1; i < n; i++)
        {
            double s = a[i*n+j];
            for (int k = 0; k < j; k++)
                s -= a[i*n+k]*a[j*n+k];
            a[i*n+j] = s/d;
        }
    }
    return true;
}

void cholsolve(const std::vector<double>& l, int n, std::vector<double>& b)
{
    for (int i = 0; i < n; i++)
    {
        double s = b[i];
        for (int k = 0; k < i; k++)
            s -= l[i*n+k]*b[k];
        b[i] = s/l[i*n+i];
    }
    for (int i = n-1; i >= 0; i--)
    {
        double s = b[i];
        for (int k = i+1; k < n; k++)
            s -= l[k*n+i]*b[k];
        b[i] = s/l[i*n+i];
    }
}

// Process CPU time so far, in milliseconds.
double cpunow(void)
{
    return 1000.0*std::clock()/CLOCKS_PER_SEC;
}

// CPU time spent in the driver's own arithmetic (projection solves, error and
// probe sums). Those windows only touch plain std::vector copies, never the library.
double drivercpu = 0;
struct driverwindow
{
    double s;
    driverwindow(void) : s(cpunow()) {}
    ~driverwindow(void) { drivercpu += cpunow() - s; }
};

std::vector<double> copyvalues(densemat m)
{
    double* v = m.getvalues();
    return std::vector<double>(v, v + (size_t)m.countrows()*m.countcolumns());
}

double msince(std::chrono::steady_clock::time_point t)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

}

int main(int argc, char** argv)
{
    if (argc < 5)
    {
        std::fprintf(stderr, "usage: %s <quad|hex> <order> <cells per side> <number of probes> [seed]\n", argv[0]);
        return 2;
    }
    std::string elname = argv[1];
    int order = std::atoi(argv[2]);
    int n = std::atoi(argv[3]);
    int numprobes = std::atoi(argv[4]);
    // seed 0 keeps the lexicographic node numbering, any other value shuffles it.
    unsigned long long seed = argc > 5 ? std::strtoull(argv[5], NULL, 10) : 0;

    int dim, tn;
    if (elname == "quad") { dim = 2; tn = 3; }
    else if (elname == "hex") { dim = 3; tn = 5; }
    else { std::fprintf(stderr, "element must be quad or hex\n"); return 2; }
    if (order < 1 || n < 1 || numprobes < 0) { std::fprintf(stderr, "bad arguments\n"); return 2; }

    // Corner layout of the reference quadrangle / hexahedron ([-1,1]^dim):
    const int qc[4][2] = {{0,0},{1,0},{1,1},{0,1}};
    int ncorners = (dim == 2) ? 4 : 8;

    // Structured mesh, nodes numbered through a fixed random permutation (as a mesher would):
    int nps = n+1;
    long long numnodes = (dim == 2) ? (long long)nps*nps : (long long)nps*nps*nps;
    std::vector<long long> perm(numnodes);
    for (long long i = 0; i < numnodes; i++)
        perm[i] = i;
    lcg permrng(seed + 7919);
    for (long long i = numnodes-1; i > 0 && seed != 0; i--)
    {
        long long j = (long long)(permrng.next()*(i+1));
        if (j > i) j = i;
        std::swap(perm[i], perm[j]);
    }
    int numcells = (dim == 2) ? n*n : n*n*n;
    std::vector<long long> nodelist(ncorners*numcells);
    for (int c = 0; c < numcells; c++)
    {
        int ci = c % n, cj = (c / n) % n, ck = (dim == 3) ? c / (n*n) : 0;
        for (int v = 0; v < ncorners; v++)
        {
            int di = qc[v%4][0], dj = qc[v%4][1], dk = v/4;
            long long g = (ci+di) + (long long)nps*((cj+dj) + (long long)nps*(ck+dk));
            nodelist[ncorners*c+v] = perm[g];
        }
    }
    std::vector<int> totor = orientation::gettotalorientation(tn, nodelist);

    double h = 1.0/n;
    double detj = std::pow(h/2.0, dim);

    auto tstart = std::chrono::steady_clock::now();

    // Hierarchical H1 basis up to 'order':
    auto t0 = std::chrono::steady_clock::now();
    std::shared_ptr<hierarchicalformfunction> ff = selector::select(tn, "h1");
    hierarchicalformfunctioncontainer basis = ff->evalat(order);
    int nff = ff->count(order);
    double tbuild = msince(t0);

    // Cells grouped by total orientation (in order of first appearance):
    std::vector<int> orlist;
    std::map<int, std::vector<int>> cellsof;
    for (int c = 0; c < numcells; c++)
    {
        if (cellsof.count(totor[c]) == 0)
            orlist.push_back(totor[c]);
        cellsof[totor[c]].push_back(c);
    }

    // Basis at the Gauss points + element-wise L2 projection, one orientation at a time:
    double tgauss = 0, tproj = 0;
    t0 = std::chrono::steady_clock::now();
    gausspoints gp(tn, 2*order);
    std::vector<double> gpc = gp.getcoordinates();
    std::vector<double> gpw = gp.getweights();
    int ngp = gp.count();
    basis.evaluate(gpc);
    tgauss += msince(t0);
    double gradtrace = 0;
    std::vector<double> dofs(nff*numcells);
    for (int o : orlist)
    {
        t0 = std::chrono::steady_clock::now();
        std::vector<double> pv = copyvalues(basis.tomatrix(o, order, 0, 0));
        // Gradient tables are needed for stiffness terms; record a checksum of them:
        for (int d = 1; d <= dim; d++)
        {
            std::vector<double> gv = copyvalues(basis.tomatrix(o, order, d, 0));
            driverwindow dw;
            for (int i = 0; i < nff; i++)
                for (int q = 0; q < ngp; q++)
                    gradtrace += gv[i*ngp+q]*gv[i*ngp+q]*gpw[q];
        }
        tgauss += msince(t0);

        t0 = std::chrono::steady_clock::now();
        {
            driverwindow dw;
            std::vector<double> m(nff*nff, 0.0);
            for (int i = 0; i < nff; i++)
                for (int j = 0; j <= i; j++)
                {
                    double s = 0;
                    for (int q = 0; q < ngp; q++)
                        s += pv[i*ngp+q]*pv[j*ngp+q]*gpw[q];
                    m[i*nff+j] = s;
                    m[j*nff+i] = s;
                }
            if (!cholesky(m, nff))
            {
                std::fprintf(stderr, "mass matrix not positive definite (order %d)\n", order);
                return 1;
            }
            std::vector<double> fq(ngp), b(nff);
            for (int c : cellsof[o])
            {
                int ci = c % n, cj = (c / n) % n, ck = (dim == 3) ? c / (n*n) : 0;
                for (int q = 0; q < ngp; q++)
                {
                    double x = (ci + (gpc[3*q+0]+1)/2)*h;
                    double y = (cj + (gpc[3*q+1]+1)/2)*h;
                    double z = (dim == 3) ? (ck + (gpc[3*q+2]+1)/2)*h : 0.0;
                    fq[q] = exactfield(x, y, z);
                }
                for (int i = 0; i < nff; i++)
                {
                    b[i] = 0.0;
                    for (int q = 0; q < ngp; q++)
                        b[i] += pv[i*ngp+q]*fq[q]*gpw[q];
                }
                cholsolve(m, nff, b);
                for (int i = 0; i < nff; i++)
                    dofs[nff*c+i] = b[i];
            }
        }
        tproj += msince(t0);
    }

    // L2 error on a finer rule than the one used for the projection:
    t0 = std::chrono::steady_clock::now();
    gausspoints gperr(tn, 2*order+2);
    std::vector<double> gec = gperr.getcoordinates();
    std::vector<double> gew = gperr.getweights();
    int nge = gperr.count();
    basis.evaluate(gec);
    double l2err2 = 0, l2norm2 = 0;
    for (int o : orlist)
    {
        std::vector<double> ev = copyvalues(basis.tomatrix(o, order, 0, 0));
        driverwindow dw;
        for (int c : cellsof[o])
        {
            int ci = c % n, cj = (c / n) % n, ck = (dim == 3) ? c / (n*n) : 0;
            for (int q = 0; q < nge; q++)
            {
                double x = (ci + (gec[3*q+0]+1)/2)*h;
                double y = (cj + (gec[3*q+1]+1)/2)*h;
                double z = (dim == 3) ? (ck + (gec[3*q+2]+1)/2)*h : 0.0;
                double f = exactfield(x, y, z);
                double uh = 0;
                for (int i = 0; i < nff; i++)
                    uh += dofs[nff*c+i]*ev[i*nge+q];
                l2err2 += (uh-f)*(uh-f)*gew[q]*detj;
                l2norm2 += f*f*gew[q]*detj;
            }
        }
    }
    double terr = msince(t0);


    // Probes: random points, grouped by element, basis evaluated at their reference coordinates.
    t0 = std::chrono::steady_clock::now();
    lcg rng(seed + 1);
    std::vector<std::vector<double>> probesincell(numcells);
    for (int p = 0; p < numprobes; p++)
    {
        double x = rng.next(), y = rng.next(), z = (dim == 3) ? rng.next() : 0.0;
        int ci = std::min((int)(x/h), n-1), cj = std::min((int)(y/h), n-1), ck = (dim == 3) ? std::min((int)(z/h), n-1) : 0;
        int c = ci + n*(cj + n*ck);
        probesincell[c].push_back(x);
        probesincell[c].push_back(y);
        probesincell[c].push_back(z);
    }
    double probemax = 0;
    long long probed = 0;
    for (int c = 0; c < numcells; c++)
    {
        std::vector<double>& pts = probesincell[c];
        int np = pts.size()/3;
        if (np == 0)
            continue;
        int ci = c % n, cj = (c / n) % n, ck = (dim == 3) ? c / (n*n) : 0;
        std::vector<double> ref(3*np, 0.0);
        for (int p = 0; p < np; p++)
        {
            ref[3*p+0] = 2*(pts[3*p+0]/h - ci) - 1;
            ref[3*p+1] = 2*(pts[3*p+1]/h - cj) - 1;
            ref[3*p+2] = (dim == 3) ? 2*(pts[3*p+2]/h - ck) - 1 : 0.0;
        }
        basis.evaluate(ref);
        std::vector<double> vv = copyvalues(basis.tomatrix(totor[c], order, 0, 0));
        driverwindow dw;
        for (int p = 0; p < np; p++)
        {
            double uh = 0;
            for (int i = 0; i < nff; i++)
                uh += dofs[nff*c+i]*vv[i*np+p];
            double e = std::fabs(uh - exactfield(pts[3*p+0], pts[3*p+1], pts[3*p+2]));
            if (e > probemax)
                probemax = e;
            probed++;
        }
    }
    double tprobe = msince(t0);
    // Everything since start-up minus the driver windows:
    double cputotal = cpunow();

    std::printf("element=%s order=%d cells=%d dofs/cell=%d gausspoints=%d orientations=%zu\n", elname.c_str(), order, numcells, nff, ngp, orlist.size());
    std::printf("l2_relative_error=%.6e\n", std::sqrt(l2err2/l2norm2));
    std::printf("probe_max_error=%.6e probes=%lld\n", probemax, probed);
    std::printf("gradient_checksum=%.12e\n", gradtrace);
    std::printf("time_ms build=%.1f gauss=%.1f projection=%.1f error=%.1f probes=%.1f total=%.1f\n", tbuild, tgauss, tproj, terr, tprobe, msince(tstart));
    std::printf("cpu_ms basis=%.1f driver=%.1f\n", cputotal - drivercpu, drivercpu);
    return 0;
}
