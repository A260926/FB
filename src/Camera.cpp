/*------------------------------------------------------------------------------

   MiniLight C++ : minimal global illumination renderer
   Harrison Ainsworth / HXA7241 : 2006-2011, 2013

   http://www.hxa.name/minilight

------------------------------------------------------------------------------*/


#include <math.h>
#include <istream>
#include <vector>

#include "Random.hpp"
#include "RayTracer.hpp"
#include "Coherent.hpp"
#include "Image.hpp"

#include "Camera.hpp"


using namespace hxa7241_minilight;




/// standard object services ---------------------------------------------------

Camera::Camera
(
   std::istream& in
)
{
   // read and condition view definition
   {
      in >> viewPosition_m >> viewDirection_m >> viewAngle_m;

      viewDirection_m = viewDirection_m.unitize();
      if( viewDirection_m.isZero() )
      {
         viewDirection_m = Vector3f( 0.0, 0.0, 1.0 );
      }

      viewAngle_m = (viewAngle_m < VIEW_ANGLE_MIN() ? VIEW_ANGLE_MIN() :
         (viewAngle_m > VIEW_ANGLE_MAX() ? VIEW_ANGLE_MAX() : viewAngle_m)) *
         (3.14159265358979 / 180.0);
   }

   // make other directions of frame
   {
      // make trial 'right', using viewDirection and assuming 'up' is Y
      up_m    = Vector3f( 0.0, 1.0, 0.0 );
      right_m = up_m.cross( viewDirection_m ).unitize();

      // check 'right' is valid
      // -- i.e. viewDirection was not co-linear with 'up'
      if( !right_m.isZero() )
      {
         // use 'right', and make 'up' properly orthogonal
         up_m = viewDirection_m.cross( right_m ).unitize();
      }
      // else, assume a different 'up' and redo
      else
      {
         // 'up' is Z if viewDirection is down, otherwise -Z
         up_m = Vector3f( 0.0, 0.0, viewDirection_m[1] < 0.0 ? 1.0 : -1.0);
         // remake 'right'
         right_m = up_m.cross( viewDirection_m ).unitize();
      }
   }
}




/// queries --------------------------------------------------------------------

Vector3f Camera::getEyePoint() const
{
   return viewPosition_m;
}


Vector3f Camera::makeSampleDirection
(
   const real64    x,
   const real64    y,
   const Random&   random,
   const real64    width,
   const real64    height
) const
{
   // make image plane XY displacement vector [-1,+1) coefficients,
   // with sub-pixel jitter
   const real64 xF = ((x + random.getReal64()) * 2.0 / width ) - 1.0;
   const real64 yF = ((y + random.getReal64()) * 2.0 / height) - 1.0;

   // make image plane offset vector,
   // by scaling the view definition by the coefficients
   const Vector3f offset( (right_m * xF) +
      (up_m * yF * (height / width)) );

   // add image offset vector to view direction
   return (viewDirection_m + (offset * ::tan(viewAngle_m * 0.5))).unitize();
}


void Camera::getFrame
(
   const Scene&  scene,
   const Random& random,
   Image&        image_o
) const
{
   const RayTracer rayTracer( scene );

   const real64 width  = static_cast<real64>(image_o.getWidth());
   const real64 height = static_cast<real64>(image_o.getHeight());

   // step through image pixels, sampling them
   for( real64 y = height;  y-- > 0.0; )
   {
      for( real64 x = width;  x-- > 0.0; )
      {
         // make sample ray direction, stratified by pixels
         const Vector3f sampleDirection( makeSampleDirection(
            x, y, random, width, height ) );

         // get radiance from RayTracer
         const Vector3f radiance( rayTracer.getRadiance(
            viewPosition_m, sampleDirection, random ) );

         // add radiance to image
         image_o.addToPixel( static_cast<int32>(x), static_cast<int32>(y),
            radiance );
      }
   }
}


/**
 * Coherent preview frame.
 *
 * Uses the same loop order, view, aspect ratio and two per-pixel random
 * jitteres as getFrame, but assembles intensity from CoherentTracer. The
 * trace itself consumes no Random. A frame is only committed to the image
 * and random stream if every pixel succeeds: all pixels are rendered into
 * temporary RGB, and the random generator is updated to its final state
 * afterwards.
 */
void Camera::getCoherentFrame
(
   const CoherentTracer& coherentTracer,
   const Random&         random,
   Image&                image_o
) const
{
   const real64 width  = static_cast<real64>(image_o.getWidth());
   const real64 height = static_cast<real64>(image_o.getHeight());

   const int32 pixelCount = image_o.getWidth() * image_o.getHeight();
   std::vector<Vector3f> rgbs( static_cast<int32u>(pixelCount) );

   // a private copy of the random stream: only committed on success
   Random randomCopy( random );

   // step through image pixels, sampling them
   const int32 widthI  = image_o.getWidth();
   const int32 heightI = image_o.getHeight();
   for( real64 y = height;  y-- > 0.0; )
   {
      for( real64 x = width;  x-- > 0.0; )
      {
         // shared production camera-sample construction (two jitters)
         const Vector3f sampleDirection( makeSampleDirection(
            x, y, randomCopy, width, height ) );

         // assemble intensity for this sample, then store temporarily
         const CoherentResult result( coherentTracer.trace(
            viewPosition_m, sampleDirection ) );

         const int32 ix = static_cast<int32>(x);
         const int32 iy = static_cast<int32>(y);
         rgbs[ static_cast<int32u>(ix + ((heightI - 1 - iy) * widthI)) ] =
            result.radiance;
      }
   }

   // commit: add all pixels, then advance the real random stream
   for( int32u i = 0;  i < rgbs.size();  ++i )
   {
      const int32 x = static_cast<int32>(i % static_cast<int32u>(widthI));
      const int32 y = heightI - 1 - static_cast<int32>(
         i / static_cast<int32u>(widthI));
      image_o.addToPixel( x, y, rgbs[i] );
   }

   const_cast<Random&>( random ) = randomCopy;
}




/// constants ------------------------------------------------------------------

real64 Camera::VIEW_ANGLE_MIN()
{
   return 10.0;
}


real64 Camera::VIEW_ANGLE_MAX()
{
   return 160.0;
}
