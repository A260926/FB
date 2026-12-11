#include "hierarchicalformfunctioncontainer.h"
#include "hierarchicalformfunction.h"
#include "hierarchicalformfunctioniterator.h"

#include <cstring>
#include <algorithm>

hierarchicalformfunctioncontainer::hierarchicalformfunctioncontainer(std::string formfunctiontypename, int elementtypenumber)
{
    myformfunctiontypename = formfunctiontypename;
    myelementtypenumber = elementtypenumber;
}

uint64_t hierarchicalformfunctioncontainer::entrykey(int h, int i, int j, int k, int l)
{
    // All indices are small; pack them into one 64 bit key.
    return  (uint64_t)(uint32_t)h        | ((uint64_t)(uint32_t)i << 8)
          | ((uint64_t)(uint32_t)j << 16) | ((uint64_t)(uint32_t)k << 32)
          | ((uint64_t)(uint32_t)l << 40);
}

uint32_t hierarchicalformfunctioncontainer::packexp(int e0, int e1, int e2)
{
    return (uint32_t)((e0 & 0x3FF) | ((e1 & 0x3FF) << 10) | ((e2 & 0xFFF) << 20));
}

void hierarchicalformfunctioncontainer::unpackexp(uint32_t e, int& e0, int& e1, int& e2)
{
    e0 = e & 0x3FF;
    e1 = (e >> 10) & 0x3FF;
    e2 = (e >> 20) & 0xFFF;
}

int hierarchicalformfunctioncontainer::getorcreateentry(int h, int i, int j, int k, int l)
{
    uint64_t key = entrykey(h, i, j, k, l);
    auto it = entryindex.find(key);
    if (it != entryindex.end())
        return it->second;

    entry e;
    e.h = h; e.i = i; e.j = j; e.k = k; e.l = l;
    int id = (int)entries.size();
    entries.push_back(std::move(e));
    entryindex[key] = id;

    if (h > highestorder)
        highestorder = h;
    return id;
}

void hierarchicalformfunctioncontainer::set(int h, int i, int j, int k, int l, int n, polynomial& poly)
{
    int id = getorcreateentry(h, i, j, k, l);
    entry& e = entries[id];
    if ((int)e.components.size() <= n)
        e.components.resize(n+1);

    compolynomial compact;
    auto coeffs = poly.get();
    for (int a = 0; a < (int)coeffs.size(); a++)
    {
        for (int b = 0; b < (int)coeffs[a].size(); b++)
        {
            for (int c = 0; c < (int)coeffs[a][b].size(); c++)
            {
                double v = coeffs[a][b][c];
                if (v == 0.0)
                    continue;
                compact.coefficients.push_back(v);
                compact.exponents.push_back(packexp(a, b, c));
            }
        }
    }
    e.components[n] = std::move(compact);
    if (n+1 > numcomponents)
        numcomponents = n+1;

    // New polynomials invalidate any finalized monomial table.
    finalized = false;
}

void hierarchicalformfunctioncontainer::finalize(void)
{
    if (finalized)
        return;

    // 1. Collect every distinct exponent triple, together with the shifted
    //    triples needed when a derivative is taken.
    tripleindex.clear();
    globaltriples.clear();
    auto inserttriple = [&](uint32_t t) -> int
    {
        auto it = tripleindex.find(t);
        if (it != tripleindex.end())
            return it->second;
        int id = (int)globaltriples.size();
        tripleindex[t] = id;
        globaltriples.push_back(t);
        return id;
    };

    for (const entry& e : entries)
        for (const compolynomial& cp : e.components)
            for (uint32_t t : cp.exponents)
            {
                int a, b, c;
                unpackexp(t, a, b, c);
                inserttriple(t);
                if (a > 0) inserttriple(packexp(a-1, b, c));
                if (b > 0) inserttriple(packexp(a, b-1, c));
                if (c > 0) inserttriple(packexp(a, b, c-1));
            }

    int nmono = (int)globaltriples.size();

    // 2. Derivative shift table: shiftedid[3*mid+axis] is the monomial id
    //    obtained after one derivative along axis (0 ki, 1 eta, 2 phi).
    shiftedid.assign(3*nmono, -1);
    for (int mid = 0; mid < nmono; mid++)
    {
        int a, b, c;
        unpackexp(globaltriples[mid], a, b, c);
        if (a > 0) shiftedid[3*mid+0] = tripleindex[packexp(a-1, b, c)];
        if (b > 0) shiftedid[3*mid+1] = tripleindex[packexp(a, b-1, c)];
        if (c > 0) shiftedid[3*mid+2] = tripleindex[packexp(a, b, c-1)];
    }

    // 3. Rewrite every polynomial's exponent list into global monomial ids
    //    and precompute the shifted term lists used by the derivatives.
    for (entry& e : entries)
    {
        // An entry carries an orientation only when a second orientation (k=1)
        // was stored for the same (order, dim, index, number).
        e.orientationindependent = (entryindex.find(entrykey(e.h, e.i, e.j, 1, e.l)) == entryindex.end());

        for (compolynomial& cp : e.components)
        {
            int nm = (int)cp.exponents.size();
            cp.monoids.resize(nm);
            for (int axis = 0; axis < 3; axis++)
                cp.derivterms[axis].clear();
            for (int q = 0; q < nm; q++)
            {
                uint32_t raw = cp.exponents[q];
                int mid = tripleindex[raw];
                cp.monoids[q] = mid;

                int a, b, c;
                unpackexp(raw, a, b, c);
                int exps[3] = {a, b, c};
                for (int axis = 0; axis < 3; axis++)
                {
                    int shifted = shiftedid[3*mid+axis];
                    if (shifted >= 0)
                        cp.derivterms[axis].push_back({shifted, (double)exps[axis]*cp.coefficients[q]});
                }
            }
        }
    }

    finalized = true;
}

