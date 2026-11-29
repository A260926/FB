#include "task_support/check.h"

#include "Coherent.hpp"
#include "Scene.hpp"
#include "Triangle.hpp"
#include "Camera.hpp"
#include "Image.hpp"
#include "Random.hpp"
#include "RayTracer.hpp"

#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>


using namespace hxa7241_minilight;


namespace
{

const double PI = 3.14159265358979323846;


// --- numeric checks ----------------------------------------------------------

bool nearReal( const double a, const double b )
{
   const double difference = std::fabs( a - b );
   return difference <= (1.0e-8 + (1.0e-7 * std::fabs( b )));
}


bool nearComplex( const std::complex<double>& a,
                  const std::complex<double>& b )
{
   return nearReal( a.real(), b.real() ) & nearReal( a.imag(), b.imag() );
}


bool nearVector( const Vector3f& a, const Vector3f& b )
{
   return nearReal( a[0], b[0] ) & nearReal( a[1], b[1] ) &
      nearReal( a[2], b[2] );
}


std::complex<double> propagation( const double length, const double wavelength )
{
   const double cycles   = length / wavelength;
   const double fraction = cycles - std::floor( cycles );
   return std::polar( 1.0, 2.0 * PI * fraction );
}


// --- scene construction ------------------------------------------------------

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

   // default sky and ground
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


std::unique_ptr<Scene> makeScene( const std::vector<Tri>& triangles,
                                  const Vector3f&         eye )
{
   std::istringstream in( sceneText( triangles ) );
   // match the application: eof ends the triangle list instead of failing
   in.exceptions( std::ios::badbit | std::ios::eofbit );
   return std::unique_ptr<Scene>( new Scene( in, eye ) );
}


// --- optical surface helpers -------------------------------------------------

OpticalSurface makeAbsorb()
{
   OpticalSurface surface;
   surface.kind = OpticalKind::Absorb;
   return surface;
}


OpticalSurface makeMirror( const double reflectance, const double phase )
{
   OpticalSurface surface;
   surface.kind        = OpticalKind::Mirror;
   surface.reflectance = reflectance;
   surface.phase       = phase;
   return surface;
}


OpticalSurface makeSplitter( const double reflectance, const double phase )
{
   OpticalSurface surface;
   surface.kind        = OpticalKind::Splitter;
   surface.reflectance = reflectance;
   surface.phase       = phase;
   return surface;
}


OpticalSurface makeSource( const int                    group,
                           const double                 phase,
                           const std::vector<double>&   intensity )
{
   OpticalSurface surface;
   surface.kind            = OpticalKind::Source;
   surface.phase           = phase;
   surface.coherence_group = group;
   surface.intensity       = intensity;
   return surface;
}


// --- common two-arm geometry -------------------------------------------------
//
// Camera at (0,0,-5) looking along +z hits a splitter at the origin.
//   * transmitted arm continues along +z to source 1 at z = Z
//   * reflected arm travels along -x to source 2 at x = -a
//
// Triangle order: splitter (0), source 1 (1), source 2 (2).
std::vector<Tri> twoArmTriangles( const double Z, const double a )
{
   std::vector<Tri> triangles;

   {
      Tri t;
      t.a = Vector3f(  0.0, -10.0,   0.0 );
      t.b = Vector3f( 10.0,  10.0, -10.0 );
      t.c = Vector3f(-10.0,  10.0,  10.0 );
      triangles.push_back( t );
   }
   {
      // front normal -z, centred on (0,0,Z)
      Tri t;
      t.a = Vector3f(  10.0, -10.0, Z );
      t.b = Vector3f( -10.0, -10.0, Z );
      t.c = Vector3f(   0.0,  10.0, Z );
      triangles.push_back( t );
   }
   {
      // front normal +x, centred on (-a,0,0)
      Tri t;
      t.a = Vector3f( -a, -10.0, -10.0 );
      t.b = Vector3f( -a,  10.0, -10.0 );
      t.c = Vector3f( -a,   0.0,  10.0 );
      triangles.push_back( t );
   }

   return triangles;
}


// ============================================================================
// optics
// ============================================================================

int case_splitter_coefficients()
{
   const double Z    = 1.7;
   const double a    = 1.0;
   const double lambda = 3.0;
   const double R    = 0.36;
   const double phiS = 0.7;
   const double I1   = 2.0;
   const double I2   = 3.0;
   const double p1   = 0.3;
   const double p2   = -1.1;

   const std::unique_ptr<Scene> scene(
      makeScene( twoArmTriangles( Z, a ), Vector3f( 0.0, 0.0, -5.0 ) ) );

   CoherentConfig config;
   config.lines.push_back( SpectralLine{ lambda, Vector3f::ONE() } );
   config.surfaces.push_back( makeSplitter( R, phiS ) );
   config.surfaces.push_back( makeSource( 2, p1, std::vector<double>( 1, I1 ) ) );
   config.surfaces.push_back( makeSource( 5, p2, std::vector<double>( 1, I2 ) ) );

   const CoherentTracer tracer( *scene, config );
   const CoherentResult result( tracer.trace( Vector3f( 0.0, 0.0, -5.0 ),
      Vector3f( 0.0, 0.0, 1.0 ) ) );

   // transmitted arm: sqrt(1-R) exp(i phiS), path camera->splitter->source1
   const std::complex<double> transmitted(
      propagation( 5.0 + Z, lambda ) * std::polar( std::sqrt( 1.0 - R ), phiS ) *
      std::polar( std::sqrt( I1 ), p1 ) );

   // reflected arm: i sqrt(R) exp(i phiS), path camera->splitter->source2
   const std::complex<double> reflected(
      propagation( 5.0 + a, lambda ) *
      std::polar( std::sqrt( R ), phiS + (0.5 * PI) ) *
      std::polar( std::sqrt( I2 ), p2 ) );

   TASK_CHECK( result.queries == 3 );
   TASK_CHECK( result.terminal_paths == 2 );
   TASK_CHECK( result.truncated_paths == 0 );
   TASK_CHECK( result.fields.size() == 2 );
   TASK_CHECK( result.fields.count( 2 ) == 1 );
   TASK_CHECK( result.fields.count( 5 ) == 1 );
   TASK_CHECK( result.fields.at( 2 ).size() == 1 );
   TASK_CHECK( nearComplex( result.fields.at( 2 ).at( 0 ), transmitted ) );
   TASK_CHECK( nearComplex( result.fields.at( 5 ).at( 0 ), reflected ) );

   // separate groups: intensities only add
   const double expected = ((1.0 - R) * I1) + (R * I2);
   TASK_CHECK( nearVector( result.radiance,
      Vector3f( expected, expected, expected ) ) );

   return 0;
}


int case_splitter_ports()
{
   const double lambda = 2.0;
   const double Z      = 1.0;
   const double a      = 1.0;

   const std::unique_ptr<Scene> scene(
      makeScene( twoArmTriangles( Z, a ), Vector3f( 0.0, 0.0, -5.0 ) ) );

   // reflectance 0: only the transmitted port exists
   {
      CoherentConfig config;
      config.lines.push_back( SpectralLine{ lambda, Vector3f::ONE() } );
      config.surfaces.push_back( makeSplitter( 0.0, 0.0 ) );
      config.surfaces.push_back( makeSource( 0, 0.0, std::vector<double>( 1, 1.0 ) ) );
      config.surfaces.push_back( makeSource( 0, 0.0, std::vector<double>( 1, 1.0 ) ) );

      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( Vector3f( 0.0, 0.0, -5.0 ),
         Vector3f( 0.0, 0.0, 1.0 ) ) );

      TASK_CHECK( result.queries == 2 );
      TASK_CHECK( result.terminal_paths == 1 );
      TASK_CHECK( result.truncated_paths == 0 );
      TASK_CHECK( result.fields.count( 0 ) == 1 );
      TASK_CHECK( nearComplex( result.fields.at( 0 ).at( 0 ),
         propagation( 5.0 + Z, lambda ) ) );
   }

