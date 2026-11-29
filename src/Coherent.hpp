/*------------------------------------------------------------------------------

   MiniLight C++ : minimal global illumination renderer
   Harrison Ainsworth / HXA7241 : 2006-2011, 2013

   http://www.hxa.name/minilight

------------------------------------------------------------------------------*/


#ifndef Coherent_h
#define Coherent_h


#include <complex>
#include <cstddef>
#include <map>
#include <vector>

#include "Vector3f.hpp"


#include "hxa7241_minilight.hpp"
namespace hxa7241_minilight
{


/**
 * Scalar, vacuum, coherent geometric optics preview.<br/><br/>
 *
 * A camera ray is followed through ideal mirrors, two-port splitters, and
 * single-sided coherent emitters. Every geometric branch carries a complex
 * amplitude for each spectral line. Branches that end on sources of the same
 * coherence group are summed as complex amplitudes; different groups and
 * different lines add as intensities. No diffraction, polarization, or
 * diffuse wave model is included.<br/><br/>
 *
 * Lengths and wavelengths are in the same world-length unit. Every scene
 * query is the ordinary Scene/SpatialIndex/Triangle nearest-hit query.
 */
struct SpectralLine
{
   real64   wavelength = 1.0;
   Vector3f sensor;
};


enum class OpticalKind
{
   Absorb,
   Mirror,
   Splitter,
   Source
};


struct OpticalSurface
{
   OpticalKind        kind = OpticalKind::Absorb;
   real64             reflectance = 1.0;
   real64             phase = 0.0;
   int                coherence_group = 0;
   std::vector<real64> intensity;
};


struct CoherentConfig
{
   std::vector<SpectralLine>    lines;
   std::vector<OpticalSurface>  surfaces;
   unsigned                     max_events = 12;
   std::size_t                  max_states = 100000;
};


struct CoherentResult
{
   Vector3f radiance;

   // per coherence group: complex field per spectral line
   std::map<int, std::vector<std::complex<double>>> fields;

   std::size_t queries = 0;
   std::size_t terminal_paths = 0;
   std::size_t truncated_paths = 0;
};


/**
 * Coherent geometry tracer.<br/><br/>
 *
 * Holds a copy of the configuration and refers to the Scene, which must
 * outlive it and must not change. Triangle material is identified by the
 * pointer returned by Scene::getIntersection through a map built once at
 * construction.<br/><br/>
 *
 * trace() is const and keeps all traversal state local, so repeated or
 * interleaved traces never accumulate old fields or counts.
 */
class CoherentTracer
{
/// standard object services ---------------------------------------------------
public:
            CoherentTracer( const Scene&,
                            const CoherentConfig& );

// use defaults
//         ~CoherentTracer();
//          CoherentTracer( const CoherentTracer& );
// CoherentTracer& operator=( const CoherentTracer& );


/// queries --------------------------------------------------------------------
           CoherentResult trace( const Vector3f& origin,
                                const Vector3f& direction )             const;


/// implementation -------------------------------------------------------------
private:
           void traceBranch( CoherentResult&                        result,
                             const Vector3f&                        origin,
                             const Vector3f&                        direction,
                             const void*                            lastHit,
                             unsigned                               events,
                             const std::vector<std::complex<double>>&
                                                                    amplitude ) const;


/// fields ---------------------------------------------------------------------
private:
   const Scene*                                 pScene_m;
   std::vector<SpectralLine>                    lines_m;
   std::vector<OpticalSurface>                  surfaces_m;
   std::map<const Triangle*, int>               surfaceIndex_m;
   unsigned                                     maxEvents_m;
   std::size_t                                  maxStates_m;
};


}//namespace




#endif//Coherent_h
