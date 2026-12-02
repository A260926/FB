#include "FastNoise/FastNoise.h"
#include "FastNoise/Metadata.h"
#include "task_support/check.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace FastNoise;

namespace
{
    constexpr double kTolerance = 2e-9;

    // Absolute plus relative tolerance: both error components must stay within 2e-9.
    bool Close( double actual, double expected )
    {
        return std::fabs( actual - expected ) <= kTolerance + kTolerance * std::fabs( expected );
    }

    bool CloseWith( double actual, double expected, double tolerance )
    {
        return std::fabs( actual - expected ) <= tolerance + tolerance * std::fabs( expected );
    }

    const Metadata* Type( const char* name )
    {
        for( const Metadata* metadata : Metadata::GetAll() )
        {
            if( std::strcmp( metadata->name, name ) == 0 )
            {
                return metadata;
            }
        }
        throw std::runtime_error( "missing node type " + std::string( name ) );
    }

    int VariableIndex( NodeData& node, const char* name, int dimensionIdx = -1 )
    {
        const Metadata* metadata = node.metadata;
        for( size_t i = 0; i < metadata->memberVariables.size(); i++ )
        {
            const Metadata::MemberVariable& member = metadata->memberVariables[i];
            if( member.dimensionIdx == dimensionIdx && std::strcmp( member.name, name ) == 0 )
            {
                return (int)i;
            }
        }
        throw std::runtime_error( "missing variable " + std::string( name ) );
    }

    int HybridIndex( NodeData& node, const char* name, int dimensionIdx = -1 )
    {
        const Metadata* metadata = node.metadata;
        for( size_t i = 0; i < metadata->memberHybrids.size(); i++ )
        {
            const Metadata::MemberHybrid& member = metadata->memberHybrids[i];
            if( member.dimensionIdx == dimensionIdx && std::strcmp( member.name, name ) == 0 )
            {
                return (int)i;
            }
        }
        throw std::runtime_error( "missing hybrid " + std::string( name ) );
    }

    int LookupIndex( NodeData& node, const char* name, int dimensionIdx = -1 )
    {
        const Metadata* metadata = node.metadata;
        for( size_t i = 0; i < metadata->memberNodeLookups.size(); i++ )
        {
            const Metadata::MemberNodeLookup& member = metadata->memberNodeLookups[i];
            if( member.dimensionIdx == dimensionIdx && std::strcmp( member.name, name ) == 0 )
            {
                return (int)i;
            }
        }
        throw std::runtime_error( "missing source " + std::string( name ) );
    }

    void SetVariable( NodeData& node, const char* name, float value, int dimensionIdx = -1 )
    {
        node.variables[(size_t)VariableIndex( node, name, dimensionIdx )].f = value;
    }

    void SetIntVariable( NodeData& node, const char* name, int value )
    {
        node.variables[(size_t)VariableIndex( node, name )].i = value;
    }

    void SetHybrid( NodeData& node, const char* name, float value, int dimensionIdx = -1 )
    {
        node.hybrids[(size_t)HybridIndex( node, name, dimensionIdx )].first = nullptr;
        node.hybrids[(size_t)HybridIndex( node, name, dimensionIdx )].second = value;
    }

    void SetHybridNode( NodeData& node, const char* name, NodeData* source, int dimensionIdx = -1 )
    {
        node.hybrids[(size_t)HybridIndex( node, name, dimensionIdx )].first = source;
    }

    void SetSource( NodeData& node, const char* name, NodeData* source, int dimensionIdx = -1 )
    {
        node.nodeLookups[(size_t)LookupIndex( node, name, dimensionIdx )] = source;
    }

    NodeData SineNode( float featureScale, float outputMin = -1.0f, float outputMax = 1.0f )
    {
        NodeData node( Type( "SineWave" ) );
        SetVariable( node, "Feature Scale", featureScale );
        SetVariable( node, "Output Min", outputMin );
        SetVariable( node, "Output Max", outputMax );
        return node;
    }

    NodeData ConstantNode( float value )
    {
        NodeData node( Type( "Constant" ) );
        SetVariable( node, "Value", value );
        return node;
    }

    // Direct double precision evaluation of the real 2D SineWave function.
    double ReferenceSine2D( double x, double y, double scale, double outputMin, double outputMax )
    {
        double frequency = 1.0 / scale;
        double native = std::sin( frequency * x ) * std::sin( frequency * y );
        return outputMin + ( native + 1.0 ) * 0.5 * ( outputMax - outputMin );
    }

    // ----------------------------------------------------------------------------
    // Independent analytic reference. The expected spectrum is hand derived for each
    // case using the trigonometric identity
    //   sin(A) sin(B) = 1/2 cos(A - B) - 1/2 cos(A + B).
    // Every term is represented as a real cosine sum
    //   f(p) = sum_j a_j cos(k_j . p) + b_j sin(k_j . p)
    // and its Gaussian footprint expectation is derived from
    //   E[cos(k . (p + Z))] = decay * cos(k . p),
    //   E[sin(k . (p + Z))] = decay * sin(k . p),
    //   decay = exp(-1/2 k^T Q k).
    // The second moment uses the exact product-to-sum identities, retaining every
    // cross term between the user-provided terms (never independent per-term sums).
    // ----------------------------------------------------------------------------

    struct RealTerm
    {
        double kx = 0.0;
        double ky = 0.0;
        double cosCoefficient = 0.0; // multiplier of cos(k . p)
        double sinCoefficient = 0.0; // multiplier of sin(k . p)
    };

    double Decay( double cxx, double cxy, double cyy, double kx, double ky )
    {
        double q = cxx * kx * kx + 2.0 * cxy * kx * ky + cyy * ky * ky;
        return std::exp( -0.5 * q );
    }

    // Product of two real terms expanded exactly through angle addition identities:
    //   cos A cos B = 1/2[cos(A-B) + cos(A+B)]
    //   cos A sin B = 1/2[sin(A+B) - sin(A-B)]
    //   sin A sin B = 1/2[cos(A-B) - cos(A+B)]
    std::vector<RealTerm> MultiplyTermPair( const RealTerm& a, const RealTerm& b )
    {
        std::vector<RealTerm> result;

        double sumKx = a.kx + b.kx;
        double sumKy = a.ky + b.ky;
        double diffKx = a.kx - b.kx;
        double diffKy = a.ky - b.ky;

        double cc = a.cosCoefficient * b.cosCoefficient;
        double cs = a.cosCoefficient * b.sinCoefficient;
        double sc = a.sinCoefficient * b.cosCoefficient;
        double ss = a.sinCoefficient * b.sinCoefficient;

        double cosDiff = ( cc + ss ) * 0.5;
        double cosSum = ( cc - ss ) * 0.5;
        double sinDiff = ( sc - cs ) * 0.5;
        double sinSum = ( cs + sc ) * 0.5;

        if( cosDiff != 0.0 ) result.push_back( RealTerm{ diffKx, diffKy, cosDiff, 0.0 } );
        if( cosSum != 0.0 ) result.push_back( RealTerm{ sumKx, sumKy, cosSum, 0.0 } );
        if( sinDiff != 0.0 ) result.push_back( RealTerm{ diffKx, diffKy, 0.0, sinDiff } );
        if( sinSum != 0.0 ) result.push_back( RealTerm{ sumKx, sumKy, 0.0, sinSum } );

        return result;
    }

    struct AnalyticReference
    {
        double x, y, cxx, cxy, cyy;

