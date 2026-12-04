/*------------------------------------------------------------------------------

   MiniLight C++ : coherent geometric optics preview
   Scalar, vacuum, finite spectral lines; no diffraction or polarization.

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
   class Scene;


/**
 * One spectral line of the coherent preview.<br/><br/>
 *
 * wavelength is a world-length unit; sensor is the non-negative linear RGB
 * response from this line's intensity.
 */
struct SpectralLine
{
   double   wavelength = 1.0;
   Vector3f sensor;
};


/**
 * Optical behaviour of one triangle.
 *
 * intensity is only used by Source (length == spectral line count); phase is
 * radians; reflectance applies to Mirror/Splitter. coherence_group selects
 * which Source emissions may interfere (Sources only).
 */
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
   double             reflectance = 1.0;
   double             phase = 0.0;
   int                coherence_group = 0;
   std::vector<double> intensity;
};


struct CoherentConfig
{
   std::vector<SpectralLine>  lines;
   std::vector<OpticalSurface> surfaces;
   unsigned                   max_events = 12;
   std::size_t                max_states = 100000;
};


/**
 * Per-trace result: assembled radiance, per-group/per-line complex fields,
 * and the actual query/termination/truncation counts.
 */
struct CoherentResult
{
   Vector3f radiance;
   std::map<int, std::vector<std::complex<double> > > fields;
   std::size_t queries = 0;
   std::size_t terminal_paths = 0;
   std::size_t truncated_paths = 0;
};


/**
 * Coherent geometric-optics tracer.
 *
 * Uses the original Scene/SpatialIndex/Triangle nearest-intersection query. A
 * geometric branch carries every spectral line at once; fields are summed
 * within a coherence group, and only intensities are summed across groups and
 * lines.
 *
 * Holds its own validated copy of the config; the referenced Scene must outlive
 * this object and must not change while it is in use.
 */
class CoherentTracer
{
/// standard object services ---------------------------------------------------
public:
            CoherentTracer( const Scene&          scene,
                            const CoherentConfig& config );

// use defaults
//         ~CoherentTracer();
//          CoherentTracer( const CoherentTracer& );
// CoherentTracer& operator=( const CoherentTracer& );


/// queries --------------------------------------------------------------------
   CoherentResult trace( const Vector3f& origin,
                         const Vector3f& direction )                    const;


/// fields ---------------------------------------------------------------------
private:
   const Scene*                                             pScene_m;
   CoherentConfig                                           config_m;
   // triangle pointer -> surface index, built once at construction
   std::map<const Triangle*, std::size_t>                   triangleToSurface_m;
};


}//namespace




#endif//Coherent_h
