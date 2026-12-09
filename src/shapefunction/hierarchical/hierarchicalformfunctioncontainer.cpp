#include "hierarchicalformfunctioncontainer.h"
#include "hierarchicalformfunction.h"
#include "hierarchicalformfunctioniterator.h"

#include <cmath>
#include <cstdint>
#include <cstring>

std::size_t hierarchicalformfunctioncontainer::vectorhash::operator()(const std::vector<double>& v) const
{
    std::size_t h = 1469598103934665603ULL;
    for (double x : v)
    {
        std::uint64_t bits;
        std::memcpy(&bits, &x, sizeof(bits));
        h ^= bits;
        h *= 1099511628211ULL;
    }
    return h;
}

namespace
{
    // Value-only Horner, degree outer / points inner so the point loop has no
    // carried dependency and streams a contiguous coordinate array.
    void hornerval(const double* f, int deg, const double* x, int np, double* val)
    {
        double fa = f[deg];
        for (int p = 0; p < np; p++)
            val[p] = fa;
        for (int a = deg-1; a >= 0; a--)
        {
            double ca = f[a];
            for (int p = 0; p < np; p++)
                val[p] = val[p]*x[p] + ca;
        }
    }

    // Simultaneous value and first derivative Horner, same layout.
    void hornervalder(const double* f, int deg, const double* x, int np, double* val, double* der)
    {
        double fa = f[deg];
        for (int p = 0; p < np; p++)
        {
            val[p] = fa;
            der[p] = 0.0;
        }
        for (int a = deg-1; a >= 0; a--)
        {
            double ca = f[a];
            for (int p = 0; p < np; p++)
            {
                der[p] = der[p]*x[p] + val[p];
                val[p] = val[p]*x[p] + ca;
            }
        }
    }
}

hierarchicalformfunctioncontainer::hierarchicalformfunctioncontainer(std::string formfunctiontypename, int elementtypenumber)
{
    myformfunctiontypename = formfunctiontypename;
    myelementtypenumber = elementtypenumber;
}

int hierarchicalformfunctioncontainer::getleafid(int h, int i, int j, int k, int l)
{
    if (h >= (int)leafindex.size())
        return -1;
    if (i >= (int)leafindex[h].size())
        return -1;
    if (j >= (int)leafindex[h][i].size())
        return -1;
    if (k >= (int)leafindex[h][i][j].size())
        return -1;
    if (l >= (int)leafindex[h][i][j][k].size())
        return -1;
    return leafindex[h][i][j][k][l];
}

int hierarchicalformfunctioncontainer::internfactor(int axis, const std::vector<double>& factor)
{
    auto& pool = factorcoeff[axis];
    auto& map = factormap[axis];
    auto it = map.find(factor);
    if (it != map.end())
        return it->second;
    int id = (int)pool.size();
    map.emplace(factor, id);
    pool.push_back(factor);
    return id;
}

bool hierarchicalformfunctioncontainer::tryseparate(flatpoly& fp)
{
    const int A = fp.numki, B = fp.numeta, G = fp.numphi;
    const double* c = fp.coeff.data();

    // A rank-one tensor needs a nonzero pivot.
    int a0 = -1, b0 = -1, g0 = -1;
    for (int a = 0; a < A && a0 == -1; a++)
        for (int b = 0; b < B && a0 == -1; b++)
            for (int g = 0; g < G; g++)
                if (c[((size_t)a*B + b)*G + g] != 0.0)
                { a0 = a; b0 = b; g0 = g; break; }
    if (a0 == -1)
        return false;

    std::vector<double> fki(A), feta(B), fphi(G);
    for (int a = 0; a < A; a++)
        fki[a] = c[((size_t)a*B + b0)*G + g0];
    double pivot = fki[a0];
    for (int b = 0; b < B; b++)
        feta[b] = c[((size_t)a0*B + b)*G + g0]/pivot;
    for (int g = 0; g < G; g++)
        fphi[g] = c[((size_t)a0*B + b0)*G + g]/(pivot*feta[b0]);

    // Verify the factorization over every coefficient (zeros included).
    const double tol = 1e-14;
    for (int a = 0; a < A; a++)
        for (int b = 0; b < B; b++)
            for (int g = 0; g < G; g++)
            {
                double exact = c[((size_t)a*B + b)*G + g];
                double approx = fki[a]*feta[b]*fphi[g];
                double scale = std::fabs(exact) > 1.0 ? std::fabs(exact) : 1.0;
                if (std::fabs(exact-approx) > tol*scale)
                    return false;
            }

    fp.separable = true;
    fp.factorid[0] = internfactor(0, fki);
    fp.factorid[1] = internfactor(1, feta);
    fp.factorid[2] = internfactor(2, fphi);
    fp.coeff.clear();
    fp.coeff.shrink_to_fit();
    return true;
}

