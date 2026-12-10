#include "hierarchicalformfunctioncontainer.h"
#include "hierarchicalformfunction.h"
#include "hierarchicalformfunctioniterator.h"
#include <cstring>

hierarchicalformfunctioncontainer::hierarchicalformfunctioncontainer(std::string formfunctiontypename, int elementtypenumber)
{
    myformfunctiontypename = formfunctiontypename;
    myelementtypenumber = elementtypenumber;
}

namespace
{
    uint64_t hashdouble(uint64_t h, double v)
    {
        uint64_t b;
        std::memcpy(&b, &v, 8);
        h ^= b;
        h *= 1099511628211ULL;
        return h;
    }
}

int hierarchicalformfunctioncontainer::registerform(const double* form)
{
    uint64_t h = 1469598103934665603ULL;
    for (int i = 0; i < 4; i++)
        h = hashdouble(h, form[i]);

    std::vector<int>& candidates = myformhash[h];
    for (int id : candidates)
    {
        if (myforms[id][0] == form[0] && myforms[id][1] == form[1] && myforms[id][2] == form[2] && myforms[id][3] == form[3])
            return id;
    }
    int id = myforms.size();
    myforms.push_back({form[0], form[1], form[2], form[3]});
    candidates.push_back(id);
    return id;
}

int hierarchicalformfunctioncontainer::registerfactor(const std::vector<double>& coeffs, const double* form)
{
    int formid = registerform(form);

    uint64_t h = 1469598103934665603ULL;
    for (double c : coeffs)
        h = hashdouble(h, c);
    h = hashdouble(h, (double)formid);

    std::vector<int>& candidates = myfactorhash[h];
    for (int id : candidates)
    {
        if (myfactors[id].coeffs == coeffs && myfactors[id].formid == formid)
            return id;
    }
    int id = myfactors.size();
    myfactors.push_back(factor{coeffs, formid});
    candidates.push_back(id);
    return id;
}

void hierarchicalformfunctioncontainer::set(int h, int i, int j, int k, int l, int n, polynomial& poly)
{
    // Preallocate:
    if (mypolyid.size() < h+1)
        mypolyid.resize(h+1);
    if (mypolyid[h].size() < 4)
        mypolyid[h].resize(4);
    if (mypolyid[h][i].size() < j+1)
        mypolyid[h][i].resize(j+1);
    if (mypolyid[h][i][j].size() < k+1)
        mypolyid[h][i][j].resize(k+1);
    if (mypolyid[h][i][j][k].size() < l+1)
        mypolyid[h][i][j][k].resize(l+1);
    if (mypolyid[h][i][j][k][l].size() < n+1)
        mypolyid[h][i][j][k][l].resize(n+1, -1);

    // Bring the polynomial terms over to the factor registry:
    std::vector<term> terms;
    for (const polynomialdetail::polyterm& pt : poly.myterms)
    {
        term nt;
        nt.scale = pt.scale;
        for (const polynomialdetail::polyfactor& pf : pt.factors)
            nt.facids.push_back(registerfactor(pf.coeffs, pf.form.c));
        terms.push_back(nt);
    }

    int& slot = mypolyid[h][i][j][k][l][n];
    if (slot < 0)
    {
        slot = mypolys.size();
        mypolys.push_back(terms);
        mypolyinfo.push_back({h, i, j});
    }
    else
    {
        mypolys[slot] = terms;
        // Invalidate any value cached for this polynomial:
        if (slot < myslicevalues.size())
            myslicevalues[slot] = {};
    }
}

void hierarchicalformfunctioncontainer::evaluate(std::vector<double> evaluationpoints)
{
    if (myevaluationpoints == evaluationpoints)
        return;

    myevaluationpoints = evaluationpoints;

    // Invalidate all evaluation caches:
    myformvalues.clear();
    myfactorvalues.clear();
    myfactordvalues.clear();
    myfactorbytes = 0;
    myslicevalues.clear();
    myslicebytes = 0;
}

const double* hierarchicalformfunctioncontainer::getformvalues(int formid)
{
    if (myformvalues.size() < myforms.size())
        myformvalues.resize(myforms.size());

    std::vector<double>& v = myformvalues[formid];
    if (v.empty())
    {
        int np = myevaluationpoints.size()/3;
        v.resize(np);
        const std::array<double,4>& f = myforms[formid];
        double c0 = f[0], c1 = f[1], c2 = f[2], c3 = f[3];
        const double* pts = myevaluationpoints.data();
        for (int p = 0; p < np; p++)
            v[p] = c0 + c1*pts[3*p+0] + c2*pts[3*p+1] + c3*pts[3*p+2];
    }
    return v.data();
}

