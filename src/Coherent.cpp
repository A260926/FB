/*------------------------------------------------------------------------------

   MiniLight C++ : coherent geometric optics preview
   Scalar, vacuum, finite spectral lines; no diffraction or polarization.

------------------------------------------------------------------------------*/


#include <cmath>
#include <complex>
#include <stdexcept>
#include <vector>

#include "Scene.hpp"

#include "Coherent.hpp"


using namespace hxa7241_minilight;




/// constants ------------------------------------------------------------------

namespace
{
   // Smallest non-zero branch coefficient: only a coefficient that is identically
   // zero (e.g. reflectance 0 or 1) suppresses its branch. The tolerance merely
   // guards conversion to an exact zero and is far below any legal coefficient
   // magnitude for the supported inputs.
   const double COEFFICIENT_ZERO_EPSILON = 1.0e-300;

   // propagation phase is wrapped per segment with fmod, so the accumulated
   // angle never leaves about [-pi, pi]. This keeps every sin/cos argument small.
   const double TWO_PI = 6.283185307179586476925286766559;

   inline bool isFinite( const double v )
   {
      return std::isfinite( v );
   }

   inline bool isFinite( const Vector3f& v )
   {
      return isFinite( v[0] ) && isFinite( v[1] ) && isFinite( v[2] );
   }
}




/// types ----------------------------------------------------------------------

namespace
{
   // One geometric branch carries every spectral line at once.
   typedef std::complex<double> Complex;

   struct PathState
   {
      Vector3f              origin;
      Vector3f              direction;
      const Triangle*       lastHit;
      unsigned              events;         // surfaces hit so far along the chain
      std::vector<Complex>  amplitudes;     // per spectral line
   };
}




/// helpers --------------------------------------------------------------------

namespace
{
   void validateConfig
   (
      const CoherentConfig& config
   )
   {
      const std::size_t lineCount = config.lines.size();
      if( (lineCount < 1) | (lineCount > 16) )
      {
         throw std::invalid_argument(
            "CoherentConfig: spectral line count must be in 1..16" );
      }

      for( std::size_t l = 0;  l < lineCount;  ++l )
      {
         const SpectralLine& line = config.lines[l];
         if( !isFinite(line.wavelength) | (line.wavelength <= 0.0) )
         {
            throw std::invalid_argument(
               "CoherentConfig: wavelength must be finite and positive" );
         }
         if( !isFinite(line.sensor) )
         {
            throw std::invalid_argument(
               "CoherentConfig: sensor must be finite" );
         }
         for( int c = 0;  c < 3;  ++c )
         {
            if( line.sensor[c] < 0.0 )
            {
               throw std::invalid_argument(
                  "CoherentConfig: sensor must be non-negative" );
            }
         }
      }

      if( config.max_events < 1 )
      {
         throw std::invalid_argument(
            "CoherentConfig: max_events must be at least 1" );
      }
      if( config.max_events > 32 )
      {
         throw std::invalid_argument(
            "CoherentConfig: max_events must be at most 32" );
      }
      if( config.max_states < 1 )
      {
         throw std::invalid_argument(
            "CoherentConfig: max_states must be at least 1" );
      }

      for( std::size_t s = 0;  s < config.surfaces.size();  ++s )
      {
         const OpticalSurface& surface = config.surfaces[s];
         if( !isFinite(surface.phase) )
         {
            throw std::invalid_argument(
               "CoherentConfig: phase must be finite" );
         }

         switch( surface.kind )
         {
         case OpticalKind::Absorb:
         case OpticalKind::Source:
            break;

         case OpticalKind::Mirror:
         case OpticalKind::Splitter:
            if( !(surface.reflectance >= 0.0) |
                !(surface.reflectance <= 1.0) )
            {
               throw std::invalid_argument(
                  "CoherentConfig: reflectance must be in [0,1]" );
            }
            break;

         default:
            throw std::invalid_argument(
               "CoherentConfig: unknown optical kind" );
         }

         if( surface.kind == OpticalKind::Source )
         {
            if( surface.coherence_group < 0 )
            {
               throw std::invalid_argument(
                  "CoherentConfig: Source coherence_group must be >= 0" );
            }
            if( surface.intensity.size() != lineCount )
            {
               throw std::invalid_argument(
                  "CoherentConfig: Source intensity length must equal line count" );
            }
            for( std::size_t l = 0;  l < lineCount;  ++l )
            {
               const double v = surface.intensity[l];
               if( !isFinite(v) | (v < 0.0) )
               {
                  throw std::invalid_argument(
                     "CoherentConfig: Source intensity must be finite and non-negative" );
               }
            }
         }
         else
         {
            if( !surface.intensity.empty() )
            {
               throw std::invalid_argument(
                  "CoherentConfig: intensity must be empty for non-Source" );
            }
         }
      }
   }


