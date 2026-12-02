#include <FastNoise/GaussianTexture2D.h>

#include <FastNoise/Metadata.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace FastNoise
{
    namespace
    {
        struct Complex
        {
            double re = 0.0;
            double im = 0.0;
        };

        struct Frequency
        {
            double kx = 0.0;
            double ky = 0.0;

            bool operator<( const Frequency& rhs ) const
            {
                if( kx < rhs.kx )
                {
                    return true;
                }
                if( rhs.kx < kx )
                {
                    return false;
                }
                return ky < rhs.ky;
            }
        };

        // A real 2D function expressed as a finite sum of complex exponentials,
        // f(x,y) = sum_k c_k * exp(i * (kx * x + ky * y)). Frequencies are keyed by their
        // exact double values, so equal frequencies merge while nearby frequencies do not.
        using Spectrum = std::map<Frequency, Complex>;

        constexpr size_t kMaxTermsLimit = 4096;

        static bool IsFinite( double value )
        {
            return std::isfinite( value );
        }

        static void ValidateNodeSlots( const NodeData& node )
        {
            if( !node.metadata )
            {
                throw std::invalid_argument( "GaussianTexture2D: NodeData has no metadata" );
            }

            if( node.variables.size() != node.metadata->memberVariables.size() ||
                node.nodeLookups.size() != node.metadata->memberNodeLookups.size() ||
                node.hybrids.size() != node.metadata->memberHybrids.size() )
            {
                throw std::invalid_argument( "GaussianTexture2D: NodeData slot length does not match metadata" );
            }

            // Every float parameter and hybrid constant of a compiled node must be finite.
            for( size_t i = 0; i < node.variables.size(); i++ )
            {
                if( node.metadata->memberVariables[i].type == Metadata::MemberVariable::EFloat &&
                    !IsFinite( (double)node.variables[i].f ) )
                {
                    throw std::invalid_argument( "GaussianTexture2D: non-finite parameter \"" + std::string( node.metadata->memberVariables[i].name ) + "\"" );
                }
            }

            for( size_t i = 0; i < node.hybrids.size(); i++ )
            {
                if( !IsFinite( (double)node.hybrids[i].second ) )
                {
                    throw std::invalid_argument( "GaussianTexture2D: non-finite hybrid \"" + std::string( node.metadata->memberHybrids[i].name ) + "\"" );
                }
            }
        }

        static int FindVariableIndex( const Metadata& metadata, const char* name, int dimensionIdx )
        {
            for( size_t i = 0; i < metadata.memberVariables.size(); i++ )
            {
                const Metadata::MemberVariable& member = metadata.memberVariables[i];
                if( member.dimensionIdx == dimensionIdx && std::strcmp( member.name, name ) == 0 )
                {
                    return (int)i;
                }
            }
            return -1;
        }

        static int FindNodeLookupIndex( const Metadata& metadata, const char* name, int dimensionIdx )
        {
            for( size_t i = 0; i < metadata.memberNodeLookups.size(); i++ )
            {
                const Metadata::MemberNodeLookup& member = metadata.memberNodeLookups[i];
                if( member.dimensionIdx == dimensionIdx && std::strcmp( member.name, name ) == 0 )
                {
                    return (int)i;
                }
            }
            return -1;
        }

        static int FindHybridIndex( const Metadata& metadata, const char* name, int dimensionIdx )
        {
            for( size_t i = 0; i < metadata.memberHybrids.size(); i++ )
            {
                const Metadata::MemberHybrid& member = metadata.memberHybrids[i];
                if( member.dimensionIdx == dimensionIdx && std::strcmp( member.name, name ) == 0 )
                {
                    return (int)i;
                }
            }
            return -1;
        }

        static double FloatVariable( const NodeData& node, const char* name, int dimensionIdx = -1 )
        {
            int index = FindVariableIndex( *node.metadata, name, dimensionIdx );
            if( index < 0 )
            {
                throw std::invalid_argument( "GaussianTexture2D: missing metadata variable \"" + std::string( name ) + "\"" );
            }

            double value = (double)node.variables[(size_t)index].f;
            if( !IsFinite( value ) )
            {
                throw std::invalid_argument( "GaussianTexture2D: non-finite variable \"" + std::string( name ) + "\"" );
            }
            return value;
        }

        static int IntVariable( const NodeData& node, const char* name )
        {
            int index = FindVariableIndex( *node.metadata, name, -1 );
            if( index < 0 )
            {
                throw std::invalid_argument( "GaussianTexture2D: missing metadata variable \"" + std::string( name ) + "\"" );
            }
            return node.variables[(size_t)index].i;
        }

        static const std::pair<NodeData*, float>& HybridMember( const NodeData& node, const char* name, int dimensionIdx = -1 )
        {
            int index = FindHybridIndex( *node.metadata, name, dimensionIdx );
            if( index < 0 )
            {
                throw std::invalid_argument( "GaussianTexture2D: missing metadata hybrid \"" + std::string( name ) + "\"" );
            }
            return node.hybrids[(size_t)index];
        }

        static double ConstantHybrid( const NodeData& node, const char* name, int dimensionIdx = -1 )
        {
            const std::pair<NodeData*, float>& hybrid = HybridMember( node, name, dimensionIdx );
            if( hybrid.first )
            {
                throw std::invalid_argument( "GaussianTexture2D: hybrid \"" + std::string( name ) + "\" must be a constant" );
            }

            double value = (double)hybrid.second;
            if( !IsFinite( value ) )
            {
                throw std::invalid_argument( "GaussianTexture2D: non-finite hybrid \"" + std::string( name ) + "\"" );
            }
            return value;
        }

        static const NodeData* SourceLookup( const NodeData& node, const char* name, int dimensionIdx = -1 )
        {
            int index = FindNodeLookupIndex( *node.metadata, name, dimensionIdx );
            if( index < 0 )
            {
                throw std::invalid_argument( "GaussianTexture2D: missing metadata source \"" + std::string( name ) + "\"" );
            }

            const NodeData* source = node.nodeLookups[(size_t)index];
            if( !source )
            {
                throw std::invalid_argument( "GaussianTexture2D: missing source \"" + std::string( name ) + "\"" );
            }
            return source;
        }

        static bool HasHybridNode( const NodeData& node, const char* name, int dimensionIdx = -1 )
        {
            int index = FindHybridIndex( *node.metadata, name, dimensionIdx );
            return index >= 0 && node.hybrids[(size_t)index].first != nullptr;
        }

        static Complex Multiply( const Complex& a, const Complex& b )
        {
            return { a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re };
        }

        static void AddTerm( Spectrum& spectrum, double kx, double ky, const Complex& value )
        {
            if( !IsFinite( kx ) || !IsFinite( ky ) )
            {
                throw std::overflow_error( "GaussianTexture2D: frequency overflow" );
            }

            Complex& destination = spectrum[Frequency{ kx, ky }];
            destination.re += value.re;
            destination.im += value.im;
        }

        // Merge and drop exact zero coefficients, then enforce the per-node term limit.
        static void Finalise( Spectrum& spectrum, size_t maxTerms )
        {
            for( auto it = spectrum.begin(); it != spectrum.end(); )
            {
                const Complex& value = it->second;
                if( !IsFinite( value.re ) || !IsFinite( value.im ) )
                {
                    throw std::overflow_error( "GaussianTexture2D: coefficient overflow" );
                }

                if( value.re == 0.0 && value.im == 0.0 )
                {
                    it = spectrum.erase( it );
                }
                else
                {
                    ++it;
                }
            }

            if( spectrum.size() > maxTerms )
            {
                throw std::length_error( "GaussianTexture2D: compiled node exceeds maxTerms" );
            }
        }

        // Evaluate f(A * p + t) for a term of f, where source input is
        // (a*x + b*y + tx, c*x + d*y + ty). A frequency maps through A^T and the
        // coefficient gains the phase exp(i * k . t).
        static Spectrum AffineTransform( const Spectrum& source, double a, double b, double c, double d, double tx, double ty )
        {
            Spectrum result;

            for( const auto& entry : source )
            {
                const double kx = entry.first.kx;
                const double ky = entry.first.ky;

                double newKx = a * kx + c * ky;
                double newKy = b * kx + d * ky;
                if( !IsFinite( newKx ) || !IsFinite( newKy ) )
                {
                    throw std::overflow_error( "GaussianTexture2D: transformed frequency overflow" );
                }

                double phase = kx * tx + ky * ty;
                Complex factor{ 1.0, 0.0 };
                if( phase != 0.0 )
                {
                    if( !IsFinite( phase ) )
                    {
                        throw std::overflow_error( "GaussianTexture2D: domain offset phase overflow" );
                    }
                    factor = { std::cos( phase ), std::sin( phase ) };
                }

                AddTerm( result, newKx, newKy, Multiply( entry.second, factor ) );
            }

            return result;
        }

        static void AddSpectrum( Spectrum& destination, const Spectrum& source, double scale = 1.0 )
        {
            for( const auto& entry : source )
            {
                AddTerm( destination, entry.first.kx, entry.first.ky,
                    Complex{ entry.second.re * scale, entry.second.im * scale } );
            }
        }

        static Spectrum MultiplySpectrum( const Spectrum& lhs, const Spectrum& rhs )
        {
            Spectrum result;

            for( const auto& left : lhs )
            {
                for( const auto& right : rhs )
                {
                    AddTerm( result, left.first.kx + right.first.kx, left.first.ky + right.first.ky,
                        Multiply( left.second, right.second ) );
                }
            }

            return result;
        }

        class Compiler
        {
        public:
            explicit Compiler( size_t maxTerms ) :
                mMaxTerms( maxTerms )
            {
            }

            Spectrum Compile( const NodeData& node )
            {
                if( !node.metadata )
                {
                    throw std::invalid_argument( "GaussianTexture2D: NodeData has no metadata" );
                }

                auto cached = mCache.find( &node );
                if( cached != mCache.end() )
                {
                    return cached->second;
                }

                if( mActive.find( &node ) != mActive.end() )
                {
                    throw std::invalid_argument( "GaussianTexture2D: reachable cycle in NodeData graph" );
                }

                ValidateNodeSlots( node );
                mActive.insert( &node );

                Spectrum spectrum = Build( node );

                Finalise( spectrum, mMaxTerms );

                mActive.erase( &node );
                auto inserted = mCache.emplace( &node, std::move( spectrum ) );
                return inserted.first->second;
            }

        private:
            Spectrum Build( const NodeData& node )
            {
                const std::string name = node.metadata->name;

                if( name == "Constant" )
                {
                    Spectrum spectrum;
                    AddTerm( spectrum, 0.0, 0.0, Complex{ FloatVariable( node, "Value" ), 0.0 } );
                    return spectrum;
                }

                if( name == "SineWave" )
                {
                    return BuildSineWave( node );
                }

                if( name == "Add" )
                {
                    return BuildAdd( node );
                }

                if( name == "Multiply" )
                {
                    return BuildMultiply( node );
                }

                if( name == "DomainScale" )
                {
                    double scale = FloatVariable( node, "Scaling" );
                    return AffineTransform( Compile( *SourceLookup( node, "Source" ) ), scale, 0.0, 0.0, scale, 0.0, 0.0 );
                }

                if( name == "DomainAxisScale" )
                {
                    double scaleX = FloatVariable( node, "Scaling", 0 );
                    double scaleY = FloatVariable( node, "Scaling", 1 );
                    return AffineTransform( Compile( *SourceLookup( node, "Source" ) ), scaleX, 0.0, 0.0, scaleY, 0.0, 0.0 );
                }

                if( name == "DomainOffset" )
                {
                    double offsetX = ConstantHybrid( node, "Offset", 0 );
                    double offsetY = ConstantHybrid( node, "Offset", 1 );
                    return AffineTransform( Compile( *SourceLookup( node, "Source" ) ), 1.0, 0.0, 0.0, 1.0, offsetX, offsetY );
                }

                if( name == "DomainRotate" )
                {
                    return BuildDomainRotate( node );
                }

                if( name == "FractalFBm" )
                {
                    return BuildFractalFBm( node );
                }

                throw std::invalid_argument( "GaussianTexture2D: unsupported node type \"" + name + "\"" );
            }

            Spectrum BuildSineWave( const NodeData& node )
            {
                double scale = FloatVariable( node, "Feature Scale" );
                if( scale == 0.0 )
                {
                    throw std::invalid_argument( "GaussianTexture2D: SineWave Feature Scale must be nonzero" );
                }

                double outputMin = FloatVariable( node, "Output Min" );
                double outputMax = FloatVariable( node, "Output Max" );

                double frequency = 1.0 / scale;
                if( !IsFinite( frequency ) )
                {
                    throw std::overflow_error( "GaussianTexture2D: SineWave frequency overflow" );
                }

                double amplitude = ( outputMax - outputMin ) / 2.0;
                double constant = outputMin + amplitude;

                Spectrum spectrum;

                if( constant != 0.0 )
                {
                    AddTerm( spectrum, 0.0, 0.0, Complex{ constant, 0.0 } );
                }

                if( amplitude != 0.0 )
                {
                    // sin( fx x ) * sin( fy y ) = 1/2 cos( fx x - fy y ) - 1/2 cos( fx x + fy y )
                    double quarter = amplitude / 4.0;
                    AddTerm( spectrum, frequency, -frequency, Complex{ quarter, 0.0 } );
                    AddTerm( spectrum, -frequency, frequency, Complex{ quarter, 0.0 } );
                    AddTerm( spectrum, frequency, frequency, Complex{ -quarter, 0.0 } );
                    AddTerm( spectrum, -frequency, -frequency, Complex{ -quarter, 0.0 } );
                }

                return spectrum;
            }

            Spectrum BuildAdd( const NodeData& node )
            {
                const Spectrum lhs = Compile( *SourceLookup( node, "LHS" ) );
                const std::pair<NodeData*, float>& rhs = HybridMember( node, "RHS" );

                Spectrum result = lhs;

                if( rhs.first )
                {
                    AddSpectrum( result, Compile( *rhs.first ) );
                }
                else
                {
                    double value = (double)rhs.second;
                    if( !IsFinite( value ) )
                    {
                        throw std::invalid_argument( "GaussianTexture2D: non-finite hybrid \"RHS\"" );
                    }
                    // A constant is a zero frequency term; a zero still needs to fold into
                    // the existing zero frequency coefficient rather than be discarded.
                    AddTerm( result, 0.0, 0.0, Complex{ value, 0.0 } );
                }

                return result;
            }

            Spectrum BuildMultiply( const NodeData& node )
            {
                const Spectrum lhs = Compile( *SourceLookup( node, "LHS" ) );
                const std::pair<NodeData*, float>& rhs = HybridMember( node, "RHS" );

                if( rhs.first )
                {
                    return MultiplySpectrum( lhs, Compile( *rhs.first ) );
                }

                double value = (double)rhs.second;
                if( !IsFinite( value ) )
                {
                    throw std::invalid_argument( "GaussianTexture2D: non-finite hybrid \"RHS\"" );
                }

                Spectrum result;
                AddSpectrum( result, lhs, value );
                return result;
            }

            Spectrum BuildDomainRotate( const NodeData& node )
            {
                double yaw = FloatVariable( node, "Yaw" );
                double pitch = FloatVariable( node, "Pitch" );
                double roll = FloatVariable( node, "Roll" );

                if( pitch != 0.0 || roll != 0.0 )
                {
                    throw std::invalid_argument( "GaussianTexture2D: DomainRotate only supports yaw when pitch and roll are zero" );
                }

                if( !IsFinite( yaw ) )
                {
                    throw std::invalid_argument( "GaussianTexture2D: non-finite yaw" );
                }

                double cosine = std::cos( yaw );
                double sine = std::sin( yaw );

                // Matches the 2D fast path: x' = x * cos - y * sin, y' = x * sin + y * cos
                return AffineTransform( Compile( *SourceLookup( node, "Source" ) ),
                    cosine, -sine, sine, cosine, 0.0, 0.0 );
            }

            Spectrum BuildFractalFBm( const NodeData& node )
            {
                const Spectrum source = Compile( *SourceLookup( node, "Source" ) );

                // Explicit source nodes override constants; only a constant gain is supported.
                if( HasHybridNode( node, "Gain" ) )
                {
                    throw std::invalid_argument( "GaussianTexture2D: FractalFBm gain must be a constant" );
                }

                double gain = ConstantHybrid( node, "Gain" );

                if( HasHybridNode( node, "Weighted Strength" ) )
                {
                    throw std::invalid_argument( "GaussianTexture2D: FractalFBm weighted strength must be a zero constant" );
                }
                if( ConstantHybrid( node, "Weighted Strength" ) != 0.0 )
                {
                    throw std::invalid_argument( "GaussianTexture2D: FractalFBm weighted strength must be zero" );
                }

                int octaves = IntVariable( node, "Octaves" );
                if( octaves < 1 || octaves > 8 )
                {
                    throw std::invalid_argument( "GaussianTexture2D: FractalFBm octaves must be between 1 and 8" );
                }

                double lacunarity = FloatVariable( node, "Lacunarity" );

                Spectrum result;
                double positionScale = 1.0;
                double amplitude = 1.0;

                for( int octave = 0; octave < octaves; octave++ )
                {
                    if( octave > 0 )
                    {
                        positionScale *= lacunarity;
                        if( !IsFinite( positionScale ) )
                        {
                            throw std::overflow_error( "GaussianTexture2D: fractal position scale overflow" );
                        }

                        amplitude *= gain;
                        if( !IsFinite( amplitude ) )
                        {
                            throw std::overflow_error( "GaussianTexture2D: fractal amplitude overflow" );
                        }
                    }

                    if( amplitude == 0.0 )
                    {
                        continue;
                    }

                    Spectrum octaveSpectrum = AffineTransform( source, positionScale, 0.0, 0.0, positionScale, 0.0, 0.0 );
                    AddSpectrum( result, octaveSpectrum, amplitude );
                }

                return result;
            }

            size_t mMaxTerms;
            std::unordered_map<const NodeData*, Spectrum> mCache;
            std::unordered_set<const NodeData*> mActive;
        };

        static bool ValidateCovariance( double cxx, double cxy, double cyy )
        {
            if( !IsFinite( cxx ) || !IsFinite( cxy ) || !IsFinite( cyy ) )
            {
                return false;
            }
            if( cxx < 0.0 || cyy < 0.0 )
            {
                return false;
            }

            long double det = (long double)cxx * (long double)cyy - (long double)cxy * (long double)cxy;
            if( det < 0.0L )
            {
                long double scale = std::fabs( (long double)cxx * (long double)cyy ) + std::fabs( (long double)cxy * (long double)cxy );
                long double tolerance = 128.0L * (long double)std::numeric_limits<double>::epsilon() * scale;
                if( -det > tolerance )
                {
                    return false;
                }
            }

            return true;
        }

        struct LongComplex
        {
            long double re = 0.0L;
            long double im = 0.0L;
        };

        static long double GaussianQuadratic( long double cxx, long double cxy, long double cyy, long double kx, long double ky )
        {
            long double result = 0.0L;
            if( cxx != 0.0L )
            {
                result += cxx * kx * kx;
            }
            if( cyy != 0.0L )
            {
                result += cyy * ky * ky;
            }
            if( cxy != 0.0L )
            {
                result += 2.0L * cxy * kx * ky;
            }
            return result;
        }
    } // namespace

    struct GaussianTexture2D::Data
    {
        std::vector<std::pair<Frequency, Complex>> terms;
    };

    GaussianTexture2D::GaussianTexture2D() = default;
    GaussianTexture2D::~GaussianTexture2D() = default;
    GaussianTexture2D::GaussianTexture2D( const GaussianTexture2D& ) = default;
    GaussianTexture2D::GaussianTexture2D( GaussianTexture2D&& ) noexcept = default;
    GaussianTexture2D& GaussianTexture2D::operator=( const GaussianTexture2D& ) = default;
    GaussianTexture2D& GaussianTexture2D::operator=( GaussianTexture2D&& ) noexcept = default;

    GaussianTexture2D::GaussianTexture2D( std::shared_ptr<const Data> data ) :
        mData( std::move( data ) )
    {
    }

    GaussianTexture2D GaussianTexture2D::Compile( const NodeData& root, std::size_t maxTerms )
    {
        if( maxTerms < 1 || maxTerms > kMaxTermsLimit )
        {
            throw std::invalid_argument( "GaussianTexture2D: maxTerms must be between 1 and 4096" );
        }

        Compiler compiler( maxTerms );
        Spectrum spectrum = compiler.Compile( root );

        auto data = std::make_shared<Data>();
        data->terms.reserve( spectrum.size() );
        for( auto& entry : spectrum )
        {
            data->terms.emplace_back( entry.first, entry.second );
        }

        return GaussianTexture2D( std::move( data ) );
    }

    GaussianMoments2D GaussianTexture2D::Evaluate( double x, double y, double cxx, double cxy, double cyy ) const
    {
        if( !mData )
        {
            throw std::invalid_argument( "GaussianTexture2D: Evaluate called on an uncompiled object" );
        }

        if( !IsFinite( x ) || !IsFinite( y ) )
        {
            throw std::invalid_argument( "GaussianTexture2D: non-finite evaluation position" );
        }

        if( !ValidateCovariance( cxx, cxy, cyy ) )
        {
            throw std::invalid_argument( "GaussianTexture2D: covariance must be finite and positive semi-definite" );
        }

        const long double lx = (long double)x;
        const long double ly = (long double)y;
        const long double lcxx = (long double)cxx;
        const long double lcxy = (long double)cxy;
        const long double lcyy = (long double)cyy;

        LongComplex mean{ 0.0L, 0.0L };

        // Locate the zero-frequency coefficient, which carries the function's constant
        // bias. It is removed before the variance accumulation to avoid cancellation.
        size_t zeroIndex = mData->terms.size();
        for( size_t i = 0; i < mData->terms.size(); i++ )
        {
            if( mData->terms[i].first.kx == 0.0 && mData->terms[i].first.ky == 0.0 )
            {
                zeroIndex = i;
                break;
            }
        }

        for( const auto& term : mData->terms )
        {
            const long double kx = (long double)term.first.kx;
            const long double ky = (long double)term.first.ky;
            const Complex& coefficient = term.second;

            long double q = GaussianQuadratic( lcxx, lcxy, lcyy, kx, ky );
            long double decay = std::exp( -0.5L * q );
            if( decay == 0.0L )
            {
                continue;
            }

            long double phase = kx * lx + ky * ly;
            if( !std::isfinite( phase ) )
            {
                throw std::overflow_error( "GaussianTexture2D: evaluation phase overflow" );
            }

            long double cosine = std::cos( phase );
            long double sine = std::sin( phase );

            long double valueRe = (long double)coefficient.re * cosine - (long double)coefficient.im * sine;
            long double valueIm = (long double)coefficient.re * sine + (long double)coefficient.im * cosine;

            mean.re += valueRe * decay;
            mean.im += valueIm * decay;
        }

        // Var[f] = E[(f - mean)^2]. Represent f - mean by subtracting the mean from the
        // zero-frequency coefficient, or adding a zero-frequency -mean term if the
        // spectrum has none, then expand the square. This retains every cross term
        // between frequencies and avoids subtracting two nearly equal large numbers.
        std::vector<LongComplex> varianceCoefficients;
        varianceCoefficients.reserve( mData->terms.size() + 1 );
        for( const auto& term : mData->terms )
        {
            varianceCoefficients.push_back( LongComplex{ (long double)term.second.re, (long double)term.second.im } );
        }

        if( zeroIndex < varianceCoefficients.size() )
        {
            varianceCoefficients[zeroIndex].re -= mean.re;
            varianceCoefficients[zeroIndex].im -= mean.im;
        }
        else
        {
            zeroIndex = varianceCoefficients.size();
            varianceCoefficients.push_back( LongComplex{ -mean.re, -mean.im } );
        }

        const size_t varianceCount = varianceCoefficients.size();
        LongComplex varianceSum{ 0.0L, 0.0L };

        for( size_t i = 0; i < varianceCount; i++ )
        {
            const long double kxi = i < mData->terms.size() ? (long double)mData->terms[i].first.kx : 0.0L;
            const long double kyi = i < mData->terms.size() ? (long double)mData->terms[i].first.ky : 0.0L;

            long double aRe = varianceCoefficients[i].re;
            long double aIm = varianceCoefficients[i].im;

            for( size_t j = 0; j < varianceCount; j++ )
            {
                const long double kxj = j < mData->terms.size() ? (long double)mData->terms[j].first.kx : 0.0L;
                const long double kyj = j < mData->terms.size() ? (long double)mData->terms[j].first.ky : 0.0L;

                long double kx = kxi + kxj;
                long double ky = kyi + kyj;

                long double q = GaussianQuadratic( lcxx, lcxy, lcyy, kx, ky );
                long double decay = std::exp( -0.5L * q );
                if( decay == 0.0L )
                {
                    continue;
                }

                long double phase = kx * lx + ky * ly;
                if( !std::isfinite( phase ) )
                {
                    throw std::overflow_error( "GaussianTexture2D: evaluation phase overflow" );
                }

                long double cosine = std::cos( phase );
                long double sine = std::sin( phase );

                long double factorRe = cosine * decay;
                long double factorIm = sine * decay;

                long double bRe = varianceCoefficients[j].re;
                long double bIm = varianceCoefficients[j].im;

                LongComplex product;
                product.re = aRe * bRe - aIm * bIm;
                product.im = aRe * bIm + aIm * bRe;

                varianceSum.re += product.re * factorRe - product.im * factorIm;
                varianceSum.im += product.re * factorIm + product.im * factorRe;
            }
        }

        // The second moment follows from the exact identity E[f^2] = Var[f] + E[f]^2.
        long double secondValue = varianceSum.re + mean.re * mean.re;

        if( !std::isfinite( mean.re ) || !std::isfinite( mean.im ) ||
            !std::isfinite( varianceSum.re ) || !std::isfinite( varianceSum.im ) ||
            !std::isfinite( secondValue ) )
        {
            throw std::overflow_error( "GaussianTexture2D: evaluation overflow" );
        }

        long double meanValue = mean.re;

        if( meanValue < -(long double)std::numeric_limits<double>::max() || meanValue > (long double)std::numeric_limits<double>::max() ||
            secondValue < -(long double)std::numeric_limits<double>::max() || secondValue > (long double)std::numeric_limits<double>::max() )
        {
            throw std::overflow_error( "GaussianTexture2D: evaluation result does not fit in double" );
        }

        long double variance = varianceSum.re;

        // A zero covariance makes X deterministic, so the variance is exactly zero and
        // the second moment is exactly the square of the point value.
        if( cxx == 0.0 && cxy == 0.0 && cyy == 0.0 )
        {
            secondValue = meanValue * meanValue;
            variance = 0.0L;
        }
        else if( variance < 0.0L )
        {
            // Only a rounding-sized negative value may be clamped; a materially negative
            // variance indicates numerical failure.
            long double magnitude = std::fabs( secondValue ) + meanValue * meanValue + 1.0L;
            long double tolerance = 128.0L * (long double)std::numeric_limits<double>::epsilon() * magnitude;
            if( -variance <= tolerance )
            {
                variance = 0.0L;
            }
            else
            {
                throw std::overflow_error( "GaussianTexture2D: variance lost all precision" );
            }
        }

        GaussianMoments2D result;
        result.mean = (double)meanValue;
        result.second_moment = (double)secondValue;
        result.variance = (double)variance;

        if( !std::isfinite( result.mean ) || !std::isfinite( result.second_moment ) || !std::isfinite( result.variance ) )
        {
            throw std::overflow_error( "GaussianTexture2D: evaluation result is not finite" );
        }

        return result;
    }
} // namespace FastNoise