void hierarchicalformfunctioncontainer::set(int h, int i, int j, int k, int l, int n, polynomial& poly)
{
    if (h > highestorder)
        highestorder = h;

    // Grow the index skeleton:
    if ((int)leafindex.size() < h+1)
        leafindex.resize(h+1);
    if ((int)leafindex[h].size() < 4)
        leafindex[h].resize(4);
    if ((int)leafindex[h][i].size() < j+1)
        leafindex[h][i].resize(j+1);
    if ((int)leafindex[h][i][j].size() < k+1)
        leafindex[h][i][j].resize(k+1);
    if ((int)leafindex[h][i][j][k].size() < l+1)
        leafindex[h][i][j][k].resize(l+1, -1);

    int id = leafindex[h][i][j][k][l];
    if (id == -1)
    {
        leaf newleaf;
        newleaf.h = h; newleaf.i = i; newleaf.j = j; newleaf.k = k; newleaf.l = l;
        leaves.push_back(std::move(newleaf));
        id = (int)leaves.size()-1;
        leafindex[h][i][j][k][l] = id;
    }
    leaf& target = leaves[id];
    if ((int)target.components.size() < n+1)
        target.components.resize(n+1);

    // Compress the polynomial coefficient tensor into one contiguous block.
    auto coefftensor = poly.get();
    flatpoly fp;
    fp.numki = (int)coefftensor.size();
    if (fp.numki == 0)
        fp.numki = 1;
    fp.numeta = 1;
    fp.numphi = 1;
    for (int a = 0; a < (int)coefftensor.size(); a++)
    {
        if ((int)coefftensor[a].size() > fp.numeta)
            fp.numeta = (int)coefftensor[a].size();
        for (int b = 0; b < (int)coefftensor[a].size(); b++)
            if ((int)coefftensor[a][b].size() > fp.numphi)
                fp.numphi = (int)coefftensor[a][b].size();
    }
    fp.coeff.assign((size_t)fp.numki*fp.numeta*fp.numphi, 0.0);
    for (int a = 0; a < (int)coefftensor.size(); a++)
        for (int b = 0; b < (int)coefftensor[a].size(); b++)
            for (int g = 0; g < (int)coefftensor[a][b].size(); g++)
                fp.coeff[((size_t)a*fp.numeta + b)*fp.numphi + g] = coefftensor[a][b][g];

    // Tensor-product bases (line/quadrangle/hexahedron) become three cheap
    // interned univariate factors; the others keep their dense block.
    tryseparate(fp);

    target.components[n] = std::move(fp);
}

