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
#include "Image.hpp"
#include "Coherent.hpp"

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
         const Vector3f sampleDirection( makeSampleDirection( x, y, width,
            height, random ) );

         // get radiance from RayTracer
         const Vector3f radiance( rayTracer.getRadiance(
            viewPosition_m, sampleDirection, random ) );

         // add radiance to image
         image_o.addToPixel( static_cast<int32>(x), static_cast<int32>(y),
            radiance );
      }
   }
}


void Camera::getCoherentFrame
(
   const CoherentTracer& tracer,
   const Random&         random,
   Image&                image_o
) const
{
   // Work on copies, so a failed frame leaves image_o and random untouched.
   Random            randomCopy( random );
   const int32       width  = image_o.getWidth();
   const int32       height = image_o.getHeight();
   std::vector<Vector3f> pixels( static_cast<int32u>(width * height) );

   const real64 widthF  = static_cast<real64>(width);
   const real64 heightF = static_cast<real64>(height);

   // same pixel order and projection as getFrame
   for( real64 y = heightF;  y-- > 0.0; )
   {
      for( real64 x = widthF;  x-- > 0.0; )
      {
         const Vector3f sampleDirection(
            makeSampleDirection( x, y, widthF, heightF, randomCopy ) );

         // all lines and light paths of this camera sample are combined to
         // an intensity before it is added
         const Vector3f radiance(
            tracer.trace( viewPosition_m, sampleDirection ).radiance );

         const int32u index = static_cast<int32u>(
            static_cast<int32>(x) +
            ((height - 1 - static_cast<int32>(y)) * width));
         pixels[ index ] = pixels[ index ] + radiance;
      }
   }

   // commit: only now touch the image and advance the real random stream
   for( int32u i = 0;  i < pixels.size();  ++i )
   {
      image_o.addToPixel( static_cast<int32>(i % static_cast<int32u>(width)),
         static_cast<int32>(height - 1 -
            static_cast<int32>(i / static_cast<int32u>(width))),
         pixels[ i ] );
   }
   random.copyStateFrom( randomCopy );
}


Vector3f Camera::makeSampleDirection
(
   const real64  x,
   const real64  y,
   const real64  width,
   const real64  height,
   const Random& random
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




/// constants ------------------------------------------------------------------

real64 Camera::VIEW_ANGLE_MIN()
{
   return 10.0;
}


real64 Camera::VIEW_ANGLE_MAX()
{
   return 160.0;
}