        GaussianMoments2D Evaluate( const std::vector<RealTerm>& terms ) const
        {
            GaussianMoments2D result;

            double mean = 0.0;
            for( const RealTerm& term : terms )
            {
                double decay = Decay( cxx, cxy, cyy, term.kx, term.ky );
                double phase = term.kx * x + term.ky * y;
                mean += decay * ( term.cosCoefficient * std::cos( phase ) + term.sinCoefficient * std::sin( phase ) );
            }

            // Exact second moment: expand each pair through angle addition.
            std::vector<RealTerm> products;
            for( size_t i = 0; i < terms.size(); i++ )
            {
                for( size_t j = 0; j < terms.size(); j++ )
                {
                    std::vector<RealTerm> pair = MultiplyTermPair( terms[i], terms[j] );
                    for( const RealTerm& term : pair )
                    {
                        products.push_back( term );
                    }
                }
            }

            double second = 0.0;
            for( const RealTerm& term : products )
            {
                double decay = Decay( cxx, cxy, cyy, term.kx, term.ky );
                double phase = term.kx * x + term.ky * y;
                second += decay * ( term.cosCoefficient * std::cos( phase ) + term.sinCoefficient * std::sin( phase ) );
            }

            result.mean = mean;
            result.second_moment = second;
            result.variance = second - mean * mean;
            return result;
        }
    };

    // Real term representation of a SineWave node with the given scale and output mapping.
    // f = m + a sin(fx x) sin(fy y), where a = (max-min)/2, m = min + a.
    // After the SineWave and Add/Multiply nodes, m and a may be different.
    std::vector<RealTerm> SineWaveTerms( double frequency, double amplitude, double centre )
    {
        std::vector<RealTerm> terms;

        // constant
        if( centre != 0.0 )
        {
            terms.push_back( RealTerm{ 0.0, 0.0, centre, 0.0 } );
        }

        // sin(fx x) sin(fy y) = 1/2 [cos(fx x - fy y) - cos(fx x + fy y)].
        // Each cosine is represented symmetrically with its conjugate pair, so each of
        // the four terms carries a quarter of the amplitude.
        double quarter = amplitude * 0.25;
        if( quarter != 0.0 )
        {
            terms.push_back( RealTerm{ frequency, -frequency, quarter, 0.0 } );
            terms.push_back( RealTerm{ -frequency, frequency, quarter, 0.0 } );
            terms.push_back( RealTerm{ frequency, frequency, -quarter, 0.0 } );
            terms.push_back( RealTerm{ -frequency, -frequency, -quarter, 0.0 } );
        }

        return terms;
    }

    std::vector<RealTerm> AddTerms( const std::vector<RealTerm>& lhs, const std::vector<RealTerm>& rhs )
    {
        std::vector<RealTerm> result = lhs;
        result.insert( result.end(), rhs.begin(), rhs.end() );
        return result;
    }

    std::vector<RealTerm> ScaleTerms( const std::vector<RealTerm>& terms, double scale )
    {
        std::vector<RealTerm> result = terms;
        for( RealTerm& term : result )
        {
            term.cosCoefficient *= scale;
            term.sinCoefficient *= scale;
        }
        return result;
    }

    // Shift a position by t: f(p + t). Substituting p + t into a term gives
    //   c cos(k.p + k.t) + s sin(k.p + k.t)
    //     = (c cos(k.t) + s sin(k.t)) cos(k.p) + (s cos(k.t) - c sin(k.t)) sin(k.p).
    std::vector<RealTerm> OffsetTerms( const std::vector<RealTerm>& terms, double tx, double ty )
    {
        std::vector<RealTerm> result;
        for( const RealTerm& term : terms )
        {
            double shift = term.kx * tx + term.ky * ty;
            double cosine = std::cos( shift );
            double sine = std::sin( shift );

            double newCos = term.cosCoefficient * cosine + term.sinCoefficient * sine;
            double newSin = term.sinCoefficient * cosine - term.cosCoefficient * sine;
            result.push_back( RealTerm{ term.kx, term.ky, newCos, newSin } );
        }
        return result;
    }

    // Uniform scale of the input position: f(s p).
    std::vector<RealTerm> ScalePositionTerms( const std::vector<RealTerm>& terms, double sx, double sy )
    {
        std::vector<RealTerm> result;
        for( const RealTerm& term : terms )
        {
            result.push_back( RealTerm{ term.kx * sx, term.ky * sy, term.cosCoefficient, term.sinCoefficient } );
        }
        return result;
    }

    // Rotate the input position by yaw only: f(R p), R = [[cos,-sin],[sin,cos]].
    std::vector<RealTerm> RotateTerms( const std::vector<RealTerm>& terms, double yaw )
    {
        double cosine = std::cos( yaw );
        double sine = std::sin( yaw );
        std::vector<RealTerm> result;
        for( const RealTerm& term : terms )
        {
            // k . (R p) = (R^T k) . p
            double kx = cosine * term.kx + sine * term.ky;
            double ky = -sine * term.kx + cosine * term.ky;
            result.push_back( RealTerm{ kx, ky, term.cosCoefficient, term.sinCoefficient } );
        }
        return result;
    }

    // FBm with constant gain and zero weighted strength. Octave o uses position scale
    // lacunarity^o and amplitude gain^o, all sharing the same X.
    std::vector<RealTerm> FbmTerms( const std::vector<RealTerm>& source, int octaves, double gain, double lacunarity )
    {
        std::vector<RealTerm> result;
        double compression = 1.0;
        double amplitude = 1.0;
        for( int octave = 0; octave < octaves; octave++ )
        {
            if( octave > 0 )
            {
                compression *= lacunarity;
                amplitude *= gain;
            }
            std::vector<RealTerm> scaled = ScalePositionTerms( source, compression, compression );
            std::vector<RealTerm> weighted = ScaleTerms( scaled, amplitude );
            result.insert( result.end(), weighted.begin(), weighted.end() );
        }
        return result;
    }

    bool CheckMatches( const GaussianMoments2D& actual, const GaussianMoments2D& expected )
    {
        bool ok = true;
        ok = task_check( Close( actual.mean, expected.mean ), "mean", __FILE__, __LINE__ ) && ok;
        ok = task_check( Close( actual.second_moment, expected.second_moment ), "second_moment", __FILE__, __LINE__ ) && ok;
        ok = task_check( Close( actual.variance, expected.variance ), "variance", __FILE__, __LINE__ ) && ok;
        return ok;
    }
} // namespace

// ---------------------------------------------------------------------------------------
// spectrum group: finite spectrum construction, exact point values, serialization parity.
// ---------------------------------------------------------------------------------------