void hierarchicalformfunctioncontainer::buildmonomialvalues(void)
{
    int np = numevaluationpoints;
    int nmono = (int)globaltriples.size();
    monovalues.assign((size_t)nmono*np, 0.0);
    if (np == 0 || nmono == 0)
        return;

    // Per-axis powers at every evaluation point.
    int maxki = 0, maxeta = 0, maxphi = 0;
    for (uint32_t t : globaltriples)
    {
        int a, b, c;
        unpackexp(t, a, b, c);
        if (a > maxki) maxki = a;
        if (b > maxeta) maxeta = b;
        if (c > maxphi) maxphi = c;
    }

    kipowers.assign((size_t)(maxki+1)*np, 0.0);
    etapowers.assign((size_t)(maxeta+1)*np, 0.0);
    phipowers.assign((size_t)(maxphi+1)*np, 0.0);
    double* ki = kipowers.data();
    double* eta = etapowers.data();
    double* phi = phipowers.data();
    for (int p = 0; p < np; p++)
    {
        ki[p] = 1.0;
        eta[p] = 1.0;
        phi[p] = 1.0;
    }
    for (int a = 1; a <= maxki; a++)
        for (int p = 0; p < np; p++)
            ki[a*np+p] = ki[(a-1)*np+p]*myevaluationpoints[3*p+0];
    for (int a = 1; a <= maxeta; a++)
        for (int p = 0; p < np; p++)
            eta[a*np+p] = eta[(a-1)*np+p]*myevaluationpoints[3*p+1];
    for (int a = 1; a <= maxphi; a++)
        for (int p = 0; p < np; p++)
            phi[a*np+p] = phi[(a-1)*np+p]*myevaluationpoints[3*p+2];

    // Every monomial value is one product of the three axis tables.
    for (int mid = 0; mid < nmono; mid++)
    {
        int a, b, c;
        unpackexp(globaltriples[mid], a, b, c);
        const double* pk = ki + (size_t)a*np;
        const double* pe = eta + (size_t)b*np;
        const double* pp = phi + (size_t)c*np;
        double* out = monovalues.data() + (size_t)mid*np;
        for (int p = 0; p < np; p++)
            out[p] = pk[p]*pe[p]*pp[p];
    }
}

void hierarchicalformfunctioncontainer::evaluate(std::vector<double> evaluationpoints)
{
    // Identical points after finalization: nothing to do.
    if (finalized && myevaluationpoints == evaluationpoints)
        return;

    myevaluationpoints = std::move(evaluationpoints);
    numevaluationpoints = myevaluationpoints.size()/3;

    finalize();
    buildmonomialvalues();
    clearrowcache();
}

namespace
{
    // Elementwise out[p] += coef*in[p]. The two buffers never alias (one is
    // the result matrix, the other the shared monomial table); restrict lets
    // the compiler vectorise the loop.
    inline void axpy(int n, double coef, const double* __restrict in, double* __restrict out)
    {
        for (int p = 0; p < n; p++)
            out[p] += coef*in[p];
    }
}

void hierarchicalformfunctioncontainer::accumulaterow(int entryid, int component, int whichderivative, double* output)
{
    const compolynomial& cp = entries[entryid].components[component];
    const int np = numevaluationpoints;
    const double* __restrict vals = monovalues.data();

    if (whichderivative == 0)
    {
        const int nm = (int)cp.monoids.size();
        for (int q = 0; q < nm; q++)
            axpy(np, cp.coefficients[q], vals + (size_t)cp.monoids[q]*np, output);
    }
    else
    {
        const auto& terms = cp.derivterms[whichderivative-1];
        for (const auto& term : terms)
            axpy(np, term.coefficient, vals + (size_t)term.monoid*np, output);
    }
}

uint64_t hierarchicalformfunctioncontainer::rowblockkey(int entryid, int whichderivative, int component)
{
    return ((uint64_t)(uint32_t)entryid << 5) | ((uint64_t)whichderivative << 2) | (uint64_t)component;
}

void hierarchicalformfunctioncontainer::clearrowcache(void)
{
    rowcache.clear();
    rowcacheindex.clear();
    rowsseenonce.clear();
    rowcachebytes = 0;
}