const double* hierarchicalformfunctioncontainer::getfactorvalues(int factorid)
{
    if (myfactorvalues.size() < myfactors.size())
        myfactorvalues.resize(myfactors.size());

    std::vector<double>& v = myfactorvalues[factorid];
    if (v.empty())
    {
        int np = myevaluationpoints.size()/3;
        myfactorbytes += np*sizeof(double);

        v.resize(np);
        const double* l = getformvalues(myfactors[factorid].formid);
        const std::vector<double>& cf = myfactors[factorid].coeffs;
        // Horner scheme:
        for (int p = 0; p < np; p++)
            v[p] = cf.back();
        for (int k = (int)cf.size()-2; k >= 0; k--)
        {
            double c = cf[k];
            for (int p = 0; p < np; p++)
                v[p] = v[p]*l[p] + c;
        }
    }
    return v.data();
}

const double* hierarchicalformfunctioncontainer::getfactordvalues(int factorid)
{
    if (myfactordvalues.size() < myfactors.size())
        myfactordvalues.resize(myfactors.size());

    std::vector<double>& v = myfactordvalues[factorid];
    if (v.empty())
    {
        int np = myevaluationpoints.size()/3;
        myfactorbytes += np*sizeof(double);

        v.resize(np);
        const std::vector<double>& cf = myfactors[factorid].coeffs;
        if (cf.size() <= 1)
        {
            for (int p = 0; p < np; p++)
                v[p] = 0.0;
            return v.data();
        }
        const double* l = getformvalues(myfactors[factorid].formid);
        // Horner scheme for the derivative polynomial:
        for (int p = 0; p < np; p++)
            v[p] = cf.back()*(cf.size()-1);
        for (int k = (int)cf.size()-2; k >= 1; k--)
        {
            double c = cf[k]*k;
            for (int p = 0; p < np; p++)
                v[p] = v[p]*l[p] + c;
        }
    }
    return v.data();
}