static int CaseSineSpectrum()
{
    NodeData sine = SineNode( 4.0f );
    GaussianTexture2D compiled = GaussianTexture2D::Compile( sine );

    double x = 0.37, y = -1.21;
    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    double expected = ReferenceSine2D( x, y, 4.0, -1.0, 1.0 );

    TASK_CHECK( Close( zero.mean, expected ) );
    TASK_CHECK( Close( zero.second_moment, expected * expected ) );
    TASK_CHECK( zero.variance == 0.0 );

    // Point-value parity with the existing generator within the documented float tolerance.
    SmartNode<> generator = sine.metadata->CreateNode();
    TASK_CHECK( bool( generator ) );
    for( size_t i = 0; i < sine.metadata->memberVariables.size(); i++ )
    {
        TASK_CHECK( sine.metadata->memberVariables[i].setFunc( generator.get(), sine.variables[i] ) );
    }
    TASK_CHECK( CloseWith( (double)generator->GenSingle2D( (float)x, (float)y, 0 ), expected, 2e-4 ) );

    // Collapsed output range leaves a single zero frequency constant.
    NodeData flat = SineNode( 7.0f, 3.0f, 3.0f );
    GaussianTexture2D flatCompiled = GaussianTexture2D::Compile( flat );
    GaussianMoments2D flatMoments = flatCompiled.Evaluate( 1.0, 2.0, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( flatMoments.mean, 3.0 ) );
    TASK_CHECK( Close( flatMoments.second_moment, 9.0 ) );
    TASK_CHECK( flatMoments.variance == 0.0 );

    return 0;
}

static int CaseSineOutputMapping()
{
    NodeData sine = SineNode( 2.0f, 1.0f, 5.0f );
    GaussianTexture2D compiled = GaussianTexture2D::Compile( sine );

    for( double x : { -3.0, -0.5, 0.25, 2.75 } )
    {
        for( double y : { -1.5, 0.0, 1.25 } )
        {
            GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
            TASK_CHECK( Close( zero.mean, ReferenceSine2D( x, y, 2.0, 1.0, 5.0 ) ) );
            TASK_CHECK( Close( zero.second_moment, zero.mean * zero.mean ) );
            TASK_CHECK( zero.variance == 0.0 );
        }
    }
    return 0;
}

static int CaseProductFrequencies()
{
    // Sine at frequency f and sine at 2f multiplied: difference and sum frequencies appear.
    double fa = 0.25;
    double fb = 0.5;
    std::vector<RealTerm> lhs = SineWaveTerms( fa, 1.0, 0.0 );
    std::vector<RealTerm> rhs = SineWaveTerms( fb, 1.0, 0.0 );
    std::vector<RealTerm> product;
    for( const RealTerm& a : lhs )
    {
        for( const RealTerm& b : rhs )
        {
            std::vector<RealTerm> pair = MultiplyTermPair( a, b );
            product.insert( product.end(), pair.begin(), pair.end() );
        }
    }

    NodeData sineA = SineNode( 4.0f );
    NodeData sineB = SineNode( 2.0f );
    NodeData multiply( Type( "Multiply" ) );
    SetSource( multiply, "LHS", &sineA );
    SetHybridNode( multiply, "RHS", &sineB );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( multiply );

    double x = 0.41, y = -0.87;
    GaussianMoments2D expected = AnalyticReference{ x, y, 0.0, 0.0, 0.0 }.Evaluate( product );
    // Also validate the direct real product.
    TASK_CHECK( Close( expected.mean, std::sin( fa * x ) * std::sin( fa * y ) * std::sin( fb * x ) * std::sin( fb * y ) ) );

    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    TASK_CHECK( CheckMatches( zero, expected ) );

    // Under a footprint the difference frequency (fb - fa) survives longer than the sum.
    expected = AnalyticReference{ x, y, 1.0, 0.0, 0.7 }.Evaluate( product );
    GaussianMoments2D moments = compiled.Evaluate( x, y, 1.0, 0.0, 0.7 );
    TASK_CHECK( CheckMatches( moments, expected ) );

    return 0;
}

static int CaseConstantMultiply()
{
    NodeData sine = SineNode( 3.0f );
    NodeData multiply( Type( "Multiply" ) );
    SetSource( multiply, "LHS", &sine );
    SetHybrid( multiply, "RHS", 2.5f );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( multiply );
    double x = 0.6, y = -0.9;
    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );

    double expected = 2.5 * ReferenceSine2D( x, y, 3.0, -1.0, 1.0 );
    TASK_CHECK( Close( zero.mean, expected ) );
    TASK_CHECK( Close( zero.second_moment, expected * expected ) );
    TASK_CHECK( zero.variance == 0.0 );

    return 0;
}

static int CaseSerializationCompat()
{
    // Build a real tree, round-trip through the existing serializer, and check that both
    // compiled spectra agree. The point generator must match at zero footprint.
    NodeData sine = SineNode( 2.5f );
    NodeData scaleA( Type( "DomainScale" ) );
    SetSource( scaleA, "Source", &sine );
    SetVariable( scaleA, "Scaling", 1.5f );

    NodeData offsetB( Type( "DomainOffset" ) );
    SetSource( offsetB, "Source", &sine );
    SetHybrid( offsetB, "Offset", 0.5f, 0 );
    SetHybrid( offsetB, "Offset", -1.25f, 1 );

    NodeData add( Type( "Add" ) );
    SetSource( add, "LHS", &scaleA );
    SetHybridNode( add, "RHS", &offsetB );

    std::string encoded = Metadata::SerialiseNodeData( &add, false );
    TASK_CHECK( !encoded.empty() );

    std::vector<std::unique_ptr<NodeData>> parsed;
    NodeData* root = Metadata::DeserialiseNodeData( encoded.c_str(), parsed );
    TASK_CHECK( root != nullptr );

    GaussianTexture2D original = GaussianTexture2D::Compile( add );
    GaussianTexture2D roundTrip = GaussianTexture2D::Compile( *root );

    for( double x : { -1.5, 0.0, 0.8 } )
    {
        for( double y : { -0.4, 1.1 } )
        {
            TASK_CHECK( CheckMatches( original.Evaluate( x, y, 0.0, 0.0, 0.0 ), roundTrip.Evaluate( x, y, 0.0, 0.0, 0.0 ) ) );
        }
    }

    SmartNode<> live = NewFromEncodedNodeTree( encoded.c_str() );
    TASK_CHECK( bool( live ) );
    GaussianMoments2D zero = original.Evaluate( 0.35, -0.82, 0.0, 0.0, 0.0 );
    TASK_CHECK( CloseWith( (double)live->GenSingle2D( 0.35f, -0.82f, 0 ), zero.mean, 2e-4 ) );

    return 0;
}

static int CaseNegativeScaleFrequency()
{
    NodeData sine = SineNode( -4.0f );
    GaussianTexture2D compiled = GaussianTexture2D::Compile( sine );

    double x = 0.71, y = -1.33;
    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );

    double expected = ReferenceSine2D( x, y, -4.0, -1.0, 1.0 );
    TASK_CHECK( Close( zero.mean, expected ) );
    TASK_CHECK( Close( zero.second_moment, expected * expected ) );
    TASK_CHECK( zero.variance == 0.0 );

    // Negative frequency still decays with the same magnitude under a footprint.
    std::vector<RealTerm> terms = SineWaveTerms( -0.25, 1.0, 0.0 );
    GaussianMoments2D reference = AnalyticReference{ x, y, 0.6, 0.0, 0.6 }.Evaluate( terms );
    TASK_CHECK( CheckMatches( compiled.Evaluate( x, y, 0.6, 0.0, 0.6 ), reference ) );

    return 0;
}

// ---------------------------------------------------------------------------------------
// moments group: Gaussian footprint moments against independent analytic references.
// ---------------------------------------------------------------------------------------

static int CaseDiagonalFootprint()
{
    NodeData sine = SineNode( 5.0f );
    GaussianTexture2D compiled = GaussianTexture2D::Compile( sine );

    double x = 0.3, y = -0.7;
    std::vector<RealTerm> terms = SineWaveTerms( 0.2, 1.0, 0.0 );
    GaussianMoments2D reference = AnalyticReference{ x, y, 0.7, 0.0, 0.7 }.Evaluate( terms );
    TASK_CHECK( CheckMatches( compiled.Evaluate( x, y, 0.7, 0.0, 0.7 ), reference ) );

    return 0;
}

