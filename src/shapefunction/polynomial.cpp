#include "polynomial.h"
#include <algorithm>
#include <map>

using namespace polynomialdetail;

namespace
{
    ////////// Helpers on univariate polynomials (coeffs[i] = coefficient of x^i):

    bool uniiszero(const std::vector<double>& a)
    {
        for (double c : a)
        {
            if (c != 0.0)
                return false;
        }
        return true;
    }

    // Trim trailing zero coefficients (keeps at least one coefficient):
    void unitrim(std::vector<double>& a)
    {
        while (a.size() > 1 && a.back() == 0.0)
            a.pop_back();
    }

    std::vector<double> uniadd(const std::vector<double>& a, const std::vector<double>& b)
    {
        std::vector<double> out = a;
        if (out.size() < b.size())
            out.resize(b.size(), 0.0);
        for (size_t i = 0; i < b.size(); i++)
            out[i] += b[i];
        unitrim(out);
        return out;
    }

    std::vector<double> unimul(const std::vector<double>& a, const std::vector<double>& b)
    {
        std::vector<double> out(a.size()+b.size()-1, 0.0);
        for (size_t i = 0; i < a.size(); i++)
        {
            if (a[i] == 0.0)
                continue;
            for (size_t j = 0; j < b.size(); j++)
                out[i+j] += a[i]*b[j];
        }
        unitrim(out);
        return out;
    }

    std::vector<double> uniscale(const std::vector<double>& a, double s)
    {
        std::vector<double> out = a;
        for (size_t i = 0; i < out.size(); i++)
            out[i] *= s;
        return out;
    }

    std::vector<double> uniderivative(const std::vector<double>& a)
    {
        if (a.size() <= 1)
            return std::vector<double>(1, 0.0);
        std::vector<double> out(a.size()-1);
        for (size_t i = 1; i < a.size(); i++)
            out[i-1] = a[i]*i;
        unitrim(out);
        return out;
    }

    ////////// Helpers on linear forms (c[0] + c[1]*ki + c[2]*eta + c[3]*phi):

    bool formequal(const linform& a, const linform& b)
    {
        return a.c[0] == b.c[0] && a.c[1] == b.c[1] && a.c[2] == b.c[2] && a.c[3] == b.c[3];
    }

    bool formless(const linform& a, const linform& b)
    {
        for (int i = 0; i < 4; i++)
        {
            if (a.c[i] != b.c[i])
                return a.c[i] < b.c[i];
        }
        return false;
    }

    ////////// Helpers on factors:

    bool factorless(const polyfactor& a, const polyfactor& b)
    {
        if (formless(a.form, b.form))
            return true;
        if (formless(b.form, a.form))
            return false;
        return a.coeffs < b.coeffs;
    }

    // The signature of a term is its ordered list of factor forms:
    bool termsignatureless(const polyterm& a, const polyterm& b)
    {
        if (a.factors.size() != b.factors.size())
            return a.factors.size() < b.factors.size();
        for (size_t i = 0; i < a.factors.size(); i++)
        {
            if (formless(a.factors[i].form, b.factors[i].form))
                return true;
            if (formless(b.factors[i].form, a.factors[i].form))
                return false;
        }
        return false;
    }

    bool termsignatureequal(const polyterm& a, const polyterm& b)
    {
        if (a.factors.size() != b.factors.size())
            return false;
        for (size_t i = 0; i < a.factors.size(); i++)
        {
            if (!formequal(a.factors[i].form, b.factors[i].form))
                return false;
        }
        return true;
    }
}