void hierarchicalformfunctioncontainer::fillrow(int entryid, int component, int whichderivative, double* output)
{
    // Orientation-dependent rows differ per total orientation: never shared.
    if (!entries[entryid].orientationindependent)
    {
        accumulaterow(entryid, component, whichderivative, output);
        return;
    }

    uint64_t key = rowblockkey(entryid, whichderivative, component);
    auto hit = rowcacheindex.find(key);
    if (hit != rowcacheindex.end())
    {
        rowcache.splice(rowcache.begin(), rowcache, hit->second);
        std::memcpy(output, hit->second->values.data(), (size_t)numevaluationpoints*sizeof(double));
        return;
    }

    // Lazy caching: compute directly on the first request and only retain a
    // row once a second total orientation asks for it. A single-orientation
    // run therefore never populates the cache.
    if (rowsseenonce.insert(key).second)
    {
        accumulaterow(entryid, component, whichderivative, output);
        return;
    }

    cachedrow row;
    row.key = key;
    row.values.assign(numevaluationpoints, 0.0);
    accumulaterow(entryid, component, whichderivative, row.values.data());
    std::memcpy(output, row.values.data(), (size_t)numevaluationpoints*sizeof(double));
    rowcachebytes += (long long)row.values.capacity()*sizeof(double);
    rowcache.push_front(std::move(row));
    rowcacheindex[key] = rowcache.begin();

    while (rowcachebytes > rowcachebytebudget && rowcache.size() > 1)
    {
        const cachedrow& last = rowcache.back();
        rowcachebytes -= (long long)last.values.capacity()*sizeof(double);
        rowcacheindex.erase(last.key);
        rowcache.pop_back();
    }
}
const std::vector<int>& hierarchicalformfunctioncontainer::getrowplan(int totalorientation, int order)
{
    uint64_t key = ((uint64_t)(uint32_t)totalorientation << 32) | (uint32_t)order;
    auto it = rowplans.find(key);
    if (it != rowplans.end())
        return it->second;

    std::vector<int> edgesorientations = orientation::getedgesorientationsfromtotalorientation(totalorientation, myelementtypenumber);
    std::vector<int> facesorientations = orientation::getfacesorientationsfromtotalorientation(totalorientation, myelementtypenumber);

    hierarchicalformfunctioniterator myiterator(myformfunctiontypename, myelementtypenumber, order);
    int nff = myiterator.count();

    std::vector<int> plan(nff);
    for (int ff = 0; ff < nff; ff++)
    {
        int h = myiterator.getformfunctionorder();
        int i = myiterator.getdimension();
        int j = myiterator.getnodeedgefacevolumeindex();
        int l = myiterator.getformfunctionindexincurrentorderinnodeedgefacevolume();

        // Orientation is non zero only for edges and faces and only when
        // several orientations were stored for this (order, dim, index).
        int orientation = 0;
        if (entryindex.count(entrykey(h, i, j, 1, l)) > 0)
        {
            if (i == 1)
                orientation = edgesorientations[j];
            if (i == 2)
                orientation = facesorientations[j];
        }

        plan[ff] = entryindex.find(entrykey(h, i, j, orientation, l))->second;
        myiterator.next();
    }

    auto inserted = rowplans.emplace(key, std::move(plan));
    return inserted.first->second;
}

densemat hierarchicalformfunctioncontainer::tomatrix(int totalorientation, int order, int whichderivative, int component)
{
    const std::vector<int>& plan = getrowplan(totalorientation, order);
    int nff = (int)plan.size();
    int np = numevaluationpoints;

    densemat valmat(nff, np, 0.0);
    double* out = valmat.getvalues();
    for (int ff = 0; ff < nff; ff++)
        fillrow(plan[ff], component, whichderivative, out + (size_t)ff*np);
    return valmat;
}

densemat hierarchicalformfunctioncontainer::tomatrix(int h, int i, int j, int k, int l, int m, int n)
{
    int entryid = entryindex.find(entrykey(h, i, j, k, l))->second;
    int np = numevaluationpoints;

    densemat out(1, np, 0.0);
    accumulaterow(entryid, n, m, out.getvalues());
    return out;
}

void hierarchicalformfunctioncontainer::print(bool printallderivatives)
{
    std::cout.precision(17);
    int np = numevaluationpoints;
    for (int id = 0; id < (int)entries.size(); id++)
    {
        const entry& e = entries[id];
        for (int n = 0; n < (int)e.components.size(); n++)
        {
            int maxder = printallderivatives ? 3 : 0;
            for (int m = 0; m <= maxder; m++)
            {
                std::vector<double> row(np, 0.0);
                accumulaterow(id, n, m, row.data());
                std::cout << "order " << e.h << "; dim " << e.i << "; sub elem index " << e.j
                          << "; orientation " << e.k << "; number " << e.l
                          << "; derivative " << m << "; comp " << n << ": ";
                for (int o = 0; o < np; o++)
                    std::cout << row[o] << " ";
                std::cout << std::endl;
            }
        }
    }
}