static int CaseAnisotropicFootprint()
{
    NodeData sine = SineNode( 6.0f, -2.0f, 3.0f );
    GaussianTexture2D compiled = GaussianTexture2D::Compile( sine );

    double x = -0.45, y = 0.92;
    // amplitude = 2.5, centre = 0.5, frequency = 1/6
    std::vector<RealTerm> terms = SineWaveTerms( 1.0 / 6.0, 2.5, 0.5 );
    GaussianMoments2D reference = AnalyticReference{ x, y, 0.8, 0.0, 0.15 }.Evaluate( terms );
    TASK_CHECK( CheckMatches( compiled.Evaluate( x, y, 0.8, 0.0, 0.15 ), reference ) );

    return 0;
}

static int CaseNonDiagonalFootprint()
{
    // A full 2x2 covariance with nonzero off-diagonal term. Dropping cxy changes the
    // mean visibly, so the independent-variance algorithm is distinguishable.
    NodeData sine = SineNode( 2.5f );
    GaussianTexture2D compiled = GaussianTexture2D::Compile( sine );

    double x = -0.62, y = 1.18;
    double cxx = 0.9, cxy = -0.55, cyy = 1.4;

    std::vector<RealTerm> terms = SineWaveTerms( 0.4, 1.0, 0.0 );
    GaussianMoments2D reference = AnalyticReference{ x, y, cxx, cxy, cyy }.Evaluate( terms );
    GaussianMoments2D independent = AnalyticReference{ x, y, cxx, 0.0, cyy }.Evaluate( terms );

    TASK_CHECK( !CloseWith( reference.mean, independent.mean, 1e-6 ) );

    GaussianMoments2D moments = compiled.Evaluate( x, y, cxx, cxy, cyy );
    TASK_CHECK( CheckMatches( moments, reference ) );

    return 0;
}

static int CaseRankOneFootprint()
{
    NodeData sine = SineNode( 3.0f, -1.0f, 3.0f );
    GaussianTexture2D compiled = GaussianTexture2D::Compile( sine );

    double x = 0.24, y = -0.36;
    double cxx = 0.8, cxy = 0.8, cyy = 0.8;

    std::vector<RealTerm> terms = SineWaveTerms( 1.0 / 3.0, 2.0, 1.0 );
    GaussianMoments2D reference = AnalyticReference{ x, y, cxx, cxy, cyy }.Evaluate( terms );
    TASK_CHECK( CheckMatches( compiled.Evaluate( x, y, cxx, cxy, cyy ), reference ) );

    // A rank one matrix with u = (1,1): the sum direction (kx=ky) has twice the variance.
    TASK_CHECK( Close( Decay( cxx, cxy, cyy, 1.0, -1.0 ), 1.0 ) );
    TASK_CHECK( Close( Decay( cxx, cxy, cyy, 1.0, 1.0 ), std::exp( -0.5 * 4.0 * 0.8 ) ) );

    return 0;
}

static int CaseZeroFootprintDeterministic()
{
    NodeData sine = SineNode( 2.0f );
    NodeData multiply( Type( "Multiply" ) );
    SetSource( multiply, "LHS", &sine );
    SetHybridNode( multiply, "RHS", &sine );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( multiply );

    for( double x : { -2.2, 0.0, 1.7 } )
    {
        for( double y : { -0.9, 0.55 } )
        {
            GaussianMoments2D moments = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
            double value = std::sin( 0.5 * x ) * std::sin( 0.5 * y );
            double expected = value * value;
            TASK_CHECK( Close( moments.mean, expected ) );
            TASK_CHECK( Close( moments.second_moment, expected * expected ) );
            TASK_CHECK( moments.variance == 0.0 );
        }
    }
    return 0;
}