   // reflectance 1: only the reflected port exists
   {
      CoherentConfig config;
      config.lines.push_back( SpectralLine{ lambda, Vector3f::ONE() } );
      config.surfaces.push_back( makeSplitter( 1.0, 0.0 ) );
      config.surfaces.push_back( makeSource( 0, 0.0, std::vector<double>( 1, 1.0 ) ) );
      config.surfaces.push_back( makeSource( 0, 0.0, std::vector<double>( 1, 1.0 ) ) );

      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( Vector3f( 0.0, 0.0, -5.0 ),
         Vector3f( 0.0, 0.0, 1.0 ) ) );

      TASK_CHECK( result.queries == 2 );
      TASK_CHECK( result.terminal_paths == 1 );
      TASK_CHECK( result.truncated_paths == 0 );
      TASK_CHECK( nearComplex( result.fields.at( 0 ).at( 0 ),
         propagation( 5.0 + a, lambda ) * std::polar( 1.0, 0.5 * PI ) ) );
   }

   return 0;
}


int case_mirror_reflection()
{
   const double lambda = 2.5;
   const double a      = 1.5;
   const double Rm     = 0.81;
   const double phim   = 0.4;
   const double I      = 2.0;
   const double p      = -0.6;

   std::vector<Tri> triangles;
   {
      // mirror in plane z = x, containing the origin, normal (1,0,-1)
      Tri t;
      t.a = Vector3f( -1.0, -2.0, -1.0 );
      t.b = Vector3f( -1.0,  2.0, -1.0 );
      t.c = Vector3f(  2.0,  0.0,  2.0 );
      triangles.push_back( t );
   }
   {
      // source in plane x = a, front normal -x
      Tri t;
      t.a = Vector3f( a, -10.0, -10.0 );
      t.b = Vector3f( a,   0.0,  10.0 );
      t.c = Vector3f( a,  10.0, -10.0 );
      triangles.push_back( t );
   }

   const std::unique_ptr<Scene> scene(
      makeScene( triangles, Vector3f( 0.0, 0.0, -5.0 ) ) );

   CoherentConfig config;
   config.lines.push_back( SpectralLine{ lambda, Vector3f::ONE() } );
   config.surfaces.push_back( makeMirror( Rm, phim ) );
   config.surfaces.push_back( makeSource( 9, p, std::vector<double>( 1, I ) ) );

   const CoherentTracer tracer( *scene, config );
   const CoherentResult result( tracer.trace( Vector3f( 0.0, 0.0, -5.0 ),
      Vector3f( 0.0, 0.0, 1.0 ) ) );

   const std::complex<double> expected(
      propagation( 5.0 + a, lambda ) * std::polar( std::sqrt( Rm ), phim ) *
      std::polar( std::sqrt( I ), p ) );

   TASK_CHECK( result.queries == 2 );
   TASK_CHECK( result.terminal_paths == 1 );
   TASK_CHECK( result.fields.at( 9 ).size() == 1 );
   TASK_CHECK( nearComplex( result.fields.at( 9 ).at( 0 ), expected ) );
   TASK_CHECK( nearVector( result.radiance,
      Vector3f( Rm * I, Rm * I, Rm * I ) ) );

   return 0;
}