void polynomial::normalize(void)
{
    ////////// Per-term cleanup: drop zero terms, fold constant factors into
    ////////// the scale, merge same-form factors and sort factors by form:
    std::vector<polyterm> cleaned;
    for (polyterm& t : myterms)
    {
        // Merge same-form factors:
        std::sort(t.factors.begin(), t.factors.end(), factorless);
        std::vector<polyfactor> merged;
        for (polyfactor& f : t.factors)
        {
            if (uniiszero(f.coeffs))
            {
                // A zero factor makes the whole term zero:
                t.scale = 0.0;
                break;
            }
            if (!merged.empty() && formequal(merged.back().form, f.form))
                merged.back().coeffs = unimul(merged.back().coeffs, f.coeffs);
            else
                merged.push_back(f);
        }
        if (t.scale == 0.0)
            continue;

        // Fold constant factors into the scale:
        t.factors.clear();
        for (polyfactor& f : merged)
        {
            if (f.coeffs.size() == 1)
                t.scale *= f.coeffs[0];
            else
                t.factors.push_back(f);
        }
        if (t.scale == 0.0)
            continue;
        cleaned.push_back(t);
    }
    myterms.swap(cleaned);

    ////////// Merge terms sharing the same factor forms when their univariate
    ////////// parts differ in at most one position:
    std::sort(myterms.begin(), myterms.end(), termsignatureless);

    std::vector<polyterm> mergedterms;
    size_t pos = 0;
    while (pos < myterms.size())
    {
        // Group of terms with identical signature:
        size_t end = pos+1;
        while (end < myterms.size() && termsignatureequal(myterms[pos], myterms[end]))
            end++;

        // Greedy pairwise merging inside the group:
        std::vector<polyterm> group(myterms.begin()+pos, myterms.begin()+end);
        bool didmerge = true;
        while (didmerge)
        {
            didmerge = false;
            for (size_t a = 0; a < group.size() && !didmerge; a++)
            {
                for (size_t b = a+1; b < group.size() && !didmerge; b++)
                {
                    // Count positions at which the univariates differ:
                    int ndiff = 0, diffpos = -1;
                    for (size_t f = 0; f < group[a].factors.size(); f++)
                    {
                        if (group[a].factors[f].coeffs != group[b].factors[f].coeffs)
                        {
                            ndiff++;
                            diffpos = f;
                        }
                    }
                    if (ndiff > 1)
                        continue;

                    polyterm merged;
                    merged.factors = group[a].factors;
                    if (ndiff == 0)
                    {
                        merged.scale = group[a].scale + group[b].scale;
                    }
                    else
                    {
                        merged.scale = 1.0;
                        std::vector<double> pa = uniscale(group[a].factors[diffpos].coeffs, group[a].scale);
                        std::vector<double> pb = uniscale(group[b].factors[diffpos].coeffs, group[b].scale);
                        merged.factors[diffpos].coeffs = uniadd(pa, pb);
                    }
                    group[a] = merged;
                    group.erase(group.begin()+b);
                    didmerge = true;
                }
            }
        }
        for (polyterm& t : group)
            mergedterms.push_back(t);
        pos = end;
    }
    myterms.swap(mergedterms);

    ////////// Fold constant terms (no factor) into a single-factor term if any:
    double constval = 0.0;
    bool hasconst = false;
    cleaned.clear();
    for (polyterm& t : myterms)
    {
        if (t.factors.empty())
        {
            constval += t.scale;
            hasconst = true;
        }
        else
            cleaned.push_back(t);
    }
    if (hasconst && constval != 0.0)
    {
        // Absorb the constant into the first single-factor term (its form is irrelevant):
        bool absorbed = false;
        for (polyterm& t : cleaned)
        {
            if (t.factors.size() == 1)
            {
                t.factors[0].coeffs = uniadd(t.factors[0].coeffs, std::vector<double>(1, constval/t.scale));
                absorbed = true;
                break;
            }
        }
        if (!absorbed)
            cleaned.push_back(polyterm{constval, {}});
    }
    myterms.swap(cleaned);

    ////////// Gather all linear terms into a single linear-form term:
    linform ltot;
    ltot.c[0] = 0.0; ltot.c[1] = 0.0; ltot.c[2] = 0.0; ltot.c[3] = 0.0;
    int numlinear = 0;
    for (polyterm& t : myterms)
    {
        if (t.factors.empty() || (t.factors.size() == 1 && t.factors[0].coeffs.size() <= 2))
            numlinear++;
    }
    if (numlinear >= 2)
    {
        cleaned.clear();
        for (polyterm& t : myterms)
        {
            if (t.factors.empty())
            {
                ltot.c[0] += t.scale;
            }
            else if (t.factors.size() == 1 && t.factors[0].coeffs.size() <= 2)
            {
                double p0 = t.factors[0].coeffs[0];
                double p1 = (t.factors[0].coeffs.size() > 1) ? t.factors[0].coeffs[1] : 0.0;
                ltot.c[0] += t.scale*(p0 + p1*t.factors[0].form.c[0]);
                ltot.c[1] += t.scale*p1*t.factors[0].form.c[1];
                ltot.c[2] += t.scale*p1*t.factors[0].form.c[2];
                ltot.c[3] += t.scale*p1*t.factors[0].form.c[3];
            }
            else
                cleaned.push_back(t);
        }
        if (ltot.c[1] == 0.0 && ltot.c[2] == 0.0 && ltot.c[3] == 0.0)
        {
            if (ltot.c[0] != 0.0)
                cleaned.push_back(polyterm{ltot.c[0], {}});
        }
        else
        {
            polyterm lin;
            lin.scale = 1.0;
            polyfactor f;
            f.coeffs = {0.0, 1.0};
            f.form = ltot;
            lin.factors.push_back(f);
            cleaned.push_back(lin);
        }
        myterms.swap(cleaned);
    }
}

