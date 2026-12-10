// sparselizard - Copyright (C) see copyright file.
//
// See the LICENSE file for license information. Please report all
// bugs and problems to <alexandre.halbach at gmail.com>.


#ifndef POLYNOMIAL_H
#define POLYNOMIAL_H

#include <iostream>
#include <vector>
#include "polynomials.h"

// Internal representation details of 'polynomial' (not part of its interface):
namespace polynomialdetail
{
    // A linear form c[0] + c[1]*ki + c[2]*eta + c[3]*phi:
    struct linform
    {
        double c[4];
    };
    // A univariate polynomial ('coeffs[i]' is the coefficient of x^i)
    // evaluated at the linear form 'form':
    struct polyfactor
    {
        std::vector<double> coeffs;
        linform form;
    };
    // A term is 'scale' times a product of factors:
    struct polyterm
    {
        double scale;
        std::vector<polyfactor> factors;
    };
}

class polynomial
{
    friend class polynomials;
    friend class hierarchicalformfunctioncontainer;

    private:

        // The polynomial is stored as a sum of terms. This factored
        // representation keeps high order hierarchical form functions
        // (products of univariate polynomials of linear forms) cheap to
        // store and to evaluate. The zero polynomial has no term.
        std::vector<polynomialdetail::polyterm> myterms = {};

        // Bring a polynomial to a canonical form: sort factors inside each
        // term, drop zero/one factors, fold exact constants, merge terms
        // that share the same factors and gather all linear terms into a
        // single linear-form term.
        void normalize(void);
        // Expand to the dense monomial coefficient cube
        // 'out[i][j][k]' = coefficient of ki^i*eta^j*phi^k:
        void expand(std::vector<std::vector<std::vector<double>>>& out) const;

    public:

        void set(const std::vector<std::vector<std::vector<double>>>& coefficients);

        std::vector<std::vector<std::vector<double>>> get(void);

        // 'print' prints the polynomial to the console:
        void print(void);
        // Compute for the ki, eta and phi values provided.
        // Format is [ki1 eta1 phi1 ki2 eta2 phi2 ...].
        // Set the int to 0 to get the no derivative value, 1 for dki, 2 for deta and 3 for dphi.
        std::vector<double> evalat(const std::vector<double>& evaluationpoints, int whichderivative);
        // Defining the +, - and * operators for polynomials:
        polynomial operator*(polynomial);
        polynomial operator+(polynomial);
        polynomial operator-(polynomial);
        polynomial operator+();
        polynomial operator-();
        // Define the right product poly*double:
        polynomial operator*(double);
        polynomial operator+(double);
        polynomial operator-(double);

        // Defining the ki, eta and phi derivatives:
        void dki(void);
        void deta(void);
        void dphi(void);
        // Defining a generic derivative operator.
        // Argument set to 0 gives dki, 1 deta and 2 dphi.
        polynomial derivative(int whichderivative);
};

// Define the left version of the operators based on the right one.
polynomial operator*(double, polynomial);
polynomial operator+(double, polynomial);
polynomial operator-(double, polynomial);

#endif
