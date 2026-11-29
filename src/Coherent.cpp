/*------------------------------------------------------------------------------

   MiniLight C++ : minimal global illumination renderer
   Harrison Ainsworth / HXA7241 : 2006-2011, 2013

   http://www.hxa.name/minilight

------------------------------------------------------------------------------*/


#include <cmath>
#include <complex>
#include <stdexcept>
#include <vector>

#include "Random.hpp"
#include "Scene.hpp"
#include "Triangle.hpp"

#include "Coherent.hpp"


using namespace hxa7241_minilight;




/// constants ------------------------------------------------------------------

namespace
{
   const real64 PI = 3.14159265358979323846;

   // allowed deviation from unit length of a trace direction
   const real64 DIRECTION_TOLERANCE = 1.0e-4;

   bool isFinite( const real64 v )
   {
      return std::isfinite( v );
   }

   bool isFinite( const Vector3f& v )
   {
      return isFinite( v[0] ) & isFinite( v[1] ) & isFinite( v[2] );
   }

   // a complex value of given magnitude and angle
   std::complex<double> phasor( const real64 magnitude, const real64 angle )
   {
      return std::polar( magnitude, angle );
   }
}




/// standard object services ---------------------------------------------------

CoherentTracer::CoherentTracer
(
   const Scene&         scene,
   const CoherentConfig& config
)
 : pScene_m ( &scene )
 , lines_m  ( config.lines )
 , surfaces_m( config.surfaces )
 , maxEvents_m( config.max_events )
 , maxStates_m( config.max_states )
{
   // validate the copy, leaving the caller's configuration untouched
   if( (lines_m.size() < 1u) | (lines_m.size() > 16u) )
   {
      throw std::invalid_argument(
         "CoherentConfig: line count must be in 1..16" );
   }

   for( int32u i = 0;  i < lines_m.size();  ++i )
   {
      const SpectralLine& line = lines_m[i];
      if( !isFinite( line.wavelength ) | !(line.wavelength > 0.0) )
      {
         throw std::invalid_argument(
            "CoherentConfig: wavelength must be finite and positive" );
      }
      if( !isFinite( line.sensor ) |
         (line.sensor[0] < 0.0) | (line.sensor[1] < 0.0) |
         (line.sensor[2] < 0.0) )
      {
         throw std::invalid_argument(
            "CoherentConfig: sensor must be finite and non-negative" );
      }
   }

   const int32 triangleCount = pScene_m->getTriangleCount();
   if( surfaces_m.size() != static_cast<int32u>(triangleCount) )
   {
      throw std::invalid_argument(
         "CoherentConfig: surfaces length must equal triangle count" );
   }

   for( int32u i = 0;  i < surfaces_m.size();  ++i )
   {
      const OpticalSurface& surface = surfaces_m[i];

      // kind must be one of the known enumerators
      switch( surface.kind )
      {
         case OpticalKind::Absorb:
         case OpticalKind::Mirror:
         case OpticalKind::Splitter:
         case OpticalKind::Source:
            break;
         default:
            throw std::invalid_argument(
               "CoherentConfig: unknown optical kind" );
      }

      if( !isFinite( surface.phase ) )
      {
         throw std::invalid_argument(
            "CoherentConfig: phase must be finite" );
      }

      if( surface.kind == OpticalKind::Mirror ||
         surface.kind == OpticalKind::Splitter )
      {
         if( !isFinite( surface.reflectance ) |
            (surface.reflectance < 0.0) | (surface.reflectance > 1.0) )
         {
            throw std::invalid_argument(
               "CoherentConfig: reflectance must be finite and in [0,1]" );
         }
      }

      if( surface.kind == OpticalKind::Source )
      {
         if( surface.coherence_group < 0 )
         {
            throw std::invalid_argument(
               "CoherentConfig: source coherence_group must be non-negative" );
         }
         if( surface.intensity.size() != lines_m.size() )
         {
            throw std::invalid_argument(
               "CoherentConfig: source intensity length must equal line count" );
         }
         for( int32u j = 0;  j < surface.intensity.size();  ++j )
         {
            if( !isFinite( surface.intensity[j] ) |
               !(surface.intensity[j] >= 0.0) )
            {
               throw std::invalid_argument(
                  "CoherentConfig: source intensity must be finite and "
                  "non-negative" );
            }
         }
      }
      else
      {
         if( !surface.intensity.empty() )
         {
            throw std::invalid_argument(
               "CoherentConfig: non-source intensity must be empty" );
         }
      }
   }

   if( (maxEvents_m < 1u) | (maxEvents_m > 32u) )
   {
      throw std::invalid_argument(
         "CoherentConfig: max_events must be in 1..32" );
   }
   if( maxStates_m < 1u )
   {
      throw std::invalid_argument(
         "CoherentConfig: max_states must be at least 1" );
   }

   // map each triangle's identity to its surface index, once
   for( int32 i = 0;  i < triangleCount;  ++i )
   {
      surfaceIndex_m[ &(pScene_m->getTriangle( i )) ] = i;
   }
}




