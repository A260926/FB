// sparselizard - Copyright (C) see copyright file.
//
// See the LICENSE file for license information. Please report all
// bugs and problems to <alexandre.halbach at gmail.com>.


#ifndef HIERARCHICALFORMFUNCTIONCONTAINER_H
#define HIERARCHICALFORMFUNCTIONCONTAINER_H

#include <iostream>
#include <vector>
#include <string>
#include <array>
#include <unordered_map>
#include "densemat.h"
#include "polynomial.h"
#include "orientation.h"

class hierarchicalformfunctioncontainer
{

    private:

        std::string myformfunctiontypename;
        int myelementtypenumber;

        std::vector<double> myevaluationpoints = {};

        // The form function polynomials are stored in a factored
        // representation: each polynomial is a sum of terms and each term is
        // a scalar times a product of factors taken from the registry below.
        // A factor is a univariate polynomial ('coeffs[i]' is the coefficient
        // of x^i) evaluated at the linear form
        // c0 + c1*ki + c2*eta + c3*phi with id 'formid'.
        struct factor
        {
            std::vector<double> coeffs;
            int formid;
        };
        struct term
        {
            double scale;
            std::vector<int> facids;
        };

        // Unique linear forms (c0, c1, c2, c3) and factors, referred to by id:
        std::vector<std::array<double,4>> myforms;
        std::vector<factor> myfactors;
        std::unordered_map<uint64_t, std::vector<int>> myformhash;
        std::unordered_map<uint64_t, std::vector<int>> myfactorhash;

        // All form function polynomials in a flat list:
        std::vector<std::vector<term>> mypolys;
        // The (h,i,j) multi-index of each polynomial above:
        std::vector<std::array<int,3>> mypolyinfo;
        // 'mypolyid[h][i][j][k][l][n]' gives the index in 'mypolys' of the form function
        //
        // - specific to order h (i.e. order 0 is at index 0)
        // - associated to nodes if i is 0, edges if 1, faces if 2 and volume if 3
        // - for node, edge, face or volume number j
        // - for orientation k
        // - number l
        // - at component n (0 for x, 1 for y and 2 for z)
        //
        // or -1 where the form function is not defined:
        std::vector<std::vector<std::vector<std::vector<std::vector<std::vector<int>>>>>> mypolyid = {};

        // Evaluation caches, all cleared when the evaluation points change:
        std::vector<std::vector<double>> myformvalues;   // [formid] -> linear form values at the points
        std::vector<std::vector<double>> myfactorvalues; // [factorid] -> P(L) values at the points
        std::vector<std::vector<double>> myfactordvalues;// [factorid] -> P'(L) values at the points
        // The factor value caches are bounded to 'myfactorbudget' bytes:
        long long myfactorbytes = 0;
        long long myfactorbudget = 2*1024*1024;
        // Values of the orientation independent polynomials (cached to reuse
        // them across 'tomatrix' calls with different total orientations).
        // The cache is bounded to 'myslicebudget' bytes:
        std::vector<std::array<std::vector<double>,4>> myslicevalues; // [polyid][whichderivative]
        long long myslicebytes = 0;
        long long myslicebudget = 4*1024*1024;
        std::vector<double> myscratch;

        int registerform(const double* form);
        int registerfactor(const std::vector<double>& coeffs, const double* form);

        const double* getformvalues(int formid);
        const double* getfactorvalues(int factorid);
        const double* getfactordvalues(int factorid);

        // Evaluate polynomial 'polyid' (or its 'whichderivative' derivative
        // for 1/2/3 = dki/deta/dphi) at 'myevaluationpoints':
        void evalpoly(int polyid, int whichderivative, double* out);
        // Get the values above, computing them on the fly when required:
        const double* getslice(int polyid, int whichderivative);

    public:

        hierarchicalformfunctioncontainer(void) {};
        hierarchicalformfunctioncontainer(std::string formfunctiontypename, int elementtypenumber);

        // Know the highest order available in the container.
        int gethighestorder(void) { return mypolyid.size()-1; };

        // 'set' adds the form function polynomial to the container.
        // All int arguments are as detailed for 'mypolyid' above.
        // This function automatically preallocates the containers.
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