int case_source_sidedness_and_absorb()
{
   const Vector3f camera( 0.0, 0.0, -5.0 );
   const Vector3f forward( 0.0, 0.0, 1.0 );

   // front-facing source
   {
      std::vector<Tri> triangles;
      Tri t;
      t.a = Vector3f(  10.0, -10.0, 0.0 );
      t.b = Vector3f( -10.0, -10.0, 0.0 );
      t.c = Vector3f(   0.0,  10.0, 0.0 );
      triangles.push_back( t );
      const std::unique_ptr<Scene> scene( makeScene( triangles, camera ) );

      CoherentConfig config;
      config.lines.push_back( SpectralLine{ 2.0, Vector3f::ONE() } );
      config.surfaces.push_back(
         makeSource( 0, 0.0, std::vector<double>( 1, 1.0 ) ) );

      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.queries == 1 );
      TASK_CHECK( result.terminal_paths == 1 );
      TASK_CHECK( result.fields.size() == 1 );
      TASK_CHECK( nearVector( result.radiance, Vector3f::ONE() ) );
   }

   // back-facing source: same plane, opposite winding, no contribution
   {
      std::vector<Tri> triangles;
      Tri t;
      t.a = Vector3f(  10.0, -10.0, 0.0 );
      t.b = Vector3f(   0.0,  10.0, 0.0 );
      t.c = Vector3f( -10.0, -10.0, 0.0 );
      triangles.push_back( t );
      const std::unique_ptr<Scene> scene( makeScene( triangles, camera ) );

      CoherentConfig config;
      config.lines.push_back( SpectralLine{ 2.0, Vector3f::ONE() } );
      config.surfaces.push_back(
         makeSource( 0, 0.0, std::vector<double>( 1, 1.0 ) ) );

      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.queries == 1 );
      TASK_CHECK( result.terminal_paths == 0 );
      TASK_CHECK( result.fields.empty() );
      TASK_CHECK( result.radiance.isZero() );
   }

   // absorbing surface: black, no terminal
   {
      std::vector<Tri> triangles;
      Tri t;
      t.a = Vector3f(  10.0, -10.0, 0.0 );
      t.b = Vector3f( -10.0, -10.0, 0.0 );
      t.c = Vector3f(   0.0,  10.0, 0.0 );
      triangles.push_back( t );
      const std::unique_ptr<Scene> scene( makeScene( triangles, camera ) );

      CoherentConfig config;
      config.lines.push_back( SpectralLine{ 2.0, Vector3f::ONE() } );
      config.surfaces.push_back( makeAbsorb() );

      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.queries == 1 );
      TASK_CHECK( result.terminal_paths == 0 );
      TASK_CHECK( result.truncated_paths == 0 );
      TASK_CHECK( result.fields.empty() );
      TASK_CHECK( result.radiance.isZero() );
   }

   // zero-intensity source still counts a terminal path and a group slot
   {
      std::vector<Tri> triangles;
      Tri t;
      t.a = Vector3f(  10.0, -10.0, 0.0 );
      t.b = Vector3f( -10.0, -10.0, 0.0 );
      t.c = Vector3f(   0.0,  10.0, 0.0 );
      triangles.push_back( t );
      const std::unique_ptr<Scene> scene( makeScene( triangles, camera ) );

      CoherentConfig config;
      config.lines.push_back( SpectralLine{ 2.0, Vector3f::ONE() } );
      config.surfaces.push_back(
         makeSource( 4, 0.0, std::vector<double>( 1, 0.0 ) ) );

      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.terminal_paths == 1 );
      TASK_CHECK( result.fields.count( 4 ) == 1 );
      TASK_CHECK( std::norm( result.fields.at( 4 ).at( 0 ) ) == 0.0 );
      TASK_CHECK( result.radiance.isZero() );
   }

   // a ray that misses everything is black with empty fields
   {
      std::vector<Tri> triangles;
      Tri t;
      t.a = Vector3f( 100.0, -10.0, 0.0 );
      t.b = Vector3f(  90.0, -10.0, 0.0 );
      t.c = Vector3f(  95.0,  10.0, 0.0 );
      triangles.push_back( t );
      const std::unique_ptr<Scene> scene( makeScene( triangles, camera ) );

      CoherentConfig config;
      config.lines.push_back( SpectralLine{ 2.0, Vector3f::ONE() } );
      config.surfaces.push_back( makeAbsorb() );

      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.queries == 1 );
      TASK_CHECK( result.terminal_paths == 0 );
      TASK_CHECK( result.fields.empty() );
      TASK_CHECK( result.radiance.isZero() );
   }

   return 0;
}


bool throwsInvalid( const Scene& scene, const CoherentConfig& config )
{
   try
   {
      CoherentTracer tracer( scene, config );
   }
   catch( const std::invalid_argument& )
   {
      return true;
   }
   catch( ... )
   {
      return false;
   }
   return false;
}


int case_configuration_validation()
{
   std::vector<Tri> triangles;
   {
      Tri t;
      t.a = Vector3f(  10.0, -10.0, 2.0 );
      t.b = Vector3f( -10.0, -10.0, 2.0 );
      t.c = Vector3f(   0.0,  10.0, 2.0 );
      triangles.push_back( t );
   }
   const std::unique_ptr<Scene> scene(
      makeScene( triangles, Vector3f( 0.0, 0.0, 0.0 ) ) );

   CoherentConfig valid;
   valid.lines.push_back( SpectralLine{ 2.0, Vector3f( 1.0, 0.5, 0.25 ) } );
   valid.surfaces.push_back(
      makeSource( 3, 0.5, std::vector<double>( 1, 2.0 ) ) );

   // the valid baseline constructs
   {
      const CoherentTracer tracer( *scene, valid );
      TASK_CHECK( valid.lines.size() == 1 );
      TASK_CHECK( valid.surfaces.size() == 1 );
      (void)tracer;
   }

   // invalid line table
   {
      CoherentConfig c( valid );
      c.lines.clear();
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.lines.assign( 17, SpectralLine{ 1.0, Vector3f::ONE() } );
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.lines[0].wavelength = 0.0;
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.lines[0].wavelength = std::numeric_limits<double>::quiet_NaN();
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.lines[0].sensor = Vector3f( -1.0, 0.0, 0.0 );
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }

   // surfaces must match triangle count
   {
      CoherentConfig c( valid );
      c.surfaces.clear();
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.surfaces.push_back( makeAbsorb() );
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }

   // mirror/splitter reflectance range; other kinds ignore reflectance
   {
      CoherentConfig c( valid );
      c.surfaces[0] = makeMirror( 1.5, 0.0 );
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.surfaces[0] = makeSplitter( -0.1, 0.0 );
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.surfaces[0] = makeAbsorb();
      TASK_CHECK( !throwsInvalid( *scene, c ) );
   }

   // non-source intensity must be empty; source length must match
   {
      CoherentConfig c( valid );
      OpticalSurface s = makeAbsorb();
      s.intensity.push_back( 1.0 );
      c.surfaces[0] = s;
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.surfaces[0] = makeSource( 0, 0.0, std::vector<double>() );
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.surfaces[0] = makeSource( 0, 0.0, std::vector<double>( 2, 1.0 ) );
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.surfaces[0] = makeSource( 0, 0.0, std::vector<double>( 1, -2.0 ) );
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.surfaces[0] = makeSource( -1, 0.0, std::vector<double>( 1, 1.0 ) );
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      OpticalSurface s = makeAbsorb();
      s.kind = static_cast<OpticalKind>( 99 );
      c.surfaces[0] = s;
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }

   // budget limits
   {
      CoherentConfig c( valid );
      c.max_events = 0;
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.max_events = 33;
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }
   {
      CoherentConfig c( valid );
      c.max_states = 0;
      TASK_CHECK( throwsInvalid( *scene, c ) );
   }

   // trace direction must be finite and unit length
   {
      const CoherentTracer tracer( *scene, valid );
      bool threw = false;
      try { tracer.trace( Vector3f( 0.0, 0.0, 0.0 ), Vector3f( 0.0, 0.0, 2.0 ) ); }
      catch( const std::invalid_argument& ) { threw = true; }
      TASK_CHECK( threw );
   }
   {
      const CoherentTracer tracer( *scene, valid );
      bool threw = false;
      try { tracer.trace( Vector3f( 0.0, 0.0, 0.0 ), Vector3f( 0.0, 0.0, 0.0 ) ); }
      catch( const std::invalid_argument& ) { threw = true; }
      TASK_CHECK( threw );
   }
   {
      const CoherentTracer tracer( *scene, valid );
      bool threw = false;
      try
      {
         tracer.trace( Vector3f( 0.0, 0.0, 0.0 ),
            Vector3f( std::numeric_limits<double>::quiet_NaN(), 0.0, 1.0 ) );
      }
      catch( const std::invalid_argument& ) { threw = true; }
      TASK_CHECK( threw );
   }

   return 0;
}