void hierarchicalformfunctioncontainer::evaluate(std::vector<double> evaluationpoints)
{
    if (myevaluationpoints == evaluationpoints)
        return;

    myevaluationpoints = std::move(evaluationpoints);
    numevaluationpoints = (int)myevaluationpoints.size()/3;
    int np = numevaluationpoints;

    // Split the interleaved coordinates into contiguous arrays.
    coordki.resize(np);
    coordeta.resize(np);
    coordphi.resize(np);
    for (int p = 0; p < np; p++)
    {
        coordki[p]  = myevaluationpoints[3*p+0];
        coordeta[p] = myevaluationpoints[3*p+1];
        coordphi[p] = myevaluationpoints[3*p+2];
    }

    // (Re)allocate the flat per-axis factor value/derivative arenas. Each
    // distinct factor is evaluated at most once for these points.
    const double* coord[3] = {coordki.data(), coordeta.data(), coordphi.data()};
    for (int axis = 0; axis < 3; axis++)
    {
        int nf = (int)factorcoeff[axis].size();
        factorval[axis].assign((size_t)nf*np, 0.0);
        factorder[axis].assign((size_t)nf*np, 0.0);
        factorvaldone[axis].assign(nf, 0);
        factorderdone[axis].assign(nf, 0);
        factorcoord[axis] = coord[axis];
    }
}

const double* hierarchicalformfunctioncontainer::factorvalue(int axis, int id, int np)
{
    if (!factorvaldone[axis][id])
    {
        const auto& f = factorcoeff[axis][id];
        hornerval(f.data(), (int)f.size()-1, factorcoord[axis], np,
                  factorval[axis].data() + (size_t)id*np);
        factorvaldone[axis][id] = 1;
    }
    return factorval[axis].data() + (size_t)id*np;
}

void hierarchicalformfunctioncontainer::factorvalder(int axis, int id, int np,
                                                      const double*& val, const double*& der)
{
    if (!factorderdone[axis][id])
    {
        const auto& f = factorcoeff[axis][id];
        double* v = factorval[axis].data() + (size_t)id*np;
        double* d = factorder[axis].data() + (size_t)id*np;
        hornervalder(f.data(), (int)f.size()-1, factorcoord[axis], np, v, d);
        factorderdone[axis][id] = 1;
        factorvaldone[axis][id] = 1;
    }
    else if (!factorvaldone[axis][id])
    {
        const auto& f = factorcoeff[axis][id];
        hornerval(f.data(), (int)f.size()-1, factorcoord[axis], np,
                  factorval[axis].data() + (size_t)id*np);
        factorvaldone[axis][id] = 1;
    }
    val = factorval[axis].data() + (size_t)id*np;
    der = factorder[axis].data() + (size_t)id*np;
}

void hierarchicalformfunctioncontainer::writerow(const flatpoly& fp, int derivative, int np, double* dst)
{
    if (fp.separable)
    {
        if (derivative == 0)
        {
            const double* k0 = factorvalue(0, fp.factorid[0], np);
            const double* e0 = factorvalue(1, fp.factorid[1], np);
            const double* p0 = factorvalue(2, fp.factorid[2], np);
            for (int p = 0; p < np; p++)
                dst[p] = k0[p]*e0[p]*p0[p];
            return;
        }

        const double* k0, *k1, *e0, *e1, *p0, *p1;
        factorvalder(0, fp.factorid[0], np, k0, k1);
        factorvalder(1, fp.factorid[1], np, e0, e1);
        factorvalder(2, fp.factorid[2], np, p0, p1);
        if (derivative == 1)
            for (int p = 0; p < np; p++) dst[p] = k1[p]*e0[p]*p0[p];
        else if (derivative == 2)
            for (int p = 0; p < np; p++) dst[p] = k0[p]*e1[p]*p0[p];
        else
            for (int p = 0; p < np; p++) dst[p] = k0[p]*e0[p]*p1[p];
        return;
    }

    // Non separable polynomial (triangle/tetrahedron/prism): dense Horner.
    if (derivative == 0)
    {
        densevalues(fp, np, dst);
        return;
    }
    double *pv, *pdki, *pdeta, *pdphi;
    denseallderivatives(fp, np, pv, pdki, pdeta, pdphi);
    const double* src = (derivative == 1) ? pdki : (derivative == 2) ? pdeta : pdphi;
    std::memcpy(dst, src, (size_t)np*sizeof(double));
}