void hierarchicalformfunctioncontainer::evalpoly(int polyid, int whichderivative, double* out)
{
    int np = myevaluationpoints.size()/3;
    for (int p = 0; p < np; p++)
        out[p] = 0.0;

    for (const term& t : mypolys[polyid])
    {
        int nf = t.facids.size();
        double scale = t.scale;

        if (nf == 0)
        {
            // A constant term only contributes to the no-derivative value:
            if (whichderivative == 0)
            {
                for (int p = 0; p < np; p++)
                    out[p] += scale;
            }
            continue;
        }

        // The factor value cache is bounded: make room for this term's
        // factors before evaluating them (form functions sharing a factor
        // are consecutive, so the cache keeps a high hit rate even with a
        // small budget). Reserving upfront guarantees no cache invalidation
        // happens while the factor pointers below are in use.
        long long needed = (long long)nf*np*sizeof(double)*(whichderivative > 0 ? 2 : 1);
        if (myfactorbytes + needed > myfactorbudget && needed <= myfactorbudget)
        {
            myfactorvalues.clear();
            myfactordvalues.clear();
            myfactorbytes = 0;
        }

        const double* fvbuf[8];
        const double* dvbuf[8];
        double ccbuf[8];
        std::vector<const double*> fvheap, dvheap;
        std::vector<double> ccheap;
        const double** fv = fvbuf;
        const double** dv = dvbuf;
        double* cc = ccbuf;
        if (nf > 8)
        {
            fvheap.resize(nf);
            dvheap.resize(nf);
            ccheap.resize(nf);
            fv = fvheap.data();
            dv = dvheap.data();
            cc = ccheap.data();
        }
        for (int f = 0; f < nf; f++)
        {
            fv[f] = getfactorvalues(t.facids[f]);
            if (whichderivative > 0)
            {
                dv[f] = getfactordvalues(t.facids[f]);
                cc[f] = myforms[myfactors[t.facids[f]].formid][whichderivative];
            }
        }

        if (whichderivative == 0)
        {
            if (nf == 1)
            {
                const double* f0 = fv[0];
                for (int p = 0; p < np; p++)
                    out[p] += scale*f0[p];
            }
            else if (nf == 2)
            {
                const double* f0 = fv[0];
                const double* f1 = fv[1];
                for (int p = 0; p < np; p++)
                    out[p] += scale*f0[p]*f1[p];
            }
            else if (nf == 3)
            {
                const double* f0 = fv[0];
                const double* f1 = fv[1];
                const double* f2 = fv[2];
                for (int p = 0; p < np; p++)
                    out[p] += scale*f0[p]*f1[p]*f2[p];
            }
            else if (nf == 4)
            {
                const double* f0 = fv[0];
                const double* f1 = fv[1];
                const double* f2 = fv[2];
                const double* f3 = fv[3];
                for (int p = 0; p < np; p++)
                    out[p] += scale*f0[p]*f1[p]*f2[p]*f3[p];
            }
            else if (nf == 5)
            {
                const double* f0 = fv[0];
                const double* f1 = fv[1];
                const double* f2 = fv[2];
                const double* f3 = fv[3];
                const double* f4 = fv[4];
                for (int p = 0; p < np; p++)
                    out[p] += scale*f0[p]*f1[p]*f2[p]*f3[p]*f4[p];
            }
            else
            {
                for (int p = 0; p < np; p++)
                {
                    double cur = scale;
                    for (int f = 0; f < nf; f++)
                        cur *= fv[f][p];
                    out[p] += cur;
                }
            }
        }
        else
        {
            if (nf == 1)
            {
                const double* d0 = dv[0];
                double c0 = cc[0];
                for (int p = 0; p < np; p++)
                    out[p] += scale*c0*d0[p];
            }
            else if (nf == 2)
            {
                const double* f0 = fv[0];
                const double* f1 = fv[1];
                const double* d0 = dv[0];
                const double* d1 = dv[1];
                double c0 = cc[0], c1 = cc[1];
                for (int p = 0; p < np; p++)
                    out[p] += scale*(c0*d0[p]*f1[p] + c1*d1[p]*f0[p]);
            }
            else if (nf == 3)
            {
                const double* f0 = fv[0];
                const double* f1 = fv[1];
                const double* f2 = fv[2];
                const double* d0 = dv[0];
                const double* d1 = dv[1];
                const double* d2 = dv[2];
                double c0 = cc[0], c1 = cc[1], c2 = cc[2];
                for (int p = 0; p < np; p++)
                    out[p] += scale*(c0*d0[p]*f1[p]*f2[p] + c1*d1[p]*f0[p]*f2[p] + c2*d2[p]*f0[p]*f1[p]);
            }
            else if (nf == 4)
            {
                const double* f0 = fv[0];
                const double* f1 = fv[1];
                const double* f2 = fv[2];
                const double* f3 = fv[3];
                const double* d0 = dv[0];
                const double* d1 = dv[1];
                const double* d2 = dv[2];
                const double* d3 = dv[3];
                double c0 = cc[0], c1 = cc[1], c2 = cc[2], c3 = cc[3];
                for (int p = 0; p < np; p++)
                    out[p] += scale*(c0*d0[p]*f1[p]*f2[p]*f3[p] + c1*d1[p]*f0[p]*f2[p]*f3[p] + c2*d2[p]*f0[p]*f1[p]*f3[p] + c3*d3[p]*f0[p]*f1[p]*f2[p]);
            }
            else if (nf == 5)
            {
                const double* f0 = fv[0];
                const double* f1 = fv[1];
                const double* f2 = fv[2];
                const double* f3 = fv[3];
                const double* f4 = fv[4];
                const double* d0 = dv[0];
                const double* d1 = dv[1];
                const double* d2 = dv[2];
                const double* d3 = dv[3];
                const double* d4 = dv[4];
                double c0 = cc[0], c1 = cc[1], c2 = cc[2], c3 = cc[3], c4 = cc[4];
                for (int p = 0; p < np; p++)
                    out[p] += scale*(c0*d0[p]*f1[p]*f2[p]*f3[p]*f4[p] + c1*d1[p]*f0[p]*f2[p]*f3[p]*f4[p] + c2*d2[p]*f0[p]*f1[p]*f3[p]*f4[p] + c3*d3[p]*f0[p]*f1[p]*f2[p]*f4[p] + c4*d4[p]*f0[p]*f1[p]*f2[p]*f3[p]);
            }
            else
            {
                // Generic product rule with prefix/suffix products:
                std::vector<double> prebuf(nf+1), sufbuf(nf+1);
                double* pre = prebuf.data();
                double* suf = sufbuf.data();
                for (int p = 0; p < np; p++)
                {
                    pre[0] = 1.0;
                    for (int f = 0; f < nf; f++)
                        pre[f+1] = pre[f]*fv[f][p];
                    suf[nf] = 1.0;
                    for (int f = nf-1; f >= 0; f--)
                        suf[f] = suf[f+1]*fv[f][p];
                    double s = 0.0;
                    for (int f = 0; f < nf; f++)
                        s += cc[f]*dv[f][p]*pre[f]*suf[f+1];
                    out[p] += scale*s;
                }
            }
        }
    }
}