// ============================================================================
// transport
// ============================================================================

// Constructive two-arm configuration: source 2 phase cancels the splitter's
// imaginary reflection, so equal arm lengths add in phase.
CoherentConfig constructiveConfig( int group1, int group2, double phase2 )
{
   CoherentConfig config;
   config.lines.push_back( SpectralLine{ 2.0, Vector3f::ONE() } );
   config.surfaces.push_back( makeSplitter( 0.5, 0.0 ) );
   config.surfaces.push_back(
      makeSource( group1, 0.0, std::vector<double>( 1, 1.0 ) ) );
   config.surfaces.push_back(
      makeSource( group2, phase2, std::vector<double>( 1, 1.0 ) ) );
   return config;
}


int case_two_arm_interference()
{
   const Vector3f camera( 0.0, 0.0, -5.0 );
   const Vector3f forward( 0.0, 0.0, 1.0 );

   // equal path lengths, aligned phases: constructive
   {
      const std::unique_ptr<Scene> scene(
         makeScene( twoArmTriangles( 1.0, 1.0 ), camera ) );

      const CoherentTracer tracer( *scene,
         constructiveConfig( 0, 0, -0.5 * PI ) );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.queries == 3 );
      TASK_CHECK( result.terminal_paths == 2 );
      TASK_CHECK( result.truncated_paths == 0 );
      TASK_CHECK( result.fields.size() == 1 );
      TASK_CHECK( nearComplex( result.fields.at( 0 ).at( 0 ),
         std::complex<double>( std::sqrt( 2.0 ), 0.0 ) ) );
      TASK_CHECK( nearVector( result.radiance,
         Vector3f( 2.0, 2.0, 2.0 ) ) );
   }

   // half a wavelength of extra path in the transmitted arm: destructive
   {
      const std::unique_ptr<Scene> scene(
         makeScene( twoArmTriangles( 2.0, 1.0 ), camera ) );

      const CoherentTracer tracer( *scene,
         constructiveConfig( 0, 0, -0.5 * PI ) );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.terminal_paths == 2 );
      TASK_CHECK( result.fields.size() == 1 );
      TASK_CHECK( std::norm( result.fields.at( 0 ).at( 0 ) ) < 1.0e-12 );
      TASK_CHECK( nearVector( result.radiance, Vector3f::ZERO() ) );
   }

   // a quarter wavelength: the intermediate intensity
   {
      const std::unique_ptr<Scene> scene(
         makeScene( twoArmTriangles( 1.5, 1.0 ), camera ) );

      const CoherentTracer tracer( *scene,
         constructiveConfig( 0, 0, -0.5 * PI ) );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( nearVector( result.radiance,
         Vector3f( 1.0, 1.0, 1.0 ) ) );
   }

   // changing one source phase by half a wave flips constructive to
   // destructive at equal path lengths
   {
      const std::unique_ptr<Scene> scene(
         makeScene( twoArmTriangles( 1.0, 1.0 ), camera ) );

      const CoherentTracer tracer( *scene,
         constructiveConfig( 0, 0, 0.5 * PI ) );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.fields.at( 0 ).at( 0 ).real() < 1.0e-9 );
      TASK_CHECK( std::norm( result.fields.at( 0 ).at( 0 ) ) < 1.0e-12 );
      TASK_CHECK( nearVector( result.radiance, Vector3f::ZERO() ) );
   }

   return 0;
}


int case_group_separation()
{
   const Vector3f camera( 0.0, 0.0, -5.0 );
   const Vector3f forward( 0.0, 0.0, 1.0 );

   // same geometry that is destructive within one group, but now split
   // across two groups: intensities add
   const std::unique_ptr<Scene> scene(
      makeScene( twoArmTriangles( 2.0, 1.0 ), camera ) );

   const CoherentTracer tracer( *scene, constructiveConfig( 0, 1, -0.5 * PI ) );
   const CoherentResult result( tracer.trace( camera, forward ) );

   TASK_CHECK( result.terminal_paths == 2 );
   TASK_CHECK( result.fields.size() == 2 );
   TASK_CHECK( nearVector( result.radiance, Vector3f( 1.0, 1.0, 1.0 ) ) );

   // transmitted arm: path 7 / lambda 2 -> half a cycle of propagation phase
   const std::complex<double> transmitted(
      propagation( 7.0, 2.0 ) * std::polar( std::sqrt( 0.5 ), 0.0 ) );
   // reflected arm: path 6 / lambda 2 -> whole cycle; i * -i = 1
   const std::complex<double> reflected(
      propagation( 6.0, 2.0 ) * std::polar( std::sqrt( 0.5 ), 0.5 * PI ) *
      std::polar( 1.0, -0.5 * PI ) );

   TASK_CHECK( nearComplex( result.fields.at( 0 ).at( 0 ), transmitted ) );
   TASK_CHECK( nearComplex( result.fields.at( 1 ).at( 0 ), reflected ) );

   return 0;
}