void hierarchicalformfunctioncontainer::ensurescratch(int np)
{
    for (auto& s : scratch)
        if ((int)s.size() < np)
            s.resize(np);
}

std::shared_ptr<hierarchicalformfunctioncontainer::rowlayout>
hierarchicalformfunctioncontainer::getrowlayout(int totalorientation, int order)
{
    long long key = ((long long)totalorientation)*64 + order;
    auto it = layoutcache.find(key);
    if (it != layoutcache.end())
        return it->second;

    std::vector<int> edgesorientations = orientation::getedgesorientationsfromtotalorientation(totalorientation, myelementtypenumber);
    std::vector<int> facesorientations = orientation::getfacesorientationsfromtotalorientation(totalorientation, myelementtypenumber);

    hierarchicalformfunctioniterator myiterator(myformfunctiontypename, myelementtypenumber, order);
    int numff = myiterator.count();

    auto layout = std::make_shared<rowlayout>();
    layout->rowleafid.resize(numff);

    for (int ff = 0; ff < numff; ff++)
    {
        int h = myiterator.getformfunctionorder();
        int i = myiterator.getdimension();
        int j = myiterator.getnodeedgefacevolumeindex();
        int l = myiterator.getformfunctionindexincurrentorderinnodeedgefacevolume();

        int orientation = 0;
        if (i == 1 && (int)leafindex[h][i][j].size() > 1)
            orientation = edgesorientations[j];
        if (i == 2 && (int)leafindex[h][i][j].size() > 1)
            orientation = facesorientations[j];

        int id = getleafid(h, i, j, orientation, l);
        if (id == -1)
            id = getleafid(h, i, j, 0, l);
        layout->rowleafid[ff] = id;

        myiterator.next();
    }

    layoutcache[key] = layout;
    return layout;
}

void hierarchicalformfunctioncontainer::densevalues(const flatpoly& fp, int np, double* out)
{
    ensurescratch(np);

    // Dense 3D Horner.
    const int A = fp.numki, B = fp.numeta, G = fp.numphi;
    const double* c = fp.coeff.data();
    const double* ki = coordki.data();
    const double* eta = coordeta.data();
    const double* phi = coordphi.data();
    double* v = scratch[0].data();
    double* s = scratch[1].data();
    double* rs = scratch[2].data();
    std::memset(v, 0, (size_t)np*sizeof(double));
    for (int a = A-1; a >= 0; a--)
    {
        std::memset(s, 0, (size_t)np*sizeof(double));
        for (int b = B-1; b >= 0; b--)
        {
            std::memset(rs, 0, (size_t)np*sizeof(double));
            const double* crow = c + ((size_t)a*B + b)*G;
            for (int g = G-1; g >= 0; g--)
            {
                double cg = crow[g];
                for (int p = 0; p < np; p++)
                    rs[p] = rs[p]*phi[p] + cg;
            }
            for (int p = 0; p < np; p++)
                s[p] = s[p]*eta[p] + rs[p];
        }
        for (int p = 0; p < np; p++)
            v[p] = v[p]*ki[p] + s[p];
    }
    std::memcpy(out, v, (size_t)np*sizeof(double));
}