   inline bool hasNonZeroCoefficient( const Complex& coefficient )
   {
      return std::abs( coefficient ) > COEFFICIENT_ZERO_EPSILON;
   }


   // complex unit phasor for a segment length, wrapped to keep arguments small
   inline Complex segmentPhase( const double length, const double wavelength )
   {
      const double angle = std::fmod( TWO_PI * length / wavelength, TWO_PI );
      return Complex( std::cos(angle), std::sin(angle) );
   }


   // complex unit phasor for a user-specified phase (radians)
   inline Complex surfacePhase( const double phase )
   {
      return Complex( std::cos(phase), std::sin(phase) );
   }


   void multiplyLines
   (
      std::vector<Complex>& amplitudes,
      const Complex&        factor
   )
   {
      for( std::size_t l = 0;  l < amplitudes.size();  ++l )
      {
         amplitudes[l] *= factor;
      }
   }
}




/// standard object services ---------------------------------------------------

CoherentTracer::CoherentTracer
(
   const Scene&          scene,
   const CoherentConfig& config
)
 : pScene_m( &scene )
 , config_m( config )
{
   // validate and store an independent copy of the config
   validateConfig( config_m );

   if( config_m.surfaces.size() !=
       static_cast<std::size_t>(scene.getTriangleCount()) )
   {
      throw std::invalid_argument(
         "CoherentConfig: surfaces length must equal triangle count" );
   }

   // build triangle-pointer -> surface-index mapping once, without scanning
   // the scene per event
   for( int32 i = 0;  i < scene.getTriangleCount();  ++i )
   {
      triangleToSurface_m[ &(scene.getTriangle( i )) ] =
         static_cast<std::size_t>(i);
   }
}




/// queries --------------------------------------------------------------------