void polynomial::expand(std::vector<std::vector<std::vector<double>>>& out) const
{
    out = {};

    // Monomial map of a linear form raised to a power, built iteratively.
    // Monomials are keyed by (kiorder, etaorder, phiorder):
    typedef std::map<std::tuple<int,int,int>, double> monomap;

    // First get the maximal degree of the polynomial in each variable:
    int maxki = 0, maxeta = 0, maxphi = 0;
    for (const polyterm& t : myterms)
    {
        int dk = 0, de = 0, dp = 0;
        for (const polyfactor& f : t.factors)
        {
            int deg = f.coeffs.size()-1;
            if (f.form.c[1] != 0.0) dk += deg;
            if (f.form.c[2] != 0.0) de += deg;
            if (f.form.c[3] != 0.0) dp += deg;
        }
        if (dk > maxki) maxki = dk;
        if (de > maxeta) maxeta = de;
        if (dp > maxphi) maxphi = dp;
    }

    monomap acc;
    for (const polyterm& t : myterms)
    {
        monomap cur;
        cur[std::make_tuple(0,0,0)] = t.scale;
        for (const polyfactor& f : t.factors)
        {
            // Expand P(L) = sum_d coeffs[d] * L^d into a monomial map:
            monomap lmap;
            if (f.form.c[0] != 0.0) lmap[std::make_tuple(0,0,0)] = f.form.c[0];
            if (f.form.c[1] != 0.0) lmap[std::make_tuple(1,0,0)] = f.form.c[1];
            if (f.form.c[2] != 0.0) lmap[std::make_tuple(0,1,0)] = f.form.c[2];
            if (f.form.c[3] != 0.0) lmap[std::make_tuple(0,0,1)] = f.form.c[3];

            monomap pexp;
            monomap lpower;
            lpower[std::make_tuple(0,0,0)] = 1.0;
            for (size_t d = 0; d < f.coeffs.size(); d++)
            {
                if (f.coeffs[d] != 0.0)
                {
                    for (const auto& m : lpower)
                        pexp[m.first] += f.coeffs[d]*m.second;
                }
                // Next power of L:
                monomap next;
                for (const auto& m : lpower)
                    for (const auto& lm : lmap)
                        next[std::make_tuple(std::get<0>(m.first)+std::get<0>(lm.first),
                                             std::get<1>(m.first)+std::get<1>(lm.first),
                                             std::get<2>(m.first)+std::get<2>(lm.first))] += m.second*lm.second;
                lpower.swap(next);
            }

            // Multiply the current monomial map by the factor expansion:
            monomap product;
            for (const auto& m : cur)
                for (const auto& fm : pexp)
                    product[std::make_tuple(std::get<0>(m.first)+std::get<0>(fm.first),
                                            std::get<1>(m.first)+std::get<1>(fm.first),
                                            std::get<2>(m.first)+std::get<2>(fm.first))] += m.second*fm.second;
            cur.swap(product);
        }
        for (const auto& m : cur)
            acc[m.first] += m.second;
    }

    out.resize(maxki+1);
    for (int a = 0; a <= maxki; a++)
    {
        out[a].resize(maxeta+1);
        for (int b = 0; b <= maxeta; b++)
            out[a][b].resize(maxphi+1, 0.0);
    }
    for (const auto& m : acc)
        out[std::get<0>(m.first)][std::get<1>(m.first)][std::get<2>(m.first)] = m.second;
}

