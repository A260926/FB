// sparselizard - Copyright (C) see copyright file.
//
// See the LICENSE file for license information. Please report all
// bugs and problems to <alexandre.halbach at gmail.com>.


#ifndef HIERARCHICALFORMFUNCTIONCONTAINER_H
#define HIERARCHICALFORMFUNCTIONCONTAINER_H

#include <iostream>
#include <vector>
#include <string>
#include <list>
#include <unordered_map>
#include <unordered_set>
#include <cstdint>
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

        // A polynomial is flattened to a list of nonzero monomials
        // coefficient * ki^e0 * eta^e1 * phi^e2.
        // Everything describing one form function at a given order, on a
        // given node/edge/face/volume, orientation and form function number.
        // The 'components' vector holds one polynomial (list of monomials)
        // per component. Before finalize() the monomials store raw exponents;
        // after finalize() they index the global monomial table.
        struct compolynomial
        {
            std::vector<double> coefficients = {};
            std::vector<uint32_t> exponents = {}; // raw exponent triples
            std::vector<int> monoids = {};        // global monomial ids (after finalize)
            // For each derivative axis (0 ki, 1 eta, 2 phi) the list of
            // (shifted monomial id, coefficient*exponent) pairs. Built in finalize.
            struct derivterm { int monoid; double coefficient; };
            std::vector<derivterm> derivterms[3] = {};
        };

        struct entry
        {
            int h, i, j, k, l;
            std::vector<compolynomial> components = {};
            // True when this entry is the only stored orientation of its
            // (order, dim, index, number): its values are identical for
            // every total orientation and can be cached across tomatrix calls.
            bool orientationindependent = true;
        };

        std::vector<entry> entries = {};
        // Key (h,i,j,k,l) -> index in 'entries'.
        std::unordered_map<uint64_t, int> entryindex = {};

        int highestorder = -1;
        bool finalized = false;

        static uint64_t entrykey(int h, int i, int j, int k, int l);
        static uint32_t packexp(int e0, int e1, int e2);
        static void unpackexp(uint32_t e, int& e0, int& e1, int& e2);
        int getorcreateentry(int h, int i, int j, int k, int l);

        // Global monomial table: every distinct exponent triple used by any
        // stored polynomial (together with the one-axis shifts required by
        // the derivatives) appears exactly once.
        std::vector<uint32_t> globaltriples = {};
        std::unordered_map<uint32_t, int> tripleindex = {};
        // shiftedid[3*mid+d] gives the id of the triple after taking one
        // derivative along axis d (or -1 when the corresponding exponent is 0).
        std::vector<int> shiftedid = {};
        int numcomponents = 0;

        void finalize(void);

        // Per-axis power tables at the current evaluation points:
        // ki^a at point p is in kipowers[a*numevaluationpoints+p].
        std::vector<double> kipowers = {}, etapowers = {}, phipowers = {};

        // monovalues[mid*numevaluationpoints+p] = ki^e0*eta^e1*phi^e2 at p.
        std::vector<double> monovalues = {};
        void buildmonomialvalues(void);

        // Cache of orientation-independent rows, shared by every total
        // orientation at the current evaluation points. Keyed by
        // (entry id, derivative, component). A row is only materialised in
        // the cache once it has been requested a second time, so a run with a
        // single orientation keeps the cache (and its footprint) empty.
        struct cachedrow { uint64_t key; std::vector<double> values; };
        static const long long int rowcachebytebudget = 2097152LL; // 2 MiB
        long long int rowcachebytes = 0;
        std::list<cachedrow> rowcache = {};
        std::unordered_map<uint64_t, std::list<cachedrow>::iterator> rowcacheindex = {};
        std::unordered_set<uint64_t> rowsseenonce = {};
        void clearrowcache(void);
        static uint64_t rowblockkey(int entryid, int whichderivative, int component);
        // Fill one output row, using the shared cache when worthwhile.
        void fillrow(int entryid, int component, int whichderivative, double* output);

        // Add all form function values of one entry (one row) into 'output'
        // (length numevaluationpoints), with derivative 'whichderivative'.
        void accumulaterow(int entryid, int component, int whichderivative, double* output);

        // Cached row plans of tomatrix(totor, order, ...): for every form
        // function in iterator order the entry index it maps to.
        std::unordered_map<uint64_t, std::vector<int>> rowplans = {};
        const std::vector<int>& getrowplan(int totalorientation, int order);

    public:

        hierarchicalformfunctioncontainer(void) {};
        hierarchicalformfunctioncontainer(std::string formfunctiontypename, int elementtypenumber);

        // Know the highest order available in the container.
        int gethighestorder(void) { return highestorder; };

        // 'set' adds the form function polynomial to the container.
        // All other int arguments are the same as detailed in the legacy
        // val[h][i][j][k][l][m][n][o] layout.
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