CoherentResult CoherentTracer::trace
(
   const Vector3f& origin,
   const Vector3f& direction
) const
{
   if( !isFinite(origin) || !isFinite(direction) )
   {
      throw std::invalid_argument(
         "CoherentTracer::trace: origin and direction must be finite" );
   }

   const std::size_t lineCount = config_m.lines.size();

   CoherentResult result;
   result.radiance = Vector3f::ZERO();

   std::vector<PathState> queue;
   queue.reserve( 1024u );

   // scratch amplitude carries, reused across branches
   std::vector<Complex> amplitudes;
   std::vector<Complex> childAmplitudes;

   PathState initial;
   initial.origin    = origin;
   initial.direction = direction;
   initial.lastHit   = 0;
   initial.events    = 0;
   initial.amplitudes.assign( lineCount, Complex( 1.0, 0.0 ) );
   queue.push_back( initial );

   // process branches breadth-first; each geometric branch carries all lines
   for( std::size_t head = 0;  head < queue.size();  ++head )
   {
      const PathState state( queue[head] );

      // one Scene query serves all spectral lines
      if( result.queries >= config_m.max_states )
      {
         throw std::runtime_error(
            "CoherentTracer::trace: max_states budget exhausted" );
      }
      ++result.queries;

      const Triangle* hitObject = 0;
      Vector3f        hitPosition;
      pScene_m->getIntersection( state.origin, state.direction,
         state.lastHit, hitObject, hitPosition );

      // missed the scene: black and terminated
      if( 0 == hitObject )
      {
         continue;
      }

      // identify the surface from the pointer mapping (no scene scan)
      const std::map<const Triangle*, std::size_t>::const_iterator
         found = triangleToSurface_m.find( hitObject );
      if( found == triangleToSurface_m.end() )
      {
         throw std::runtime_error(
            "CoherentTracer::trace: hit triangle has no surface" );
      }
      const OpticalSurface& surface = config_m.surfaces[ found->second ];

      const unsigned events = state.events + 1u;

      // propagation to the real geometric point; one carry for all lines
      amplitudes.assign( state.amplitudes.begin(), state.amplitudes.end() );
      {
         const Vector3f delta( hitPosition - state.origin );
         const double   length = std::sqrt( delta.dot( delta ) );

         for( std::size_t l = 0;  l < lineCount;  ++l )
         {
            amplitudes[l] *= segmentPhase( length, config_m.lines[l].wavelength );
         }
      }

      switch( surface.kind )
      {
      case OpticalKind::Absorb:
         // terminated, no contribution
         continue;

      case OpticalKind::Source:
      {
         // single-sided: only contributes when facing the incoming ray
         const Vector3f normal( hitObject->getNormal() );
         if( state.direction.dot( normal ) < 0.0 )
         {
            // front face reached: count it even for an all-zero source
            ++result.terminal_paths;

            std::vector<Complex>& field =
               result.fields[ surface.coherence_group ];
            if( field.size() != lineCount )
            {
               field.assign( lineCount, Complex( 0.0, 0.0 ) );
            }

            const Complex phase( surfacePhase( surface.phase ) );
            for( std::size_t l = 0;  l < lineCount;  ++l )
            {
               const double  amplitude = std::sqrt( surface.intensity[l] );
               const Complex sourceField( amplitude, 0.0 );

               field[l] += (amplitudes[l] * sourceField * phase);
            }
         }
         // back face: terminated without contribution
         continue;
      }

      case OpticalKind::Mirror:
      {
         const Complex coefficient(
            std::sqrt( surface.reflectance ) * surfacePhase( surface.phase ) );

         // at the event budget the branch is not emitted, but is counted
         if( events >= config_m.max_events )
         {
            if( hasNonZeroCoefficient( coefficient ) )
            {
               ++result.truncated_paths;
            }
            continue;
         }

         if( !hasNonZeroCoefficient( coefficient ) )
         {
            continue;   // zero-coefficient branches are not generated
         }

         const Vector3f normal( hitObject->getNormal() );
         const Vector3f reflected( state.direction -
            (normal * (2.0 * state.direction.dot( normal ))) );

         PathState next;
         next.origin    = hitPosition;
         next.direction = reflected;
         next.lastHit   = hitObject;
         next.events    = events;
         childAmplitudes.assign( amplitudes.begin(), amplitudes.end() );
         multiplyLines( childAmplitudes, coefficient );
         next.amplitudes.swap( childAmplitudes );
         queue.push_back( next );
         continue;
      }

      case OpticalKind::Splitter:
      {
         const Complex phase( surfacePhase( surface.phase ) );
         const Complex reflectCoefficient(
            Complex( 0.0, std::sqrt( surface.reflectance ) ) * phase );
         const Complex transmitCoefficient(
            std::sqrt( 1.0 - surface.reflectance ) * phase );

         const bool reflectNonZero = hasNonZeroCoefficient( reflectCoefficient );
         const bool transmitNonZero = hasNonZeroCoefficient( transmitCoefficient );

         // at the event budget, count each non-zero branch not emitted
         if( events >= config_m.max_events )
         {
            result.truncated_paths += (reflectNonZero ? 1u : 0u);
            result.truncated_paths += (transmitNonZero ? 1u : 0u);
            continue;
         }

         const Vector3f normal( hitObject->getNormal() );
         const Vector3f reflected( state.direction -
            (normal * (2.0 * state.direction.dot( normal ))) );

         if( reflectNonZero )
         {
            PathState next;
            next.origin    = hitPosition;
            next.direction = reflected;
            next.lastHit   = hitObject;
            next.events    = events;
            childAmplitudes.assign( amplitudes.begin(), amplitudes.end() );
            multiplyLines( childAmplitudes, reflectCoefficient );
            next.amplitudes.swap( childAmplitudes );
            queue.push_back( next );
         }

         if( transmitNonZero )
         {
            PathState next;
            next.origin    = hitPosition;
            next.direction = state.direction;   // undeviated transmission
            next.lastHit   = hitObject;
            next.events    = events;
            childAmplitudes.assign( amplitudes.begin(), amplitudes.end() );
            multiplyLines( childAmplitudes, transmitCoefficient );
            next.amplitudes.swap( childAmplitudes );
            queue.push_back( next );
         }
         continue;
      }
      }
   }

   // assemble intensity: sum within groups (complex), then across groups and
   // lines, adding only norms
   for( std::map<int, std::vector<Complex> >::const_iterator group =
        result.fields.begin();  group != result.fields.end();  ++group )
   {
      const std::vector<Complex>& field = group->second;
      for( std::size_t l = 0;  l < lineCount;  ++l )
      {
         result.radiance = result.radiance +
            (config_m.lines[l].sensor * std::norm( field[l] ));
      }
   }

   return result;
}