int case_three_spectral_lines()
{
   const Vector3f camera( 0.0, 0.0, -5.0 );
   const Vector3f forward( 0.0, 0.0, 1.0 );

   const std::unique_ptr<Scene> scene(
      makeScene( twoArmTriangles( 1.0, 1.0 ), camera ) );

   const double lambdas[3] = { 2.0, 3.0, 5.0 };
   const Vector3f sensors[3] = { Vector3f( 1.0, 0.0, 0.0 ),
      Vector3f( 0.5, 0.5, 0.5 ), Vector3f( 0.0, 1.0, 0.0 ) };
   const double I1[3] = { 1.0, 2.0, 3.0 };
   const double I2[3] = { 4.0, 5.0, 6.0 };

   CoherentConfig config;
   for( int i = 0;  i < 3;  ++i )
   {
      config.lines.push_back( SpectralLine{ lambdas[i], sensors[i] } );
   }
   config.surfaces.push_back( makeSplitter( 0.5, 0.1 ) );
   config.surfaces.push_back( makeSource( 0, 0.2,
      std::vector<double>( I1, I1 + 3 ) ) );
   config.surfaces.push_back( makeSource( 0, -0.4,
      std::vector<double>( I2, I2 + 3 ) ) );

   const CoherentTracer tracer( *scene, config );
   const CoherentResult result( tracer.trace( camera, forward ) );

   TASK_CHECK( result.queries == 3 );
   TASK_CHECK( result.terminal_paths == 2 );
   TASK_CHECK( result.fields.size() == 1 );
   TASK_CHECK( result.fields.at( 0 ).size() == 3 );

   Vector3f expectedRadiance;
   for( int i = 0;  i < 3;  ++i )
   {
      const std::complex<double> direct(
         propagation( 6.0, lambdas[i] ) *
         std::polar( std::sqrt( 0.5 ), 0.1 ) *
         std::polar( std::sqrt( I1[i] ), 0.2 ) );
      const std::complex<double> reflected(
         propagation( 6.0, lambdas[i] ) *
         std::polar( std::sqrt( 0.5 ), 0.1 + (0.5 * PI) ) *
         std::polar( std::sqrt( I2[i] ), -0.4 ) );
      const std::complex<double> field( direct + reflected );

      TASK_CHECK( nearComplex( result.fields.at( 0 ).at( i ), field ) );
      expectedRadiance = expectedRadiance +
         (sensors[i] * std::norm( field ));
   }
   TASK_CHECK( nearVector( result.radiance, expectedRadiance ) );

   // geometry topology does not depend on the number of lines
   CoherentConfig single;
   single.lines.assign( 1, config.lines.front() );
   single.surfaces.push_back( makeSplitter( 0.5, 0.1 ) );
   single.surfaces.push_back( makeSource( 0, 0.2, std::vector<double>( 1, I1[0] ) ) );
   single.surfaces.push_back( makeSource( 0, -0.4, std::vector<double>( 1, I2[0] ) ) );
   const CoherentTracer oneLine( *scene, single );
   const CoherentResult singleResult( oneLine.trace( camera, forward ) );

   TASK_CHECK( singleResult.queries == result.queries );
   TASK_CHECK( singleResult.terminal_paths == result.terminal_paths );
   TASK_CHECK( singleResult.truncated_paths == result.truncated_paths );

   return 0;
}


int case_occlusion()
{
   const Vector3f camera( 0.0, 0.0, -5.0 );
   const Vector3f forward( 0.0, 0.0, 1.0 );

   std::vector<Tri> triangles( twoArmTriangles( 1.0, 1.0 ) );
   {
      // absorbing blocker across the transmitted arm, before source 1
      Tri t;
      t.a = Vector3f( -0.8, -8.0, 0.5 );
      t.b = Vector3f(  0.8, -8.0, 0.5 );
      t.c = Vector3f(  0.0,  8.0, 0.5 );
      triangles.push_back( t );
   }

   const std::unique_ptr<Scene> scene( makeScene( triangles, camera ) );

   CoherentConfig config;
   config.lines.push_back( SpectralLine{ 2.0, Vector3f::ONE() } );
   config.surfaces.push_back( makeSplitter( 0.5, 0.0 ) );
   config.surfaces.push_back(
      makeSource( 0, 0.0, std::vector<double>( 1, 1.0 ) ) );
   config.surfaces.push_back(
      makeSource( 0, -0.5 * PI, std::vector<double>( 1, 1.0 ) ) );
   config.surfaces.push_back( makeAbsorb() );

   const CoherentTracer tracer( *scene, config );
   const CoherentResult result( tracer.trace( camera, forward ) );

   TASK_CHECK( result.queries == 3 );
   TASK_CHECK( result.terminal_paths == 1 );
   TASK_CHECK( result.truncated_paths == 0 );
   TASK_CHECK( result.fields.size() == 1 );
   TASK_CHECK( nearComplex( result.fields.at( 0 ).at( 0 ),
      std::polar( std::sqrt( 0.5 ), 0.0 ) ) );
   TASK_CHECK( nearVector( result.radiance, Vector3f( 0.5, 0.5, 0.5 ) ) );

   return 0;
}


