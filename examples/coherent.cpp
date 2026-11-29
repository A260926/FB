/*------------------------------------------------------------------------------

   MiniLight C++ : coherent geometry example

   Builds a small triangle interferometer viewed through a beam splitter,
   renders it twice through the production coherent camera entry, and writes
   two PPM images plus their centre linear intensities.

   usage: coherent <output-directory>

------------------------------------------------------------------------------*/


#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Camera.hpp"
#include "Coherent.hpp"
#include "Image.hpp"
#include "Random.hpp"
#include "Scene.hpp"
#include "Triangle.hpp"


using namespace hxa7241_minilight;


namespace
{

const double PI = 3.14159265358979323846;

// wavelength in world-length units (the same unit as the coordinates below)
const double WAVELENGTH = 2.0;

// first splitter reflectance: arm A gets sqrt(1 - R1), arm B sqrt(R1)
const double SPLITTER1_REFLECTANCE = 0.4;

// second splitter reflectance: arm A further transmits sqrt(1 - R2), so the
// two arms have equal magnitude: sqrt(1-R1)*sqrt(1-R2) == sqrt(R1)
const double SPLITTER2_REFLECTANCE = 1.0 / 3.0;


struct Tri
{
   Vector3f a;
   Vector3f b;
   Vector3f c;
};


std::string sceneText( const std::vector<Tri>& triangles )
{
   std::ostringstream out;
   out.precision( 17 );
   out << "(0 0 0) (0 0 0)\n";
   for( std::size_t i = 0;  i < triangles.size();  ++i )
   {
      const Tri& t = triangles[i];
      out << '(' << t.a[0] << ' ' << t.a[1] << ' ' << t.a[2] << ") "
          << '(' << t.b[0] << ' ' << t.b[1] << ' ' << t.b[2] << ") "
          << '(' << t.c[0] << ' ' << t.c[1] << ' ' << t.c[2] << ") "
          << "(0 0 0) (0 0 0)\n";
   }
   return out.str();
}


/**
 * Scene layout: camera at (0,0,-2) looking along +z.
 *
 * All angled surfaces lie in planes of the form z = x + c, with normal
 * (1,0,-1)/sqrt(2), so a +z ray reflects to +x and a +x ray reflects to +z.
 *
 *   * S1 (splitter) at the origin, plane z = x.
 *       - transmitted +z arm, factor sqrt(1 - R1)
 *       - reflected +x arm, factor i*sqrt(R1)
 *   * S2 (splitter) at (0,0,1), plane z = x + 1, on the transmitted arm.
 *       - transmits +z toward the source, factor sqrt(1 - R2)
 *       - reflects +x; this second port leaves the field of view (it never
 *         meets the mirror or the source), so it is not traced further to a
 *         termination
 *   * M (mirror) at (2,0,0), plane z = x - 2, on the reflected arm.
 *       - turns +x into +z toward the source; ideal, phase phiM
 *   * Source at plane z = 3, front normal -z, one coherence group.
 *
 * Path lengths: transmitted arm 2 + 1 + 2 = 5; reflected arm 2 + 2 + 3 = 7.
 * With WAVELENGTH = 2 both are half-integer wavelengths, so their propagation
 * phases are equal (pi each); the arm phase difference is only the splitter
 * reflection (i on the reflected arm) and phiM. Magnitudes are equal, so the
 * arms cancel exactly at the destructive setting.
 *
 * Triangle order: S1 0, S2 1, M 2, source 3.
 */
std::vector<Tri> buildTriangles()
{
   std::vector<Tri> triangles;

   // S1: plane z = x, centred on the origin
   {
      Tri t;
      t.a = Vector3f( -0.8, -0.8, -0.8 );
      t.b = Vector3f( -0.8,  0.8, -0.8 );
      t.c = Vector3f(  0.8,  0.0,  0.8 );
      triangles.push_back( t );
   }

   // S2: plane z = x + 1, centred on (0,0,1)
   {
      Tri t;
      t.a = Vector3f( -0.8, -0.8, 0.2 );
      t.b = Vector3f( -0.8,  0.8, 0.2 );
      t.c = Vector3f(  0.8,  0.0, 1.8 );
      triangles.push_back( t );
   }

   // M: plane z = x - 2, centred on (2,0,0)
   {
      Tri t;
      t.a = Vector3f( 1.2, -0.8, -0.8 );
      t.b = Vector3f( 1.2,  0.8, -0.8 );
      t.c = Vector3f( 2.8,  0.0,  0.8 );
      triangles.push_back( t );
   }

   // source: plane z = 3, front normal -z, large enough that both arms
   // land well inside (not on an edge)
   {
      Tri t;
      t.a = Vector3f(  6.0, -6.0, 3.0 );
      t.b = Vector3f( -6.0, -6.0, 3.0 );
      t.c = Vector3f(  0.0,  6.0, 3.0 );
      triangles.push_back( t );
   }

   return triangles;
}


OpticalSurface makeSplitter( const double reflectance )
{
   OpticalSurface surface;
   surface.kind        = OpticalKind::Splitter;
   surface.reflectance = reflectance;
   surface.phase       = 0.0;
   return surface;
}


OpticalSurface makeMirror( const double phase )
{
   OpticalSurface surface;
   surface.kind        = OpticalKind::Mirror;
   surface.reflectance = 1.0;
   surface.phase       = phase;
   return surface;
}


OpticalSurface makeSource( const int group, const double phase )
{
   OpticalSurface surface;
   surface.kind            = OpticalKind::Source;
   surface.phase           = phase;
   surface.coherence_group = group;
   surface.intensity.assign( 1, 1.0 );
   return surface;
}


CoherentConfig makeConfig( const int group, const double mirrorPhase )
{
   CoherentConfig config;
   config.lines.push_back( SpectralLine{ WAVELENGTH, Vector3f::ONE() } );
   config.surfaces.push_back( makeSplitter( SPLITTER1_REFLECTANCE ) );
   config.surfaces.push_back( makeSplitter( SPLITTER2_REFLECTANCE ) );
   config.surfaces.push_back( makeMirror( mirrorPhase ) );
   config.surfaces.push_back( makeSource( group, 0.0 ) );
   return config;
}


void writePpm( const std::string& path, const Image& image )
{
   std::ofstream out( path.c_str(), std::ios::binary );
   if( !out )
   {
      throw std::runtime_error( "cannot open " + path );
   }
   image.getFormatted( out, 1 );
}


/**
 * Render one frame of a coherent configuration through the production
 * camera entry, write the PPM, and report the centre pixel's linear
 * (pre-tone-mapping) intensity for one frame.
 */
Vector3f render( const Scene& scene, const Camera& camera,
                 const CoherentConfig& config, const std::string& path,
                 std::size_t& terminalPaths, std::size_t& queries )
{
   std::istringstream imageIn( "64 48" );
   Image image( imageIn );

   const CoherentTracer tracer( scene, config );
   Random random;
   camera.getCoherentFrame( tracer, random, image );

   writePpm( path, image );

   // direct trace of the camera's centre ray, for the endpoint count
   const CoherentResult centre( tracer.trace( camera.getEyePoint(),
      Vector3f( 0.0, 0.0, 1.0 ) ) );
   terminalPaths = centre.terminal_paths;
   queries       = centre.queries;

   return image.getLinearPixel( image.getWidth() / 2, image.getHeight() / 2, 1 );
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
      const std::string directory( argv[1] );

      std::istringstream sceneIn( sceneText( buildTriangles() ) );
      sceneIn.exceptions( std::ios::badbit | std::ios::eofbit );
      const Vector3f eye( 0.0, 0.0, -2.0 );
      const Scene scene( sceneIn, eye );

      // a narrow view along +z; both arms end near the image centre
      std::istringstream cameraIn( "(0 0 -2) (0 0 1) 40" );
      const Camera camera( cameraIn );

      // Constructive: mirror phase -pi/2 gives i*exp(-i pi/2) = 1, so the
      // reflected arm's propagation sign matches the transmitted arm's and
      // both equal amplitudes add: intensity 4 * sqrt(0.4)^2 = 1.6.
      std::size_t constructivePaths = 0;
      std::size_t constructiveQueries = 0;
      const Vector3f constructive = render( scene, camera,
         makeConfig( 1, -0.5 * PI ), directory + "/constructive.ppm",
         constructivePaths, constructiveQueries );

      // Destructive: only the mirror phase changes, by pi, giving
      // i*exp(+i pi/2) = -1. The equal arms cancel.
      std::size_t destructivePaths = 0;
      std::size_t destructiveQueries = 0;
      const Vector3f destructive = render( scene, camera,
         makeConfig( 1, 0.5 * PI ), directory + "/destructive.ppm",
         destructivePaths, destructiveQueries );

      std::cout.precision( 10 );
      std::cout << "constructive centre linear = " << constructive[0] << ' '
                << constructive[1] << ' ' << constructive[2] << '\n';
      std::cout << "destructive  centre linear = " << destructive[0] << ' '
                << destructive[1] << ' ' << destructive[2] << '\n';
      std::cout << "centre terminal paths (constructive) = "
                << constructivePaths << '\n';
      std::cout << "centre terminal paths (destructive)  = "
                << destructivePaths << '\n';
      std::cout << "centre queries (constructive) = "
                << constructiveQueries << '\n';
      std::cout << "centre queries (destructive)  = "
                << destructiveQueries << '\n';

      return 0;
   }
   catch( const std::exception& error )
   {
      std::cerr << "coherent example failed: " << error.what() << "\n";
      return 1;
   }
}
