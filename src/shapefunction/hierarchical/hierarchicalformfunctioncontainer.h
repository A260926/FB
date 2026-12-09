// sparselizard - Copyright (C) see copyright file.
//
// See the LICENSE file for license information. Please report all
// bugs and problems to <alexandre.halbach at gmail.com>.


#ifndef HIERARCHICALFORMFUNCTIONCONTAINER_H
#define HIERARCHICALFORMFUNCTIONCONTAINER_H

#include <iostream>
#include <array>
#include <vector>
#include <string>
#include <unordered_map>
#include <memory>
#include "densemat.h"
#include "polynomial.h"
#include "orientation.h"

class hierarchicalformfunctioncontainer
{

    private:

        std::string myformfunctiontypename;
        int myelementtypenumber = -1;

        std::vector<double> myevaluationpoints = {};
        int numevaluationpoints = 0;

        // Contiguous per-coordinate copies of the evaluation points, so the
        // Horner kernels stream through memory with unit stride (vectorisable).
        std::vector<double> coordki = {}, coordeta = {}, coordphi = {};

        // A polynomial stored as one contiguous coefficient block.
        // coefficient of ki^a*eta^b*phi^g is at coeff[((a*numeta)+b)*numphi+g].
        // When the coefficient tensor is rank one (the tensor-product bases of
        // the line/quadrangle/hexahedron: products of univariate polynomials)
        // it is instead stored as three interned factor ids and evaluated in
        // O(A+B+G) work, every distinct factor being evaluated once per point
        // set even across leaves and orientations.
        struct flatpoly
        {
            int numki = 0, numeta = 0, numphi = 0;
            std::vector<double> coeff = {};
            bool separable = false;
            int factorid[3] = {-1, -1, -1}; // ki, eta, phi axes
        };

        // One entry of the (order h, dimension i, sub-element j, orientation k,
        // number l) tree, holding one polynomial per component n.
        struct leaf
        {
            int h, i, j, k, l;
            std::vector<flatpoly> components = {};
        };

        std::vector<leaf> leaves = {};
        // Index skeleton: leafindex[h][i][j][k][l] gives the leaf id, or -1.
        std::vector<std::vector<std::vector<std::vector<std::vector<int>>>>> leafindex = {};
        int highestorder = -1;

        // Interned univariate factors, one pool per reference-coordinate axis.
        struct vectorhash
        {
            std::size_t operator()(const std::vector<double>& v) const;
        };
        std::unordered_map<std::vector<double>, int, vectorhash> factormap[3] = {};
        std::vector<std::vector<double>> factorcoeff[3] = {};
        int internfactor(int axis, const std::vector<double>& factor);

        // Flat per-point-set evaluated factors. Row id of length numpoints
        // lives at offset id*npoints; filled lazily the first time it is used.
        std::vector<double> factorval[3] = {};
        std::vector<double> factorder[3] = {};
        std::vector<char> factorvaldone[3] = {};
        std::vector<char> factorderdone[3] = {};
        const double* factorcoord[3] = {nullptr, nullptr, nullptr};
        const double* factorvalue(int axis, int id, int np);
        void factorvalder(int axis, int id, int np, const double*& val, const double*& der);

        // Cached tomatrix(totalorientation, order) row layouts: one leaf id per row.
        struct rowlayout
        {
            std::vector<int> rowleafid = {};
        };
        std::unordered_map<long long, std::shared_ptr<rowlayout>> layoutcache = {};

        // Reusable scratch space for the dense Horner kernel, grown on demand.
        std::array<std::vector<double>, 9> scratch = {};

        int getleafid(int h, int i, int j, int k, int l);
        std::shared_ptr<rowlayout> getrowlayout(int totalorientation, int order);

        // Write one leaf component row (the requested derivative) directly to
        // dst[0..np). Interned factors make any shared Horner work happen once.
        void writerow(const flatpoly& fp, int derivative, int np, double* dst);

        // If the coefficient tensor is rank one, intern its three univariate
        // factors and drop the dense block. Returns false otherwise.
        bool tryseparate(flatpoly& fp);
        // Grow all scratch arrays to hold at least 'np' doubles.
        void ensurescratch(int np);

        // Dense-block (non separable) evaluation, results in reusable scratch.
        void densevalues(const flatpoly& fp, int np, double* out);
        void denseallderivatives(const flatpoly& fp, int np,
                                 double*& valout, double*& dkiout, double*& detaout, double*& dphiout);

    public:

        hierarchicalformfunctioncontainer(void) {};
        hierarchicalformfunctioncontainer(std::string formfunctiontypename, int elementtypenumber);

        // Know the highest order available in the container.
        int gethighestorder(void) { return highestorder; };

        // 'set' adds the form function polynomial to the container.
        // All other int arguments are the same as in the original nested layout:
        // h order, i node/edge/face/volume dimension, j sub-element index,
        // k orientation, l number, n component.
        void set(int h, int i, int j, int k, int l, int n, polynomial& poly);

        // Evaluate all form function polynomials at the evaluation points provided:
        void evaluate(std::vector<double> evaluationpoints);

        // 'tomatrix' puts all form function values corresponding to the
        // input arguments into a 'densemat' object. The columns of the
        // dense matrix correspond to the evaluation points while the rows
        // correspond to all form functions. The form functions are ordered
        // in the way defined in 'hierarchicalformfunctioniterator'.
        densemat tomatrix(int totalorientation, int order, int whichderivative, int component);
        densemat tomatrix(int h, int i, int j, int k, int l, int m, int n);

        // Print all form function values for debug.
        void print(bool printallderivatives);

};

#endif