int case_depth_truncation()
{
   const Vector3f camera( 0.0, 0.0, -5.0 );
   const Vector3f forward( 0.0, 0.0, 1.0 );
   const double   lambda = 4.0;
   const double   Rm     = 0.64;
   const double   phim   = 0.3;
   const double   I      = 2.0;
   const double   p      = 0.1;

   std::vector<Tri> triangles;
   {
      // mirror 1 in plane z = x, reflecting +z to +x
      Tri t;
      t.a = Vector3f( -1.0, -2.0, -1.0 );
      t.b = Vector3f( -1.0,  2.0, -1.0 );
      t.c = Vector3f(  2.0,  0.0,  2.0 );
      triangles.push_back( t );
   }
   {
      // mirror 2 in plane x - z = 2, reflecting +x to +z
      Tri t;
      t.a = Vector3f( 1.0, -2.0, -1.0 );
      t.b = Vector3f( 1.0,  2.0, -1.0 );
      t.c = Vector3f( 4.0,  0.0,  2.0 );
      triangles.push_back( t );
   }
   {
      // source facing -z at (2,0,1)
      Tri t;
      t.a = Vector3f(  4.0, -10.0, 1.0 );
      t.b = Vector3f(  0.0, -10.0, 1.0 );
      t.c = Vector3f(  2.0,  10.0, 1.0 );
      triangles.push_back( t );
   }

   const std::unique_ptr<Scene> scene( makeScene( triangles, camera ) );

   CoherentConfig config;
   config.lines.push_back( SpectralLine{ lambda, Vector3f::ONE() } );
   config.surfaces.push_back( makeMirror( Rm, phim ) );
   config.surfaces.push_back( makeMirror( 1.0, 0.0 ) );
   config.surfaces.push_back( makeSource( 3, p, std::vector<double>( 1, I ) ) );
   config.max_events = 3;

   // source as the max_events-th hit still contributes
   {
      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.queries == 3 );
      TASK_CHECK( result.terminal_paths == 1 );
      TASK_CHECK( result.truncated_paths == 0 );
      TASK_CHECK( nearVector( result.radiance,
         Vector3f( Rm * I, Rm * I, Rm * I ) ) );
      TASK_CHECK( nearComplex( result.fields.at( 3 ).at( 0 ),
         propagation( 8.0, lambda ) * std::polar( std::sqrt( Rm ), phim ) *
         std::polar( std::sqrt( I ), p ) ) );
   }

   // one event short: the outgoing mirror branch is truncated
   {
      config.max_events = 2;
      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.queries == 2 );
      TASK_CHECK( result.terminal_paths == 0 );
      TASK_CHECK( result.truncated_paths == 1 );
      TASK_CHECK( result.fields.empty() );
      TASK_CHECK( result.radiance.isZero() );
   }

   // two events short: truncated at the first mirror
   {
      config.max_events = 1;
      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.queries == 1 );
      TASK_CHECK( result.truncated_paths == 1 );
      TASK_CHECK( result.radiance.isZero() );
   }

   // a zero mirror coefficient is not a truncation
   {
      config.max_events = 1;
      config.surfaces[0] = makeMirror( 0.0, 0.0 );
      const CoherentTracer tracer( *scene, config );
      const CoherentResult result( tracer.trace( camera, forward ) );

      TASK_CHECK( result.queries == 1 );
      TASK_CHECK( result.truncated_paths == 0 );
      TASK_CHECK( result.radiance.isZero() );
   }

   return 0;
}


int case_budget_and_isolation()
{
   const Vector3f camera( 0.0, 0.0, -5.0 );
   const Vector3f forward( 0.0, 0.0, 1.0 );

   const std::unique_ptr<Scene> scene(
      makeScene( twoArmTriangles( 1.0, 1.0 ), camera ) );

   CoherentConfig generous( constructiveConfig( 0, 0, -0.5 * PI ) );

   // repeated traces never accumulate counts or fields
   {
      const CoherentTracer tracer( *scene, generous );
      const CoherentResult first( tracer.trace( camera, forward ) );
      const CoherentResult second( tracer.trace( camera, forward ) );

      TASK_CHECK( first.queries == second.queries );
      TASK_CHECK( first.terminal_paths == second.terminal_paths );
      TASK_CHECK( nearVector( first.radiance, second.radiance ) );
   }

   // interleaved traces of two instances stay independent
   {
      const CoherentTracer tracerA( *scene, generous );
      const CoherentTracer tracerB( *scene, generous );
      const CoherentResult a1( tracerA.trace( camera, forward ) );
      const CoherentResult b1( tracerB.trace( camera, forward ) );
      const CoherentResult a2( tracerA.trace( camera, forward ) );

      TASK_CHECK( a1.queries == a2.queries );
      TASK_CHECK( b1.queries == a2.queries );
      TASK_CHECK( nearVector( a1.radiance, a2.radiance ) );
      TASK_CHECK( nearVector( b1.radiance, a2.radiance ) );
   }

   // an exhausted query budget throws instead of returning a partial result
   {
      CoherentConfig tight( generous );
      tight.max_states = 2;
      const CoherentTracer tracer( *scene, tight );
      bool threw = false;
      try { (void)tracer.trace( camera, forward ); }
      catch( const std::runtime_error& ) { threw = true; }
      TASK_CHECK( threw );
   }
   {
      CoherentConfig tight( generous );
      tight.max_states = 1;
      const CoherentTracer tracer( *scene, tight );
      bool threw = false;
      try { (void)tracer.trace( camera, forward ); }
      catch( const std::runtime_error& ) { threw = true; }
      TASK_CHECK( threw );
   }

   // exactly the needed allowance succeeds
   {
      CoherentConfig exact( generous );
      exact.max_states = 3;
      const CoherentTracer tracer( *scene, exact );
      const CoherentResult result( tracer.trace( camera, forward ) );
      TASK_CHECK( result.queries == 3 );
      TASK_CHECK( nearVector( result.radiance, Vector3f( 2.0, 2.0, 2.0 ) ) );
   }

   return 0;
}


int case_scene_triangle_access()
{
   const std::unique_ptr<Scene> scene(
      makeScene( twoArmTriangles( 1.0, 1.0 ), Vector3f( 0.0, 0.0, -5.0 ) ) );

   TASK_CHECK( scene->getTriangleCount() == 3 );
   TASK_CHECK( scene->getTriangle( 0 ).getArea() > 0.0 );
   TASK_CHECK( scene->getTriangle( 2 ).getArea() > 0.0 );

   bool threwLow = false;
   try { (void)scene->getTriangle( -1 ); }
   catch( const std::out_of_range& ) { threwLow = true; }
   TASK_CHECK( threwLow );

   bool threwHigh = false;
   try { (void)scene->getTriangle( scene->getTriangleCount() ); }
   catch( const std::out_of_range& ) { threwHigh = true; }
   TASK_CHECK( threwHigh );

   return 0;
}