void hierarchicalformfunctioncontainer::denseallderivatives(const flatpoly& fp, int np,
        double*& pv, double*& pdki, double*& pdeta, double*& pdphi)
{
    ensurescratch(np);

    // Dense 3D Horner with derivative propagation.
    const int A = fp.numki, B = fp.numeta, G = fp.numphi;
    const double* c = fp.coeff.data();
    const double* ki = coordki.data();
    const double* eta = coordeta.data();
    const double* phi = coordphi.data();
    double* v = scratch[0].data();    double* dki = scratch[1].data();
    double* deta = scratch[2].data(); double* dphi = scratch[3].data();
    double* s = scratch[4].data();    double* t = scratch[5].data();
    double* u = scratch[6].data();    double* rs = scratch[7].data();
    double* ru = scratch[8].data();
    std::memset(v, 0, (size_t)np*sizeof(double));
    std::memset(dki, 0, (size_t)np*sizeof(double));
    std::memset(deta, 0, (size_t)np*sizeof(double));
    std::memset(dphi, 0, (size_t)np*sizeof(double));

    for (int a = A-1; a >= 0; a--)
    {
        std::memset(s, 0, (size_t)np*sizeof(double));
        std::memset(t, 0, (size_t)np*sizeof(double));
        std::memset(u, 0, (size_t)np*sizeof(double));
        for (int b = B-1; b >= 0; b--)
        {
            std::memset(rs, 0, (size_t)np*sizeof(double));
            std::memset(ru, 0, (size_t)np*sizeof(double));
            const double* crow = c + ((size_t)a*B + b)*G;
            for (int g = G-1; g >= 0; g--)
            {
                double cg = crow[g];
                for (int p = 0; p < np; p++)
                {
                    double ph = phi[p];
                    ru[p] = ru[p]*ph + rs[p];
                    rs[p] = rs[p]*ph + cg;
                }
            }
            for (int p = 0; p < np; p++)
            {
                double eh = eta[p];
                u[p] = u[p]*eh + ru[p];
                t[p] = t[p]*eh + s[p];
                s[p] = s[p]*eh + rs[p];
            }
        }
        for (int p = 0; p < np; p++)
        {
            double kh = ki[p];
            dphi[p] = dphi[p]*kh + u[p];
            deta[p] = deta[p]*kh + t[p];
            dki[p]  = dki[p]*kh  + v[p];
            v[p]    = v[p]*kh    + s[p];
        }
    }
    pv = v; pdki = dki; pdeta = deta; pdphi = dphi;
}

densemat hierarchicalformfunctioncontainer::tomatrix(int totalorientation, int order, int whichderivative, int component)
{
    int np = numevaluationpoints;
    auto layout = getrowlayout(totalorientation, order);
    int numff = (int)layout->rowleafid.size();

    densemat valmat(numff, np);
    double* out = valmat.getvalues();

    for (int ff = 0; ff < numff; ff++)
        writerow(leaves[layout->rowleafid[ff]].components[component], whichderivative, np,
                 out + (size_t)ff*np);

    return valmat;
}

densemat hierarchicalformfunctioncontainer::tomatrix(int h, int i, int j, int k, int l, int m, int n)
{
    int np = numevaluationpoints;
    int id = getleafid(h, i, j, k, l);
    densemat outmat(1, np);
    if (id == -1)
        return outmat;

    writerow(leaves[id].components[n], m, np, outmat.getvalues());
    return outmat;
}

void hierarchicalformfunctioncontainer::print(bool printallderivatives)
{
    std::cout.precision(17);
    int np = numevaluationpoints;
    for (const leaf& lf : leaves)
    {
        for (int n = 0; n < (int)lf.components.size(); n++)
        {
            densemat row = tomatrix(lf.h, lf.i, lf.j, lf.k, lf.l, 0, n);
            std::cout << "order " << lf.h << "; dim " << lf.i << "; sub elem index " << lf.j
                      << "; orientation " << lf.k << "; number " << lf.l << "; derivative 0; comp " << n << ": ";
            const double* v = row.getvalues();
            for (int o = 0; o < np; o++)
                std::cout << v[o] << " ";
            std::cout << std::endl;

            if (printallderivatives)
            {
                for (int m = 1; m <= 3; m++)
                {
                    densemat drow = tomatrix(lf.h, lf.i, lf.j, lf.k, lf.l, m, n);
                    const double* dv = drow.getvalues();
                    std::cout << "order " << lf.h << "; dim " << lf.i << "; sub elem index " << lf.j
                              << "; orientation " << lf.k << "; number " << lf.l << "; derivative " << m
                              << "; comp " << n << ": ";
                    for (int o = 0; o < np; o++)
                        std::cout << dv[o] << " ";
                    std::cout << std::endl;
                }
            }
        }
    }
}
