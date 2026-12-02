#pragma once

#include <cstddef>
#include <memory>

#include "Utility/Config.h"

namespace FastNoise
{
    struct NodeData;

    /** @brief First and second order statistics of a compiled texture under a Gaussian footprint.
     *
     *  Evaluate() on GaussianTexture2D returns these values for a random sample
     *  X = (x, y) + Z, where Z is a zero mean Gaussian with the supplied covariance.
     *  All values are finite doubles.
     */
    struct FASTNOISE_API GaussianMoments2D
    {
        double mean = 0.0;          ///< E[f(X)]
        double second_moment = 0.0; ///< E[f(X)^2]
        double variance = 0.0;      ///< Var[f(X)] = E[f(X)^2] - E[f(X)]^2
    };

    /** @brief Owning, copyable analytic Gaussian-footprint statistics for a NodeData graph.
     *
     *  Compile() reads a NodeData graph once and builds its finite complex-exponential
     *  spectrum. The resulting object does not reference the NodeData graph, so the
     *  source data can be modified or destroyed afterwards, and copies of the compiled
     *  object can be queried independently.
     *
     *  A compiled object represents the real valued 2D function of a supported subset of
     *  FastNoise nodes: Constant, SineWave, Add, Multiply, DomainScale, DomainAxisScale,
     *  DomainOffset, DomainRotate and FractalFBm. The spectrum is exact up to double
     *  precision floating point arithmetic; SIMD sine approximations and per-step float
     *  rounding are intentionally not reproduced.
     *
     *  @see GaussianMoments2D
     */
    class FASTNOISE_API GaussianTexture2D
    {
    public:
        GaussianTexture2D();
        ~GaussianTexture2D();

        GaussianTexture2D( const GaussianTexture2D& );
        GaussianTexture2D( GaussianTexture2D&& ) noexcept;
        GaussianTexture2D& operator=( const GaussianTexture2D& );
        GaussianTexture2D& operator=( GaussianTexture2D&& ) noexcept;

        /** @brief Compile the real 2D function of @p root into a finite spectrum.
         *
         *  Only the part of the graph reachable from @p root is inspected. Shared subgraphs
         *  are compiled once. The source data is never modified.
         *
         *  @param root      Root NodeData of the graph to compile.
         *  @param maxTerms  Maximum number of complex exponential terms retained per compiled
         *                   node, after merging identical frequencies and deleting exact zero
         *                   coefficients. Must be between 1 and 4096 inclusive.
         *  @return A standalone compiled texture object.
         *  @throws std::invalid_argument  Invalid maxTerms, unsupported node or configuration,
         *                                  missing source, slot length mismatch, reachable cycle,
         *                                  or non-finite configuration value.
         *  @throws std::length_error      A compiled node needs more than @p maxTerms terms.
         *  @throws std::overflow_error    Spectrum arithmetic produced a non-finite value.
         */
        static GaussianTexture2D Compile( const NodeData& root, std::size_t maxTerms = 1024 );

        /** @brief Evaluate E[f(X)], E[f(X)^2] and Var[f(X)] under a Gaussian footprint.
         *
         *  The object must have been created by Compile() first.
         *
         *  X = (x, y) + Z where Z is a zero mean Gaussian with covariance
         *  [[cxx, cxy], [cxy, cyy]]. The covariance must be finite and positive semi-definite;
         *  zero and rank one matrices are accepted. All branches and fractal octaves use the
         *  same X, so their correlations are retained.
         *
         *  @throws std::invalid_argument  Non-finite position or covariance, or a covariance
         *                                  that is not positive semi-definite, or an uncompiled object.
         *  @throws std::overflow_error    The result overflowed double precision.
         */
        GaussianMoments2D Evaluate( double x, double y, double cxx, double cxy, double cyy ) const;

    private:
        struct Data;
        std::shared_ptr<const Data> mData;

        explicit GaussianTexture2D( std::shared_ptr<const Data> data );
    };
}