void polynomial::set(const std::vector<std::vector<std::vector<double>>>& coefficients)
{
    myterms.clear();

    const linform ki = {{0.0, 1.0, 0.0, 0.0}};
    const linform eta = {{0.0, 0.0, 1.0, 0.0}};
    const linform phi = {{0.0, 0.0, 0.0, 1.0}};

    for (size_t a = 0; a < coefficients.size(); a++)
    {
        for (size_t b = 0; b < coefficients[a].size(); b++)
        {
            for (size_t c = 0; c < coefficients[a][b].size(); c++)
            {
                double coef = coefficients[a][b][c];
                if (coef == 0.0)
                    continue;

                polyterm t;
                t.scale = coef;
                if (a > 0)
                {
                    polyfactor f;
                    f.coeffs = std::vector<double>(a+1, 0.0);
                    f.coeffs[a] = 1.0;
                    f.form = ki;
                    t.factors.push_back(f);
                }
                if (b > 0)
                {
                    polyfactor f;
                    f.coeffs = std::vector<double>(b+1, 0.0);
                    f.coeffs[b] = 1.0;
                    f.form = eta;
                    t.factors.push_back(f);
                }
                if (c > 0)
                {
                    polyfactor f;
                    f.coeffs = std::vector<double>(c+1, 0.0);
                    f.coeffs[c] = 1.0;
                    f.form = phi;
                    t.factors.push_back(f);
                }
                myterms.push_back(t);
            }
        }
    }
    normalize();
}

std::vector<std::vector<std::vector<double>>> polynomial::get(void)
{
    std::vector<std::vector<std::vector<double>>> out;
    expand(out);
    return out;
}

void polynomial::print(void)
{
    std::vector<std::vector<std::vector<double>>> mycoefficients;
    expand(mycoefficients);

    for (int kiorder = 0; kiorder < mycoefficients.size(); kiorder++)
    {
        for (int etaorder = 0; etaorder < mycoefficients[kiorder].size(); etaorder++)
        {
            for (int phiorder = 0; phiorder < mycoefficients[kiorder][etaorder].size(); phiorder++)
            {
                double currentcoef = mycoefficients[kiorder][etaorder][phiorder];
                // Skip 0 coefficients:
                if (currentcoef != 0)
                {
                    // Print the coefficient:
                    if (currentcoef > 0)
                        std::cout << '+' << currentcoef;
                    else
                        std::cout << currentcoef;

                    // Print the ki, eta, phi product:
                    if (kiorder != 0)
                    {
                        if (kiorder == 1)
                            std::cout << "*ki";
                        else
                            std::cout << "*ki^" << kiorder;
                    }
                    if (etaorder != 0)
                    {
                        if (etaorder == 1)
                            std::cout << "*eta";
                        else
                            std::cout << "*eta^" << etaorder;
                    }
                    if (phiorder != 0)
                    {
                        if (phiorder == 1)
                            std::cout << "*phi";
                        else
                            std::cout << "*phi^" << phiorder;
                    }
                }
            }
        }
    }
    std::cout << std::endl;
}