// ============================================================================
// camera
// ============================================================================

std::unique_ptr<Camera> makeCamera( const Vector3f& eye, const Vector3f& view )
{
   std::ostringstream out;
   out.precision( 17 );
   out << '(' << eye[0] << ' ' << eye[1] << ' ' << eye[2] << ") "
       << '(' << view[0] << ' ' << view[1] << ' ' << view[2] << ") 10";

   std::istringstream in( out.str() );
   return std::unique_ptr<Camera>( new Camera( in ) );
}


std::unique_ptr<Image> makeImage( const int width, const int height )
{
   std::ostringstream out;
   out << width << ' ' << height;
   std::istringstream in( out.str() );
   return std::unique_ptr<Image>( new Image( in ) );
}


int case_frame_average_and_determinism()
{
   const Vector3f cameraPosition( 0.0, 0.0, -5.0 );

   const std::unique_ptr<Scene> scene(
      makeScene( twoArmTriangles( 1.0, 1.0 ), cameraPosition ) );
   const CoherentTracer tracer( *scene,
      constructiveConfig( 0, 0, -0.5 * PI ) );
   const std::unique_ptr<Camera> camera(
      makeCamera( cameraPosition, Vector3f( 0.0, 0.0, 1.0 ) ) );

   // two frames, then the two-frame mean
   {
      Random random;
      const std::unique_ptr<Image> image( makeImage( 1, 1 ) );

      camera->getCoherentFrame( tracer, random, *image );
      const Vector3f first( image->getLinearPixel( 0, 0, 1 ) );
      const Random afterFirst( random );

      camera->getCoherentFrame( tracer, random, *image );
      const Vector3f total( image->getLinearPixel( 0, 0, 1 ) );
      const Vector3f mean( image->getLinearPixel( 0, 0, 2 ) );

      // frame two rendered independently from the same stream state
      const std::unique_ptr<Image> other( makeImage( 1, 1 ) );
      Random otherRandom( afterFirst );
      camera->getCoherentFrame( tracer, otherRandom, *other );
      const Vector3f second( other->getLinearPixel( 0, 0, 1 ) );

      TASK_CHECK( first[0] > 0.5 );
      TASK_CHECK( second[0] > 0.5 );
      TASK_CHECK( nearVector( total, first + second ) );
      TASK_CHECK( nearVector( mean, (first + second) * 0.5 ) );
      TASK_CHECK( nearVector( mean, total * 0.5 ) );

      // deterministic: identical stream state gives an identical frame
      const std::unique_ptr<Image> repeat( makeImage( 1, 1 ) );
      Random repeatRandom( afterFirst );
      camera->getCoherentFrame( tracer, repeatRandom, *repeat );
      TASK_CHECK( nearVector( repeat->getLinearPixel( 0, 0, 1 ), second ) );
   }

   // the coherent frame consumes exactly two jitter reals per pixel and the
   // tracer itself consumes none
   {
      Random random;
      const Random untouched( random );
      const std::unique_ptr<Image> image( makeImage( 1, 1 ) );
      camera->getCoherentFrame( tracer, random, *image );

      Random advanced( untouched );
      advanced.getReal64();
      advanced.getReal64();

      TASK_CHECK( random.getInt32u() == advanced.getInt32u() );
      TASK_CHECK( random.getInt32u() == advanced.getInt32u() );
      TASK_CHECK( random.getInt32u() == advanced.getInt32u() );
   }

   // tracing alone does not advance the random generator at all
   {
      Random random;
      const Random untouched( random );
      (void)tracer.trace( cameraPosition, Vector3f( 0.0, 0.0, 1.0 ) );
      TASK_CHECK( random.getInt32u() == untouched.getInt32u() );
      TASK_CHECK( random.getInt32u() == untouched.getInt32u() );
   }

   // linear pixel argument checking
   {
      const std::unique_ptr<Image> image( makeImage( 2, 1 ) );
      bool threw = false;
      try { (void)image->getLinearPixel( 2, 0, 1 ); }
      catch( const std::invalid_argument& ) { threw = true; }
      TASK_CHECK( threw );

      threw = false;
      try { (void)image->getLinearPixel( 0, -1, 1 ); }
      catch( const std::invalid_argument& ) { threw = true; }
      TASK_CHECK( threw );

      threw = false;
      try { (void)image->getLinearPixel( 0, 0, 0 ); }
      catch( const std::invalid_argument& ) { threw = true; }
      TASK_CHECK( threw );
   }

   return 0;
}


