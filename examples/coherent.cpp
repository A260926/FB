// Coherent two-arm splitter preview.
//
// Builds a finite triangle scene with one splitter surface, one mirror, and
// two front-facing sources. The camera looks down +Z at the splitter; one arm
// is transmitted straight through to the left source, while the reflected arm
// detours to the mirror and returns to the right source. Both endpoints land
// back on the same camera sample and are summed as complex amplitudes.
//
// Usage: coherent <output-directory>
//
// Writes constructive.ppm and destructive.ppm, and prints the centre linear
// intensity for each. The two scenes differ only by the right source phase
// (one half-wave), turning constructive interference into destructive.

#include "Coherent.hpp"
#include "Scene.hpp"
#include "Camera.hpp"
#include "Image.hpp"
#include "Random.hpp"
#include "Triangle.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace hxa7241_minilight;

namespace
{
   const double PI = 3.141592653589793238462643383280;

   struct Tri
   {
      Vector3f a, b, c;
   };

   // Geometry (world units). The camera sits at the origin looking +Z.
   const Vector3f kSplitter0( -2.0, -2.0, -1.0 );
   const Vector3f kSplitter1(  2.0, -2.0,  3.0 );
   const Vector3f kSplitter2(  0.0,  2.0,  1.0 );
   const Vector3f kMirror0  (  0.0, -2.0, -1.0 );
   const Vector3f kMirror1  (  4.0, -2.0,  3.0 );
   const Vector3f kMirror2  (  2.0,  2.0,  1.0 );
   const Vector3f kSourceL0 ( -4.0, -4.0,  2.5 );
   const Vector3f kSourceL1 (  1.0,  6.0,  2.5 );
   const Vector3f kSourceL2 (  1.0, -4.0,  2.5 );
   const Vector3f kSourceR0 (  1.0, -4.0,  2.5 );
   const Vector3f kSourceR1 (  3.0,  6.0,  2.5 );
   const Vector3f kSourceR2 (  4.0, -4.0,  2.5 );

   std::unique_ptr<Scene> makeScene()
   {
      std::ostringstream text;
      text.precision( 17 );
      text << "(0 0 0) (0 0 0)\n";

      const std::vector<Tri> tris =
      {
         { kSplitter0, kSplitter1, kSplitter2 },
         { kMirror0, kMirror1, kMirror2 },
         { kSourceL0, kSourceL1, kSourceL2 },
         { kSourceR0, kSourceR1, kSourceR2 },
      };

      for( std::vector<Tri>::const_iterator t = tris.begin();
           t != tris.end();  ++t )
      {
         const Vector3f* v[3] = { &t->a, &t->b, &t->c };
         for( int k = 0;  k < 3;  ++k )
         {
            text << '(' << (*v[k])[0] << ' ' << (*v[k])[1] << ' '
                 << (*v[k])[2] << ") ";
         }
         text << "(0 0 0) (0 0 0)\n";
      }

      std::istringstream in( text.str() );
      in.exceptions( std::ios::badbit | std::ios::failbit );
      return std::unique_ptr<Scene>( new Scene( in, Vector3f( 0, 0, 0 ) ) );
   }

   CoherentConfig makeConfig( double rightSourcePhase )
   {
      CoherentConfig config;

      // One spectral line; sensor is the linear RGB response.
      SpectralLine line;
      line.wavelength = 2.0;
      line.sensor     = Vector3f( 1.0, 0.0, 0.0 );
      config.lines.push_back( line );

      // splitter: 50% reflectance, zero phase
      {
         OpticalSurface s;
         s.kind        = OpticalKind::Splitter;
         s.reflectance = 0.5;
         s.phase       = 0.0;
         config.surfaces.push_back( s );
      }

      // mirror: perfect, zero phase
      {
         OpticalSurface s;
         s.kind        = OpticalKind::Mirror;
         s.reflectance = 1.0;
         s.phase       = 0.0;
         config.surfaces.push_back( s );
      }

      // left source: front-facing, unit intensity, group 0
      {
         OpticalSurface s;
         s.kind            = OpticalKind::Source;
         s.intensity       = std::vector<double>( 1, 1.0 );
         s.phase           = 0.0;
         s.coherence_group = 0;
         config.surfaces.push_back( s );
      }

      // right source: front-facing, unit intensity, same group, phase selectable
      {
         OpticalSurface s;
         s.kind            = OpticalKind::Source;
         s.intensity       = std::vector<double>( 1, 1.0 );
         s.phase           = rightSourcePhase;
         s.coherence_group = 0;
         config.surfaces.push_back( s );
      }

      config.max_events = 12;
      config.max_states = 100000;
      return config;
   }

   void render( const std::string& filePath, double rightSourcePhase,
                const Scene& scene, double& centre_o )
   {
      const CoherentConfig config = makeConfig( rightSourcePhase );
      const CoherentTracer tracer( scene, config );

      std::istringstream cameraStream( "(0 0 0) (0 0 1) 45" );
      std::istringstream imageStream( "96 64" );
      Camera camera( cameraStream );
      Image  image( imageStream );
      Random random;

      camera.getCoherentFrame( tracer, random, image );

      centre_o = image.getLinearPixel( image.getWidth() / 2,
         image.getHeight() / 2, 1 )[0];

      std::ofstream out( filePath.c_str(), std::ios::binary );
      out.exceptions( std::ios::badbit | std::ios::failbit );
      image.getFormatted( out, 1 );
   }
}

int main( int argc, char* argv[] )
{
   try
   {
      if( argc < 2 )
      {
         std::cerr << "usage: coherent <output-directory>\n";
         return 2;
      }

      const std::string dir( argv[1] );
      const std::unique_ptr<Scene> scene( makeScene() );

      // Constructive: splitter reflection's i factor is cancelled by the
      // right source phase of -pi/2, and the 2-unit detour is one full wave
      // of the 2-unit line, so both arms add in phase.
      double constructiveCentre = 0.0;
      render( dir + "/constructive.ppm", -PI / 2.0, *scene,
         constructiveCentre );

      // Destructive: same geometry, add one half-wave to the right source
      // phase, so the arms cancel.
      double destructiveCentre = 0.0;
      render( dir + "/destructive.ppm", -PI / 2.0 + PI, *scene,
         destructiveCentre );

      std::cout << "constructive.ppm centre_linear="
                << constructiveCentre << "\n";
      std::cout << "destructive.ppm centre_linear="
                << destructiveCentre << "\n";
      return 0;
   }
   catch( const std::exception& e )
   {
      std::cerr << "coherent example failed: " << e.what() << "\n";
      return 1;
   }
}