/// queries --------------------------------------------------------------------

CoherentResult CoherentTracer::trace
(
   const Vector3f& origin,
   const Vector3f& direction
) const
{
   if( !isFinite( origin ) )
   {
      throw std::invalid_argument( "CoherentTracer::trace: origin must be finite" );
   }
   if( !isFinite( direction ) )
   {
      throw std::invalid_argument(
         "CoherentTracer::trace: direction must be finite" );
   }
   {
      const real64 length = ::sqrt( direction.dot( direction ) );
      if( ::fabs( length - 1.0 ) > DIRECTION_TOLERANCE )
      {
         throw std::invalid_argument(
            "CoherentTracer::trace: direction must be unit length" );
      }
   }

   CoherentResult result;

   // every branch starts with unit amplitude on every line
   const std::vector<std::complex<double> > amplitude(
      lines_m.size(), std::complex<double>( 1.0, 0.0 ) );

   traceBranch( result, origin, direction, 0, 0u, amplitude );

   // combine: per group and line only, after all amplitudes have been summed
   for( std::map<int, std::vector<std::complex<double> > >::const_iterator
      group = result.fields.begin();  group != result.fields.end();  ++group )
   {
      const std::vector<std::complex<double> >& fields = group->second;
      for( int32u line = 0;  line < lines_m.size();  ++line )
      {
         const real64 intensity = std::norm( fields[ line ] );
         result.radiance = result.radiance + (lines_m[ line ].sensor * intensity);
      }
   }

   return result;
}




/// implementation -------------------------------------------------------------