int case_frame_rollback()
{
   const Vector3f cameraPosition( 0.0, 0.0, 0.0 );

   // A 2x1 view. The camera loop reaches x=1 first (right ray, x > 0) and
   // then x=0 (left ray, x < 0). A half-plane splitter at z = 50 covers only
   // x <= 0, so the right ray reaches the source directly (one query) while
   // the left ray additionally waits on the splitter (two queries). All
   // triangle coordinates are symmetric about x = 0.
   std::vector<Tri> triangles;
   {
      Tri t;
      t.a = Vector3f( -20.0, -20.0, 50.0 );
      t.b = Vector3f(   0.0, -20.0, 50.0 );
      t.c = Vector3f(   0.0,  20.0, 50.0 );
      triangles.push_back( t );
   }
   {
      Tri t;
      t.a = Vector3f( -20.0, -20.0, 50.0 );
      t.b = Vector3f(   0.0,  20.0, 50.0 );
      t.c = Vector3f( -20.0,  20.0, 50.0 );
      triangles.push_back( t );
   }
   {
      Tri t;
      t.a = Vector3f(  20.0, -20.0, 100.0 );
      t.b = Vector3f( -20.0, -20.0, 100.0 );
      t.c = Vector3f(   0.0,  20.0, 100.0 );
      triangles.push_back( t );
   }

   const std::unique_ptr<Scene> scene( makeScene( triangles, cameraPosition ) );
   const std::unique_ptr<Camera> camera(
      makeCamera( cameraPosition, Vector3f( 0.0, 0.0, 1.0 ) ) );

   CoherentConfig config;
   config.lines.push_back( SpectralLine{ 2.0, Vector3f::ONE() } );
   config.surfaces.push_back( makeSplitter( 0.0, 0.0 ) );
   config.surfaces.push_back( makeSplitter( 0.0, 0.0 ) );
   config.surfaces.push_back(
      makeSource( 0, 0.0, std::vector<double>( 1, 1.0 ) ) );

   // budget of one query: the first pixel succeeds, the second throws
   {
      config.max_states = 1;
      const CoherentTracer failing( *scene, config );

      Random random;
      const Random randomBefore( random );

      const std::unique_ptr<Image> image( makeImage( 2, 1 ) );
      image->addToPixel( 0, 0, Vector3f( 1.0, 2.0, 3.0 ) );
      image->addToPixel( 1, 0, Vector3f( 4.0, 5.0, 6.0 ) );

      bool threw = false;
      try { camera->getCoherentFrame( failing, random, *image ); }
      catch( const std::runtime_error& ) { threw = true; }
      TASK_CHECK( threw );

      // the existing image contents survive untouched
      TASK_CHECK( nearVector( image->getLinearPixel( 0, 0, 1 ),
         Vector3f( 1.0, 2.0, 3.0 ) ) );
      TASK_CHECK( nearVector( image->getLinearPixel( 1, 0, 1 ),
         Vector3f( 4.0, 5.0, 6.0 ) ) );

      // the input random stream is unchanged
      TASK_CHECK( random.getInt32u() == randomBefore.getInt32u() );
      TASK_CHECK( random.getInt32u() == randomBefore.getInt32u() );
      TASK_CHECK( random.getInt32u() == randomBefore.getInt32u() );
   }

   // a budget of two queries completes both pixels and advances the stream
   {
      config.max_states = 2;
      const CoherentTracer good( *scene, config );

      Random random;
      const Random randomBefore( random );

      const std::unique_ptr<Image> image( makeImage( 2, 1 ) );
      image->addToPixel( 0, 0, Vector3f( 1.0, 2.0, 3.0 ) );
      image->addToPixel( 1, 0, Vector3f( 4.0, 5.0, 6.0 ) );

      camera->getCoherentFrame( good, random, *image );

      // both pixels gained their direct source intensity on top
      TASK_CHECK( nearVector( image->getLinearPixel( 0, 0, 1 ),
         Vector3f( 2.0, 3.0, 4.0 ) ) );
      TASK_CHECK( nearVector( image->getLinearPixel( 1, 0, 1 ),
         Vector3f( 5.0, 6.0, 7.0 ) ) );

      Random advanced( randomBefore );
      advanced.getReal64();
      advanced.getReal64();
      advanced.getReal64();
      advanced.getReal64();
      TASK_CHECK( random.getInt32u() == advanced.getInt32u() );
      TASK_CHECK( random.getInt32u() == advanced.getInt32u() );
   }

   return 0;
}


int case_ordinary_path_unchanged()
{
   // A plain diffuse scene with a single emitting triangle, exactly as the
   // baseline test uses; the ordinary path must keep its results.
   std::istringstream data(
      "(0 0 0) (0 0 0)\n"
      "(-20 -20 2) (0 20 2) (20 -20 2) (0 0 0) (4 9 16)\n" );
   data.exceptions( std::ios::badbit | std::ios::eofbit );
   Scene scene( data, Vector3f( 0.0, 0.0, 0.0 ) );

   Random random;
   RayTracer rayTracer( scene );
   const Vector3f radiance(
      rayTracer.getRadiance( Vector3f( 0.0, 0.0, 0.0 ),
         Vector3f( 0.0, 0.0, 1.0 ), random ) );
   TASK_CHECK( nearVector( radiance, Vector3f( 4.0, 9.0, 16.0 ) ) );

   const std::unique_ptr<Camera> camera(
      makeCamera( Vector3f( 0.0, 0.0, 0.0 ), Vector3f( 0.0, 0.0, 1.0 ) ) );

   const std::unique_ptr<Image> image( makeImage( 2, 2 ) );
   Random frameRandom;
   camera->getFrame( scene, frameRandom, *image );

   for( int y = 0;  y < 2;  ++y )
   {
      for( int x = 0;  x < 2;  ++x )
      {
         TASK_CHECK( nearVector( image->getLinearPixel( x, y, 1 ),
            Vector3f( 4.0, 9.0, 16.0 ) ) );
      }
   }

   // PPM formatting is still the original tone-mapped P6 output
   {
      const std::unique_ptr<Image> second( makeImage( 2, 2 ) );
      Random secondRandom;
      camera->getFrame( scene, secondRandom, *second );

      std::ostringstream out1;
      std::ostringstream out2;
      image->getFormatted( out1, 1 );
      second->getFormatted( out2, 1 );
      TASK_CHECK( out1.str() == out2.str() );
      TASK_CHECK( out1.str().compare( 0, 2, "P6" ) == 0 );
   }

   return 0;
}

}




const struct task_case task_cases[] =
{
   { "optics", "splitter_coefficients",      case_splitter_coefficients },
   { "optics", "splitter_ports",             case_splitter_ports },
   { "optics", "mirror_reflection",          case_mirror_reflection },
   { "optics", "source_sidedness_and_absorb",case_source_sidedness_and_absorb },
   { "optics", "configuration_validation",   case_configuration_validation },

   { "transport", "two_arm_interference",    case_two_arm_interference },
   { "transport", "group_separation",        case_group_separation },
   { "transport", "three_spectral_lines",    case_three_spectral_lines },
   { "transport", "occlusion",               case_occlusion },
   { "transport", "depth_truncation",        case_depth_truncation },
   { "transport", "budget_and_isolation",    case_budget_and_isolation },
   { "transport", "scene_triangle_access",   case_scene_triangle_access },

   { "camera", "frame_average_and_determinism", case_frame_average_and_determinism },
   { "camera", "frame_rollback",             case_frame_rollback },
   { "camera", "ordinary_path_unchanged",    case_ordinary_path_unchanged },
};

const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[0] );