const double* hierarchicalformfunctioncontainer::getslice(int polyid, int whichderivative)
{
    int np = myevaluationpoints.size()/3;

    // Only the polynomials that do not depend on the orientation are cached:
    std::array<int,3>& info = mypolyinfo[polyid];
    bool cacheable = (mypolyid[info[0]][info[1]][info[2]].size() == 1);

    if (cacheable)
    {
        if (myslicevalues.size() < mypolys.size())
            myslicevalues.resize(mypolys.size());

        std::vector<double>& s = myslicevalues[polyid][whichderivative];
        if (s.size() == (size_t)np)
            return s.data();

        // Keep the cache within a bounded memory budget:
        if (myslicebytes + np*sizeof(double) <= myslicebudget)
        {
            s.resize(np);
            evalpoly(polyid, whichderivative, s.data());
            myslicebytes += np*sizeof(double);
            return s.data();
        }
    }

    myscratch.resize(np);
    evalpoly(polyid, whichderivative, myscratch.data());
    return myscratch.data();
}

densemat hierarchicalformfunctioncontainer::tomatrix(int totalorientation, int order, int whichderivative, int component)
{
    std::vector<int> edgesorientations = orientation::getedgesorientationsfromtotalorientation(totalorientation, myelementtypenumber);
    std::vector<int> facesorientations = orientation::getfacesorientationsfromtotalorientation(totalorientation, myelementtypenumber);

    // Use an iterator to iterate through all form functions in the right order.
    hierarchicalformfunctioniterator myiterator(myformfunctiontypename, myelementtypenumber, order);

    // Create the numformfunc x numevalpoints dense matrix to output:
    int np = myevaluationpoints.size()/3;
    densemat valmat(myiterator.count(), np);
    double* valmatvalues = valmat.getvalues();

    for (int ff = 0; ff < myiterator.count(); ff++)
    {
        int h = myiterator.getformfunctionorder();
        int i = myiterator.getdimension();
        int j = myiterator.getnodeedgefacevolumeindex();
        int l = myiterator.getformfunctionindexincurrentorderinnodeedgefacevolume();

        // Get the orientation of the current node/edge/face/volume.
        // Orientation is non zero only for edges and faces.
        int orientation = 0;
        if (mypolyid[h][i][j].size() > 1) // e.g. not for h1d
        {
            if (i == 1)
                orientation = edgesorientations[j];
            if (i == 2)
                orientation = facesorientations[j];
        }

        int polyid = mypolyid[h][i][j][orientation][l][component];
        if (polyid < 0)
        {
            logs log;
            log.msg() << "Error in 'hierarchicalformfunctioncontainer' object: form function not defined for the requested (order, dim, index, orientation, number, component)" << std::endl;
            log.error();
        }
        const double* slice = getslice(polyid, whichderivative);
        double* row = valmatvalues + (long long)ff*np;
        for (int p = 0; p < np; p++)
            row[p] = slice[p];

        myiterator.next();
    }

    return valmat;
}

densemat hierarchicalformfunctioncontainer::tomatrix(int h, int i, int j, int k, int l, int m, int n)
{
    int polyid = mypolyid[h][i][j][k][l][n];
    if (polyid < 0)
    {
        logs log;
        log.msg() << "Error in 'hierarchicalformfunctioncontainer' object: form function not defined for the requested (order, dim, index, orientation, number, component)" << std::endl;
        log.error();
    }
    const double* slice = getslice(polyid, m);
    int np = myevaluationpoints.size()/3;
    return densemat(1, np, std::vector<double>(slice, slice+np));
}

void hierarchicalformfunctioncontainer::print(bool printallderivatives)
{
    std::cout.precision(17);
    for (int h = 0; h < mypolyid.size(); h++)
    {
        for (int i = 0; i < mypolyid[h].size(); i++)
        {
            for (int j = 0; j < mypolyid[h][i].size(); j++)
            {
                for (int k = 0; k < mypolyid[h][i][j].size(); k++)
                {
                    for (int l = 0; l < mypolyid[h][i][j][k].size(); l++)
                    {
                        for (int m = 0; m < 4; m++)
                        {
                            if (not(printallderivatives) && m > 0)
                                continue;

                            for (int n = 0; n < mypolyid[h][i][j][k][l].size(); n++)
                            {
                                int polyid = mypolyid[h][i][j][k][l][n];
                                if (polyid < 0)
                                    continue;

                                const double* slice = getslice(polyid, m);
                                std::cout << "order " << h << "; dim " << i << "; sub elem index " << j << "; orientation " << k << "; number " << l << "; derivative " << m << "; comp " << n << ": ";
                                for (int o = 0; o < myevaluationpoints.size()/3; o++)
                                    std::cout << slice[o] << " ";
                                std::cout << std::endl;
                            }
                        }
                    }
                }
            }
        }
    }
}