static int CaseInvalidCovariance()
{
    GaussianTexture2D compiled = GaussianTexture2D::Compile( SineNode( 2.0f ) );

    bool rejected = false;
    try { compiled.Evaluate( 0.0, 0.0, 1.0, 2.0, 1.0 ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    rejected = false;
    try { compiled.Evaluate( 0.0, 0.0, -0.1, 0.0, 1.0 ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    rejected = false;
    try { compiled.Evaluate( std::numeric_limits<double>::quiet_NaN(), 0.0, 1.0, 0.0, 1.0 ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    rejected = false;
    try { compiled.Evaluate( 0.0, 0.0, std::numeric_limits<double>::infinity(), 0.0, 1.0 ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    // Zero and rank one covariances are valid. With a rank one covariance Zx and Zy move
    // together, so even a sine that vanishes at the centre has a nonzero footprint mean.
    bool valid = true;
    try { GaussianMoments2D zero = compiled.Evaluate( 0.0, 0.0, 0.0, 0.0, 0.0 ); }
    catch( const std::invalid_argument& ) { valid = false; }
    TASK_CHECK( valid );
    TASK_CHECK( Close( compiled.Evaluate( 0.0, 0.0, 0.0, 0.0, 0.0 ).mean, 0.0 ) );

    std::vector<RealTerm> terms = SineWaveTerms( 0.5, 1.0, 0.0 );
    GaussianMoments2D rankOneReference = AnalyticReference{ 0.0, 0.0, 1.0, 1.0, 1.0 }.Evaluate( terms );
    TASK_CHECK( Close( compiled.Evaluate( 0.0, 0.0, 1.0, 1.0, 1.0 ).mean, rankOneReference.mean ) );
    TASK_CHECK( Close( compiled.Evaluate( 0.0, 0.0, 1.0, 1.0, 1.0 ).variance, rankOneReference.variance ) );

    return 0;
}

static int CaseOutputBias()
{
    // A large constant plus a tiny sine ripple: the variance must exclude the mean bias.
    NodeData constant = ConstantNode( 1000.0f );
    GaussianTexture2D compiled = GaussianTexture2D::Compile( constant );

    GaussianMoments2D moments = compiled.Evaluate( 3.0, -4.0, 2.0, 0.5, 1.0 );
    TASK_CHECK( Close( moments.mean, 1000.0 ) );
    TASK_CHECK( Close( moments.second_moment, 1000000.0 ) );
    TASK_CHECK( moments.variance == 0.0 );

    NodeData sine = SineNode( 4.0f );
    NodeData add( Type( "Add" ) );
    SetSource( add, "LHS", &constant );
    SetHybridNode( add, "RHS", &sine );

    GaussianTexture2D added = GaussianTexture2D::Compile( add );
    double x = 0.15, y = 0.62;
    GaussianMoments2D expected = AnalyticReference{ x, y, 0.5, 0.0, 0.5 }.Evaluate(
        AddTerms( { RealTerm{ 0.0, 0.0, 1000.0, 0.0 } }, SineWaveTerms( 0.25, 1.0, 0.0 ) ) );
    GaussianMoments2D shifted = added.Evaluate( x, y, 0.5, 0.0, 0.5 );
    TASK_CHECK( CheckMatches( shifted, expected ) );
    TASK_CHECK( Close( shifted.variance, expected.variance ) );
    TASK_CHECK( std::fabs( shifted.mean - expected.mean ) < 2e-9 * std::max( 1.0, std::fabs( expected.mean ) ) );
    TASK_CHECK( shifted.variance < 0.01 );
    TASK_CHECK( !Close( shifted.variance, shifted.second_moment ) );

    return 0;
}

// ---------------------------------------------------------------------------------------
// graph group: shared sources, affine paths, product generation, FBm, limits, ownership.
// ---------------------------------------------------------------------------------------

static int CaseSharedSourceTwoPaths()
{
    // One sine source feeds a uniform-scaled path and a separately scaled/offset path,
    // then the two are added. Both paths share the same X and Z.
    NodeData sine = SineNode( 2.0f );
    NodeData scaleA( Type( "DomainScale" ) );
    SetSource( scaleA, "Source", &sine );
    SetVariable( scaleA, "Scaling", 1.5f );

    NodeData offsetB( Type( "DomainOffset" ) );
    SetSource( offsetB, "Source", &sine );
    SetHybrid( offsetB, "Offset", 0.75f, 0 );
    SetHybrid( offsetB, "Offset", -0.5f, 1 );

    NodeData add( Type( "Add" ) );
    SetSource( add, "LHS", &scaleA );
    SetHybridNode( add, "RHS", &offsetB );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( add );

    double x = 0.2, y = -0.4;
    std::vector<RealTerm> sineTerms = SineWaveTerms( 0.5, 1.0, 0.0 );
    std::vector<RealTerm> pathA = ScalePositionTerms( sineTerms, 1.5, 1.5 );
    std::vector<RealTerm> pathB = OffsetTerms( sineTerms, 0.75, -0.5 );
    std::vector<RealTerm> spectrum = AddTerms( pathA, pathB );
    GaussianMoments2D pointReference = AnalyticReference{ x, y, 0.0, 0.0, 0.0 }.Evaluate( spectrum );

    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    TASK_CHECK( CheckMatches( zero, pointReference ) );

    double direct = std::sin( 0.5 * ( 1.5 * x ) ) * std::sin( 0.5 * ( 1.5 * y ) )
                    + std::sin( 0.5 * ( x + 0.75 ) ) * std::sin( 0.5 * ( y - 0.5 ) );
    TASK_CHECK( Close( zero.mean, direct ) );

    // Correlated footprint: sum/difference terms within each path as well as cross terms
    // between the two paths. Dropping the cross terms would miss the correlation.
    GaussianMoments2D reference = AnalyticReference{ x, y, 0.4, 0.1, 0.3 }.Evaluate( spectrum );
    GaussianMoments2D moments = compiled.Evaluate( x, y, 0.4, 0.1, 0.3 );
    TASK_CHECK( CheckMatches( moments, reference ) );

    return 0;
}

static int CaseProductGeneration()
{
    // Multiply a sine by a shifted copy of itself. The product generates difference and
    // sum frequencies which decay differently under a footprint.
    NodeData sine = SineNode( 3.0f );
    NodeData shift( Type( "DomainOffset" ) );
    SetSource( shift, "Source", &sine );
    SetHybrid( shift, "Offset", 0.5f, 0 );
    SetHybrid( shift, "Offset", 0.0f, 1 );

    NodeData multiply( Type( "Multiply" ) );
    SetSource( multiply, "LHS", &sine );
    SetHybridNode( multiply, "RHS", &shift );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( multiply );

    double x = 0.4, y = -0.6;
    std::vector<RealTerm> sineTerms = SineWaveTerms( 1.0 / 3.0, 1.0, 0.0 );
    std::vector<RealTerm> shifted = OffsetTerms( sineTerms, 0.5, 0.0 );
    std::vector<RealTerm> product;
    for( const RealTerm& a : sineTerms )
    {
        for( const RealTerm& b : shifted )
        {
            std::vector<RealTerm> pair = MultiplyTermPair( a, b );
            product.insert( product.end(), pair.begin(), pair.end() );
        }
    }

    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    GaussianMoments2D value = AnalyticReference{ x, y, 0.0, 0.0, 0.0 }.Evaluate( product );
    TASK_CHECK( Close( zero.mean, std::sin( x / 3.0 ) * std::sin( y / 3.0 ) * std::sin( ( x + 0.5 ) / 3.0 ) * std::sin( y / 3.0 ) ) );
    TASK_CHECK( CheckMatches( zero, value ) );

    GaussianMoments2D reference = AnalyticReference{ x, y, 1.2, 0.0, 1.0 }.Evaluate( product );
    GaussianMoments2D moments = compiled.Evaluate( x, y, 1.2, 0.0, 1.0 );
    TASK_CHECK( CheckMatches( moments, reference ) );

    return 0;
}

static int CaseSameSourceMultiply()
{
    // f = g * g, exactly the square of the shared sine; no independent copies.
    NodeData sine = SineNode( 4.0f );
    NodeData multiply( Type( "Multiply" ) );
    SetSource( multiply, "LHS", &sine );
    SetHybridNode( multiply, "RHS", &sine );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( multiply );

    double x = 0.55, y = -0.35;
    std::vector<RealTerm> sineTerms = SineWaveTerms( 0.25, 1.0, 0.0 );
    std::vector<RealTerm> square;
    for( const RealTerm& a : sineTerms )
    {
        for( const RealTerm& b : sineTerms )
        {
            std::vector<RealTerm> pair = MultiplyTermPair( a, b );
            square.insert( square.end(), pair.begin(), pair.end() );
        }
    }

    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    GaussianMoments2D referenceZero = AnalyticReference{ x, y, 0.0, 0.0, 0.0 }.Evaluate( square );
    TASK_CHECK( CheckMatches( zero, referenceZero ) );
    TASK_CHECK( Close( zero.mean, std::pow( ReferenceSine2D( x, y, 4.0, -1.0, 1.0 ), 2 ) ) );

    GaussianMoments2D reference = AnalyticReference{ x, y, 0.6, 0.0, 0.9 }.Evaluate( square );
    TASK_CHECK( CheckMatches( compiled.Evaluate( x, y, 0.6, 0.0, 0.9 ), reference ) );

    return 0;
}

static int CaseFractalOctaveCancellation()
{
    // Gain -1, lacunarity 2: octave 0 and octave 1 have opposite amplitudes, so the
    // first octave frequency partially cancels the second.
    NodeData sine = SineNode( 2.0f );
    NodeData fbm( Type( "FractalFBm" ) );
    SetSource( fbm, "Source", &sine );
    SetHybrid( fbm, "Gain", -1.0f );
    SetHybrid( fbm, "Weighted Strength", 0.0f );
    SetIntVariable( fbm, "Octaves", 2 );
    SetVariable( fbm, "Lacunarity", 2.0f );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( fbm );

    double x = 0.31, y = -0.77;
    std::vector<RealTerm> spectrum = FbmTerms( SineWaveTerms( 0.5, 1.0, 0.0 ), 2, -1.0, 2.0 );

    double f = 0.5;
    double expected = std::sin( f * x ) * std::sin( f * y ) - std::sin( 2.0 * f * x ) * std::sin( 2.0 * f * y );

    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( zero.mean, expected ) );
    TASK_CHECK( Close( zero.second_moment, expected * expected ) );
    TASK_CHECK( zero.variance == 0.0 );

    // Correlated footprint across octaves.
    GaussianMoments2D reference = AnalyticReference{ x, y, 0.5, 0.1, 0.5 }.Evaluate( spectrum );
    GaussianMoments2D moments = compiled.Evaluate( x, y, 0.5, 0.1, 0.5 );
    TASK_CHECK( CheckMatches( moments, reference ) );

    return 0;
}

static int CaseFractalOctaveReinforcement()
{
    NodeData sine = SineNode( 4.0f );
    NodeData fbm( Type( "FractalFBm" ) );
    SetSource( fbm, "Source", &sine );
    SetHybrid( fbm, "Gain", 0.5f );
    SetHybrid( fbm, "Weighted Strength", 0.0f );
    SetIntVariable( fbm, "Octaves", 3 );
    SetVariable( fbm, "Lacunarity", 1.0f );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( fbm );

    // All octaves at the same frequency, amplitudes 1, 0.5, 0.25 (sum 1.75).
    double totalAmplitude = 1.0 + 0.5 + 0.25;
    double x = 0.44, y = 0.11;
    double expected = totalAmplitude * std::sin( 0.25 * x ) * std::sin( 0.25 * y );

    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( zero.mean, expected ) );
    TASK_CHECK( Close( zero.second_moment, expected * expected ) );
    TASK_CHECK( zero.variance == 0.0 );

    std::vector<RealTerm> spectrum = FbmTerms( SineWaveTerms( 0.25, 1.0, 0.0 ), 3, 0.5, 1.0 );
    GaussianMoments2D reference = AnalyticReference{ x, y, 1.0, 0.3, 1.0 }.Evaluate( spectrum );
    TASK_CHECK( CheckMatches( compiled.Evaluate( x, y, 1.0, 0.3, 1.0 ), reference ) );

    // Negative lacunarity is accepted; alternating octaves still accumulate.
    NodeData negative( Type( "FractalFBm" ) );
    SetSource( negative, "Source", &sine );
    SetHybrid( negative, "Gain", 0.5f );
    SetHybrid( negative, "Weighted Strength", 0.0f );
    SetIntVariable( negative, "Octaves", 4 );
    SetVariable( negative, "Lacunarity", -1.0f );

    GaussianTexture2D negCompiled = GaussianTexture2D::Compile( negative );
    // Octave position scale alternates sign with negative lacunarity. sin(-f x) sin(-f y)
    // equals sin(f x) sin(f y), so all four amplitudes add: 1 + 0.5 + 0.25 + 0.125.
    double negTotal = 1.0 + 0.5 + 0.25 + 0.125;
    GaussianMoments2D negZero = negCompiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( negZero.mean, negTotal * std::sin( 0.25 * x ) * std::sin( 0.25 * y ) ) );

    // Zero lacunarity collapses higher octaves to zero frequency.
    NodeData zeroLac( Type( "FractalFBm" ) );
    SetSource( zeroLac, "Source", &sine );
    SetHybrid( zeroLac, "Gain", 0.5f );
    SetHybrid( zeroLac, "Weighted Strength", 0.0f );
    SetIntVariable( zeroLac, "Octaves", 3 );
    SetVariable( zeroLac, "Lacunarity", 0.0f );

    GaussianTexture2D zeroCompiled = GaussianTexture2D::Compile( zeroLac );
    GaussianMoments2D zeroLacMoments = zeroCompiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( zeroLacMoments.mean, std::sin( 0.25 * x ) * std::sin( 0.25 * y ) ) );
    TASK_CHECK( zeroLacMoments.variance == 0.0 );

    return 0;
}

static int CaseTermLimitRejection()
{
    // A product graph with many distinct frequencies; a small limit must reject rather
    // than silently truncate the high-frequency terms.
    NodeData sineA = SineNode( 2.0f );
    NodeData sineB = SineNode( 3.0f );
    NodeData multiply( Type( "Multiply" ) );
    SetSource( multiply, "LHS", &sineA );
    SetHybridNode( multiply, "RHS", &sineB );

    bool rejected = false;
    try { GaussianTexture2D::Compile( multiply, 1 ); }
    catch( const std::length_error& ) { rejected = true; }
    TASK_CHECK( rejected );

    // maxTerms 0 and 4097 are invalid arguments, not length errors.
    rejected = false;
    try { GaussianTexture2D::Compile( sineA, 0 ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    rejected = false;
    try { GaussianTexture2D::Compile( sineA, 4097 ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    // A sine spectrum has four nonzero terms and fits exactly at maxTerms 4.
    GaussianTexture2D compiled = GaussianTexture2D::Compile( sineA, 4 );
    GaussianMoments2D moments = compiled.Evaluate( 0.0, 0.0, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( moments.mean, 0.0 ) );
    TASK_CHECK( moments.variance == 0.0 );

    // The product spectrum genuinely needs more terms than one.
    GaussianTexture2D product = GaussianTexture2D::Compile( multiply, 64 );
    TASK_CHECK( product.Evaluate( 0.0, 0.0, 0.0, 0.0, 0.0 ).mean == 0.0 );

    return 0;
}

static int CaseUnsupportedAndInvalidGraphs()
{
    NodeData sine = SineNode( 2.0f );

    NodeData other( Type( "White" ) );
    bool rejected = false;
    try { GaussianTexture2D::Compile( other ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    NodeData scale( Type( "DomainScale" ) );
    SetVariable( scale, "Scaling", 1.0f );
    rejected = false;
    try { GaussianTexture2D::Compile( scale ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    NodeData add( Type( "Add" ) );
    SetSource( add, "LHS", &add );
    SetHybrid( add, "RHS", 0.0f );
    rejected = false;
    try { GaussianTexture2D::Compile( add ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    NodeData tricky = SineNode( 2.0f );
    tricky.variables.pop_back();
    rejected = false;
    try { GaussianTexture2D::Compile( tricky ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    NodeData nonFinite = SineNode( 2.0f );
    SetVariable( nonFinite, "Feature Scale", std::numeric_limits<float>::infinity() );
    rejected = false;
    try { GaussianTexture2D::Compile( nonFinite ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    NodeData zeroScale = SineNode( 2.0f );
    SetVariable( zeroScale, "Feature Scale", 0.0f );
    rejected = false;
    try { GaussianTexture2D::Compile( zeroScale ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    NodeData rotate( Type( "DomainRotate" ) );
    SetSource( rotate, "Source", &sine );
    SetVariable( rotate, "Yaw", 0.0f );
    SetVariable( rotate, "Pitch", 0.25f );
    SetVariable( rotate, "Roll", 0.0f );
    rejected = false;
    try { GaussianTexture2D::Compile( rotate ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    NodeData fbm( Type( "FractalFBm" ) );
    SetSource( fbm, "Source", &sine );
    SetHybrid( fbm, "Gain", 0.5f );
    SetHybrid( fbm, "Weighted Strength", 0.5f );
    rejected = false;
    try { GaussianTexture2D::Compile( fbm ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    NodeData octaves( Type( "FractalFBm" ) );
    SetSource( octaves, "Source", &sine );
    SetHybrid( octaves, "Gain", 0.5f );
    SetHybrid( octaves, "Weighted Strength", 0.0f );
    SetIntVariable( octaves, "Octaves", 9 );
    rejected = false;
    try { GaussianTexture2D::Compile( octaves ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    NodeData offset( Type( "DomainOffset" ) );
    SetSource( offset, "Source", &sine );
    SetHybrid( offset, "Offset", 0.0f, 0 );
    offset.hybrids[(size_t)HybridIndex( offset, "Offset", 0 )].first = &sine;
    rejected = false;
    try { GaussianTexture2D::Compile( offset ); }
    catch( const std::invalid_argument& ) { rejected = true; }
    TASK_CHECK( rejected );

    // Yaw-only rotation is accepted.
    NodeData yawOnly( Type( "DomainRotate" ) );
    SetSource( yawOnly, "Source", &sine );
    SetVariable( yawOnly, "Yaw", 0.5f );
    GaussianTexture2D::Compile( yawOnly );

    return 0;
}

static int CaseDomainRotateYaw()
{
    NodeData sine = SineNode( 2.0f );
    NodeData rotate( Type( "DomainRotate" ) );
    SetSource( rotate, "Source", &sine );
    SetVariable( rotate, "Yaw", 0.73f );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( rotate );

    double x = 0.25, y = -0.6;
    double cosine = std::cos( (double)0.73f );
    double sineValue = std::sin( (double)0.73f );

    double rx = x * cosine - y * sineValue;
    double ry = x * sineValue + y * cosine;
    double expected = std::sin( 0.5 * rx ) * std::sin( 0.5 * ry );

    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( zero.mean, expected ) );
    TASK_CHECK( Close( zero.second_moment, expected * expected ) );
    TASK_CHECK( zero.variance == 0.0 );

    // Footprint reference uses the rotated frequency vectors.
    std::vector<RealTerm> terms = RotateTerms( SineWaveTerms( 0.5, 1.0, 0.0 ), (double)0.73f );
    GaussianMoments2D reference = AnalyticReference{ x, y, 0.4, 0.1, 0.6 }.Evaluate( terms );
    TASK_CHECK( CheckMatches( compiled.Evaluate( x, y, 0.4, 0.1, 0.6 ), reference ) );

    return 0;
}

static int CaseDomainAxisScaleAndOffset()
{
    NodeData sine = SineNode( 2.0f );
    NodeData axis( Type( "DomainAxisScale" ) );
    SetSource( axis, "Source", &sine );
    SetVariable( axis, "Scaling", 1.5f, 0 );
    SetVariable( axis, "Scaling", -0.25f, 1 );

    NodeData offset( Type( "DomainOffset" ) );
    SetSource( offset, "Source", &axis );
    SetHybrid( offset, "Offset", -0.4f, 0 );
    SetHybrid( offset, "Offset", 0.9f, 1 );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( offset );

    // Graph order: DomainOffset is the outer node and DomainAxisScale the inner node,
    // so the sine source is evaluated at (p + offset) * scaling.
    double x = -1.1, y = 0.35;
    // Configuration values are floats promoted to double, so reference through float.
    double ox = (double)-0.4f;
    double oy = (double)0.9f;
    double px = ( x + ox ) * 1.5;
    double py = ( y + oy ) * -0.25;
    double expected = std::sin( 0.5 * px ) * std::sin( 0.5 * py );

    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( zero.mean, expected ) );
    TASK_CHECK( Close( zero.second_moment, expected * expected ) );
    TASK_CHECK( zero.variance == 0.0 );

    std::vector<RealTerm> terms = OffsetTerms( ScalePositionTerms( SineWaveTerms( 0.5, 1.0, 0.0 ), 1.5, -0.25 ), (double)-0.4f, (double)0.9f );
    GaussianMoments2D reference = AnalyticReference{ x, y, 0.5, 0.25, 1.0 }.Evaluate( terms );
    TASK_CHECK( CheckMatches( compiled.Evaluate( x, y, 0.5, 0.25, 1.0 ), reference ) );

    return 0;
}

static int CaseSourceGraphFreed()
{
    std::unique_ptr<NodeData> sine( new NodeData( Type( "SineWave" ) ) );
    SetVariable( *sine, "Feature Scale", 5.0f );
    GaussianTexture2D compiled = GaussianTexture2D::Compile( *sine );

    std::unique_ptr<NodeData> multiply( new NodeData( Type( "Multiply" ) ) );
    SetSource( *multiply, "LHS", sine.get() );
    multiply->hybrids[(size_t)HybridIndex( *multiply, "RHS" )].first = sine.get();

    GaussianTexture2D product = GaussianTexture2D::Compile( *multiply );

    GaussianTexture2D copy = compiled;
    GaussianTexture2D productCopy = product;
    GaussianMoments2D before = productCopy.Evaluate( 1.3, -0.4, 0.2, 0.0, 0.1 );

    sine.reset();
    multiply.reset();

    GaussianMoments2D after = productCopy.Evaluate( 1.3, -0.4, 0.2, 0.0, 0.1 );
    TASK_CHECK( Close( after.mean, before.mean ) );
    TASK_CHECK( Close( after.second_moment, before.second_moment ) );
    TASK_CHECK( Close( after.variance, before.variance ) );

    GaussianMoments2D copyResult = copy.Evaluate( 0.2, 0.9, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( copyResult.mean, std::sin( 0.2 * 0.2 ) * std::sin( 0.2 * 0.9 ) ) );

    GaussianTexture2D assigned;
    assigned = compiled;
    TASK_CHECK( Close( assigned.Evaluate( 0.7, -0.3, 0.0, 0.0, 0.0 ).mean,
                       std::sin( 0.2 * 0.7 ) * std::sin( 0.2 * -0.3 ) ) );

    return 0;
}

static int CaseSourceNotModified()
{
    NodeData sine = SineNode( 2.0f );
    NodeData scale( Type( "DomainScale" ) );
    SetSource( scale, "Source", &sine );
    SetVariable( scale, "Scaling", 1.25f );

    std::vector<Metadata::MemberVariable::ValueUnion> variables = sine.variables;
    std::vector<NodeData*> lookups = sine.nodeLookups;
    std::vector<std::pair<NodeData*, float>> hybrids = sine.hybrids;

    GaussianTexture2D::Compile( scale );

    TASK_CHECK( sine.variables == variables );
    TASK_CHECK( sine.nodeLookups == lookups );
    TASK_CHECK( sine.hybrids == hybrids );

    return 0;
}

static int CaseFractalCorrelation()
{
    // Four octaves of a shared source. The tiny-footprint mean approaches the point value;
    // the large-footprint reference retains all cross terms between octaves.
    NodeData sine = SineNode( 2.0f );
    NodeData fbm( Type( "FractalFBm" ) );
    SetSource( fbm, "Source", &sine );
    SetHybrid( fbm, "Gain", 0.5f );
    SetHybrid( fbm, "Weighted Strength", 0.0f );
    SetIntVariable( fbm, "Octaves", 4 );
    SetVariable( fbm, "Lacunarity", 2.0f );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( fbm );

    double x = 0.12, y = 0.43;
    std::vector<RealTerm> spectrum = FbmTerms( SineWaveTerms( 0.5, 1.0, 0.0 ), 4, 0.5, 2.0 );

    GaussianMoments2D tinyMoments = compiled.Evaluate( x, y, 1e-12, 0.0, 1e-12 );
    double f = 0.5;
    double point = std::sin( f * x ) * std::sin( f * y )
                   + 0.5 * std::sin( 2.0 * f * x ) * std::sin( 2.0 * f * y )
                   + 0.25 * std::sin( 4.0 * f * x ) * std::sin( 4.0 * f * y )
                   + 0.125 * std::sin( 8.0 * f * x ) * std::sin( 8.0 * f * y );
    TASK_CHECK( Close( tinyMoments.mean, point ) );

    GaussianMoments2D reference = AnalyticReference{ x, y, 1.0, 0.2, 1.5 }.Evaluate( spectrum );
    GaussianMoments2D moments = compiled.Evaluate( x, y, 1.0, 0.2, 1.5 );
    TASK_CHECK( CheckMatches( moments, reference ) );

    // Compare against the naive "independent octaves" variance to prove cross terms matter.
    // Treating each octave as independent would add variances; here the true variance
    // differs because octaves share the same X.
    double independentVariance = 0.0;
    double amplitude = 1.0;
    double frequency = f;
    for( int octave = 0; octave < 4; octave++ )
    {
        std::vector<RealTerm> octaveTerms = SineWaveTerms( frequency, amplitude, 0.0 );
        GaussianMoments2D octaveMoments = AnalyticReference{ x, y, 1.0, 0.2, 1.5 }.Evaluate( octaveTerms );
        independentVariance += octaveMoments.variance;
        amplitude *= 0.5;
        frequency *= 2.0;
    }
    TASK_CHECK( !CloseWith( moments.variance, independentVariance, 1e-6 ) );

    return 0;
}

static int CaseSharedSubgraphCompilesOnce()
{
    // Diamond graph: a shared sine feeds two different affine paths, combined with Add.
    NodeData sine = SineNode( 3.0f );
    NodeData scaleX( Type( "DomainAxisScale" ) );
    SetSource( scaleX, "Source", &sine );
    SetVariable( scaleX, "Scaling", 1.25f, 0 );
    SetVariable( scaleX, "Scaling", 1.0f, 1 );

    NodeData offsetY( Type( "DomainOffset" ) );
    SetSource( offsetY, "Source", &sine );
    SetHybrid( offsetY, "Offset", 0.0f, 0 );
    SetHybrid( offsetY, "Offset", 0.3f, 1 );

    NodeData add( Type( "Add" ) );
    SetSource( add, "LHS", &scaleX );
    SetHybridNode( add, "RHS", &offsetY );

    GaussianTexture2D compiled = GaussianTexture2D::Compile( add );

    double x = 0.8, y = -0.25;
    double f = 1.0 / 3.0;
    double pathA = std::sin( f * 1.25 * x ) * std::sin( f * y );
    double pathB = std::sin( f * x ) * std::sin( f * ( y + (double)0.3f ) );
    double expected = pathA + pathB;

    GaussianMoments2D zero = compiled.Evaluate( x, y, 0.0, 0.0, 0.0 );
    TASK_CHECK( Close( zero.mean, expected ) );
    TASK_CHECK( Close( zero.second_moment, expected * expected ) );
    TASK_CHECK( zero.variance == 0.0 );

    std::vector<RealTerm> terms = AddTerms( ScalePositionTerms( SineWaveTerms( f, 1.0, 0.0 ), 1.25, 1.0 ),
                                            OffsetTerms( SineWaveTerms( f, 1.0, 0.0 ), 0.0, (double)0.3f ) );
    GaussianMoments2D reference = AnalyticReference{ x, y, 0.6, -0.2, 0.9 }.Evaluate( terms );
    TASK_CHECK( CheckMatches( compiled.Evaluate( x, y, 0.6, -0.2, 0.9 ), reference ) );

    return 0;
}

static int CaseOverflowRejection()
{
    // A constant value large enough that its square exceeds the double range must make
    // Evaluate report an overflow rather than return a non-finite result. A chain of
    // multiplications produces a finite compiled coefficient (~1e192) whose square is
    // far beyond the double range.
    NodeData huge = ConstantNode( std::numeric_limits<float>::max() );

    NodeData multiply1( Type( "Multiply" ) );
    SetSource( multiply1, "LHS", &huge );
    SetHybridNode( multiply1, "RHS", &huge );

    NodeData multiply2( Type( "Multiply" ) );
    SetSource( multiply2, "LHS", &multiply1 );
    SetHybridNode( multiply2, "RHS", &huge );

    NodeData multiply3( Type( "Multiply" ) );
    SetSource( multiply3, "LHS", &multiply2 );
    SetHybridNode( multiply3, "RHS", &huge );

    NodeData multiply4( Type( "Multiply" ) );
    SetSource( multiply4, "LHS", &multiply3 );
    SetHybridNode( multiply4, "RHS", &huge );


    // The compiled coefficient (~1e192) is finite, so Compile succeeds while Evaluate
    // overflows.
    GaussianTexture2D compiled = GaussianTexture2D::Compile( multiply4 );
    bool rejected = false;
    try { compiled.Evaluate( 0.0, 0.0, 0.0, 0.0, 0.0 ); }
    catch( const std::overflow_error& ) { rejected = true; }
    TASK_CHECK( rejected );

    // A finite but extreme spectrum still evaluates within double.
    NodeData single = ConstantNode( 1.0e38f );
    GaussianTexture2D finite = GaussianTexture2D::Compile( single );
    GaussianMoments2D moments = finite.Evaluate( 0.0, 0.0, 0.0, 0.0, 0.0 );
    TASK_CHECK( std::isfinite( moments.mean ) );
    TASK_CHECK( std::isfinite( moments.second_moment ) );
    TASK_CHECK( moments.variance == 0.0 );

    return 0;
}

const struct task_case task_cases[] = {
    // spectrum
    { "spectrum", "sine_spectrum", &CaseSineSpectrum },
    { "spectrum", "sine_output_mapping", &CaseSineOutputMapping },
    { "spectrum", "product_frequencies", &CaseProductFrequencies },
    { "spectrum", "constant_multiply", &CaseConstantMultiply },
    { "spectrum", "serialization_compat", &CaseSerializationCompat },
    { "spectrum", "negative_scale_frequency", &CaseNegativeScaleFrequency },
    // moments
    { "moments", "diagonal_footprint", &CaseDiagonalFootprint },
    { "moments", "anisotropic_footprint", &CaseAnisotropicFootprint },
    { "moments", "non_diagonal_footprint", &CaseNonDiagonalFootprint },
    { "moments", "rank_one_footprint", &CaseRankOneFootprint },
    { "moments", "zero_footprint_deterministic", &CaseZeroFootprintDeterministic },
    { "moments", "invalid_covariance", &CaseInvalidCovariance },
    { "moments", "output_bias", &CaseOutputBias },
    // graph
    { "graph", "shared_source_two_paths", &CaseSharedSourceTwoPaths },
    { "graph", "product_generation", &CaseProductGeneration },
    { "graph", "same_source_multiply", &CaseSameSourceMultiply },
    { "graph", "fractal_octave_cancellation", &CaseFractalOctaveCancellation },
    { "graph", "fractal_octave_reinforcement", &CaseFractalOctaveReinforcement },
    { "graph", "term_limit_rejection", &CaseTermLimitRejection },
    { "graph", "unsupported_and_invalid_graphs", &CaseUnsupportedAndInvalidGraphs },
    { "graph", "domain_rotate_yaw", &CaseDomainRotateYaw },
    { "graph", "domain_axis_scale_and_offset", &CaseDomainAxisScaleAndOffset },
    { "graph", "source_graph_freed", &CaseSourceGraphFreed },
    { "graph", "source_not_modified", &CaseSourceNotModified },
    { "graph", "fractal_correlation", &CaseFractalCorrelation },
    { "graph", "shared_subgraph_compiles_once", &CaseSharedSubgraphCompilesOnce },
    { "graph", "overflow_rejection", &CaseOverflowRejection },
};

const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[0] );