void CoherentTracer::traceBranch
(
   CoherentResult&                          result,
   const Vector3f&                          origin,
   const Vector3f&                          direction,
   const void*                              lastHit,
   const unsigned                           events,
   const std::vector<std::complex<double> >& amplitude
) const
{
   // budget: refuse to start a query that would exceed the allowance
   if( result.queries >= maxStates_m )
   {
      throw std::runtime_error(
         "CoherentTracer::trace: max_states budget exhausted" );
   }

   const Triangle* hitObject = 0;
   Vector3f        hitPosition;
   pScene_m->getIntersection( origin, direction, lastHit,
      hitObject, hitPosition );
   ++result.queries;

   // camera ray escaped the scene: black
   if( 0 == hitObject )
   {
      return;
   }

   const OpticalSurface& surface =
      surfaces_m[ static_cast<int32u>(surfaceIndex_m.at( hitObject )) ];

   const unsigned hitEvents = events + 1u;

   // segment from the previous real point to this one
   const Vector3f segment( hitPosition - origin );
   const real64   length = ::sqrt( segment.dot( segment ) );

   switch( surface.kind )
   {
      case OpticalKind::Absorb:
      {
         // absorbed
         return;
      }

      case OpticalKind::Source:
      {
         // single-sided: only the front face contributes
         if( ( -direction ).dot( hitObject->getNormal() ) > 0.0 )
         {
            ++result.terminal_paths;

            std::vector<std::complex<double> >& fields =
               result.fields[ surface.coherence_group ];
            if( fields.empty() )
            {
               fields.assign( lines_m.size(), std::complex<double>( 0.0, 0.0 ) );
            }

            for( int32u line = 0;  line < lines_m.size();  ++line )
            {
               const real64 cycles   = length / lines_m[ line ].wavelength;
               const real64 fraction = cycles - ::floor( cycles );
               const real64 angle    = (2.0 * PI * fraction) + surface.phase;

               const std::complex<double> sourceField(
                  phasor( ::sqrt( surface.intensity[ line ] ), angle ) );

               fields[ line ] += amplitude[ line ] * sourceField;
            }
         }
         return;
      }

      case OpticalKind::Mirror:
      {
         const real64 magnitude = ::sqrt( surface.reflectance );

         // a zero coefficient generates no branch (and is not truncation)
         if( magnitude == 0.0 )
         {
            return;
         }

         // no outgoing branch allowed once the event budget is used up
         if( hitEvents >= maxEvents_m )
         {
            ++result.truncated_paths;
            return;
         }

         std::vector<std::complex<double> > next( amplitude );
         for( int32u line = 0;  line < lines_m.size();  ++line )
         {
            const real64 cycles   = length / lines_m[ line ].wavelength;
            const real64 fraction = cycles - ::floor( cycles );
            const real64 angle    = (2.0 * PI * fraction) + surface.phase;

            next[ line ] *= phasor( magnitude, angle );
         }

         const Vector3f normal( hitObject->getNormal() );
         const Vector3f nextDirection( direction -
            (normal * (2.0 * direction.dot( normal ))) );

         traceBranch( result, hitPosition, nextDirection, hitObject,
            hitEvents, next );
         return;
      }

      case OpticalKind::Splitter:
      {
         const real64 reflectMagnitude    = ::sqrt( surface.reflectance );
         const real64 transmitMagnitude   = ::sqrt( 1.0 - surface.reflectance );

         const bool hasReflection = reflectMagnitude  > 0.0;
         const bool hasTransmission = transmitMagnitude > 0.0;

         // nothing to emit
         if( !hasReflection & !hasTransmission )
         {
            return;
         }

         if( hitEvents >= maxEvents_m )
         {
            // every non-zero branch that cannot be emitted is truncated
            result.truncated_paths += static_cast<std::size_t>(
               (hasReflection ? 1u : 0u) + (hasTransmission ? 1u : 0u));
            return;
         }

         const Vector3f normal( hitObject->getNormal() );

         // reflected branch: i * sqrt(reflectance) * exp(i * phase)
         if( hasReflection )
         {
            std::vector<std::complex<double> > next( amplitude );
            for( int32u line = 0;  line < lines_m.size();  ++line )
            {
               const real64 cycles   = length / lines_m[ line ].wavelength;
               const real64 fraction = cycles - ::floor( cycles );
               const real64 angle    = (2.0 * PI * fraction) + surface.phase +
                  (PI * 0.5);

               next[ line ] *= phasor( reflectMagnitude, angle );
            }

            const Vector3f nextDirection( direction -
               (normal * (2.0 * direction.dot( normal ))) );

            traceBranch( result, hitPosition, nextDirection, hitObject,
               hitEvents, next );
         }

         // transmitted branch: sqrt(1 - reflectance) * exp(i * phase),
         // no deflection
         if( hasTransmission )
         {
            std::vector<std::complex<double> > next( amplitude );
            for( int32u line = 0;  line < lines_m.size();  ++line )
            {
               const real64 cycles   = length / lines_m[ line ].wavelength;
               const real64 fraction = cycles - ::floor( cycles );
               const real64 angle    = (2.0 * PI * fraction) + surface.phase;

               next[ line ] *= phasor( transmitMagnitude, angle );
            }

            traceBranch( result, hitPosition, direction, hitObject,
               hitEvents, next );
         }
         return;
      }
   }
}