std::vector<double> polynomial::evalat(const std::vector<double>& evaluationpoints, int whichderivative)
{
    if (whichderivative >= 1 && whichderivative <= 3)
        return derivative(whichderivative-1).evalat(evaluationpoints, 0);

    int numberofevaluationpoints = evaluationpoints.size()/3;
    std::vector<double> val(numberofevaluationpoints, 0.0);

    for (int i = 0; i < numberofevaluationpoints; i++)
    {
        // Current ki, eta and phi values:
        double ki = evaluationpoints[3*i+0];
        double eta = evaluationpoints[3*i+1];
        double phi = evaluationpoints[3*i+2];

        for (const polyterm& t : myterms)
        {
            double cur = t.scale;
            for (const polyfactor& f : t.factors)
            {
                double l = f.form.c[0] + f.form.c[1]*ki + f.form.c[2]*eta + f.form.c[3]*phi;
                // Horner scheme for the univariate polynomial:
                double pv = f.coeffs.back();
                for (int k = (int)f.coeffs.size()-2; k >= 0; k--)
                    pv = pv*l + f.coeffs[k];
                cur *= pv;
            }
            val[i] += cur;
        }
    }
    return val;
}

polynomial polynomial::operator*(polynomial tomultiply)
{
    polynomial output;

    for (const polyterm& t1 : myterms)
    {
        for (const polyterm& t2 : tomultiply.myterms)
        {
            polyterm t;
            t.scale = t1.scale*t2.scale;
            t.factors = t1.factors;
            t.factors.insert(t.factors.end(), t2.factors.begin(), t2.factors.end());
            output.myterms.push_back(t);
        }
    }
    output.normalize();
    return output;
}

polynomial polynomial::operator+(polynomial toadd)
{
    polynomial output = *this;
    output.myterms.insert(output.myterms.end(), toadd.myterms.begin(), toadd.myterms.end());
    output.normalize();
    return output;
}

polynomial polynomial::operator-(polynomial tosubtract)
{
    polynomial output = *this;
    for (polyterm t : tosubtract.myterms)
    {
        t.scale = -t.scale;
        output.myterms.push_back(t);
    }
    output.normalize();
    return output;
}

polynomial polynomial::operator+()
{
    return *this;
}

polynomial polynomial::operator-()
{
    polynomial output = *this;
    for (polyterm& t : output.myterms)
        t.scale = -t.scale;
    return output;
}

polynomial polynomial::operator*(double val)
{
    if (val == 0.0)
        return polynomial();

    polynomial output = *this;
    for (polyterm& t : output.myterms)
        t.scale *= val;
    return output;
}

polynomial polynomial::operator+(double val)
{
    polynomial output = *this;
    if (val != 0.0)
        output.myterms.push_back(polyterm{val, {}});
    output.normalize();
    return output;
}

polynomial polynomial::operator-(double val)
{
    polynomial output = *this;
    if (val != 0.0)
        output.myterms.push_back(polyterm{-val, {}});
    output.normalize();
    return output;
}

void polynomial::dki(void)
{
    *this = derivative(0);
}

void polynomial::deta(void)
{
    *this = derivative(1);
}

void polynomial::dphi(void)
{
    *this = derivative(2);
}

polynomial polynomial::derivative(int whichderivative)
{
    if (whichderivative < 0 || whichderivative > 2)
        throw std::runtime_error("");

    polynomial output;

    for (const polyterm& t : myterms)
    {
        for (size_t f = 0; f < t.factors.size(); f++)
        {
            double fc = t.factors[f].form.c[whichderivative+1];
            if (fc == 0.0 || t.factors[f].coeffs.size() <= 1)
                continue;

            polyterm dt = t;
            dt.factors[f].coeffs = uniscale(uniderivative(t.factors[f].coeffs), fc);
            output.myterms.push_back(dt);
        }
    }
    output.normalize();
    return output;
}



polynomial operator*(double val, polynomial poly) {return poly*val;}
polynomial operator+(double val, polynomial poly) {return poly+val;}
polynomial operator-(double val, polynomial poly) {return -poly+val;}
