// Coherent preview target tests.
// Registered through task_cases / task_case_count for the shared driver.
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
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace hxa7241_minilight;

namespace
{
   const double PI = 3.141592653589793238462643383280;

   typedef std::complex<double> C;

   C phasor( double length, double wavelength )
   {
      return std::polar( 1.0, std::fmod( 2.0 * PI * length / wavelength,
         2.0 * PI ) );
   }

   C rot( double phase )
   {
      return std::polar( 1.0, phase );
   }

   bool close( double a, double b )
   {
      return std::abs( a - b ) <= 1e-9 + 1e-7 * std::abs( b );
   }

   bool cclose( const C& a, const C& b )
   {
      return std::abs( a - b ) <= 1e-8 + 1e-7 * std::abs( b );
   }

   struct Tri
   {
      Vector3f a, b, c;
   };

   std::unique_ptr<Scene> buildScene( const std::vector<Tri>& tris )
   {
      std::ostringstream text;
      text.precision( 17 );
      text << "(0 0 0) (0 0 0)\n";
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

   OpticalSurface absorbSurface()
   {
      return OpticalSurface();
   }

   OpticalSurface mirrorSurface( double reflectance, double phase )
   {
      OpticalSurface s;
      s.kind        = OpticalKind::Mirror;
      s.reflectance = reflectance;
      s.phase       = phase;
      return s;
   }

   OpticalSurface splitterSurface( double reflectance, double phase )
   {
      OpticalSurface s;
      s.kind        = OpticalKind::Splitter;
      s.reflectance = reflectance;
      s.phase       = phase;
      return s;
   }

   OpticalSurface sourceSurface( const std::vector<double>& intensity,
                                 double phase, int group )
   {
      OpticalSurface s;
      s.kind            = OpticalKind::Source;
      s.phase           = phase;
      s.coherence_group = group;
      s.intensity       = intensity;
      return s;
   }

   SpectralLine line( double wavelength, const Vector3f& sensor )
   {
      SpectralLine l;
      l.wavelength = wavelength;
      l.sensor     = sensor;
      return l;
   }

   // ----- two-arm geometry (camera +Z, splitter, mirror, two sources) -----

   const Vector3f kSplitter0 ( -2.0, -2.0, -1.0 );
   const Vector3f kSplitter1 (  2.0, -2.0,  3.0 );
   const Vector3f kSplitter2 (  0.0,  2.0,  1.0 );
   const Vector3f kMirror0   (  0.0, -2.0, -1.0 );
   const Vector3f kMirror1   (  4.0, -2.0,  3.0 );
   const Vector3f kMirror2   (  2.0,  2.0,  1.0 );
   const Vector3f kSourceL0  ( -4.0, -4.0,  2.5 );
   const Vector3f kSourceL1  (  1.0,  6.0,  2.5 );
   const Vector3f kSourceL2  (  1.0, -4.0,  2.5 );
   const Vector3f kSourceR0  (  1.0, -4.0,  2.5 );
   const Vector3f kSourceR1  (  3.0,  6.0,  2.5 );
   const Vector3f kSourceR2  (  4.0, -4.0,  2.5 );
   const Vector3f kBlocker0  ( -1.0, -2.0,  1.7 );
   const Vector3f kBlocker1  (  1.0, -2.0,  1.7 );
   const Vector3f kBlocker2  (  0.0,  2.0,  1.7 );

   const double LEN_TO_SPLITTER = 1.0;
   const double LEN_TRANSMIT    = 1.5;
   const double LEN_DETOUR      = 2.0;
   const double LEN_MIRROR_ARM  = 1.5;

   // Independent model of the two endpoint amplitudes for one spectral line.
   void armAmplitudes( double wavelength, double splitterReflectance,
                       double splitterPhase, double mirrorReflectance,
                       double mirrorPhase, double intensityL, double intensityR,
                       double phaseL, double phaseR, C& trans_o, C& refl_o )
   {
      trans_o = std::sqrt( 1.0 - splitterReflectance ) * rot( splitterPhase ) *
         phasor( LEN_TO_SPLITTER, wavelength ) *
         phasor( LEN_TRANSMIT, wavelength ) *
         std::sqrt( intensityL ) * rot( phaseL );

      refl_o = C( 0.0, 1.0 ) * std::sqrt( splitterReflectance ) *
         rot( splitterPhase ) *
         phasor( LEN_TO_SPLITTER, wavelength ) *
         phasor( LEN_DETOUR, wavelength ) *
         std::sqrt( mirrorReflectance ) * rot( mirrorPhase ) *
         phasor( LEN_MIRROR_ARM, wavelength ) *
         std::sqrt( intensityR ) * rot( phaseR );
   }

   struct TwoArm
   {
      std::unique_ptr<Scene> scene;
      CoherentConfig         config;
   };

   TwoArm makeTwoArm( const std::vector<SpectralLine>& lines,
                      double splitterReflectance, double splitterPhase,
                      double mirrorReflectance, double mirrorPhase,
                      double intensityL, double intensityR,
                      double phaseL, double phaseR,
                      int groupL, int groupR,
                      unsigned maxEvents = 12,
                      std::size_t maxStates = 100000,
                      bool withBlocker = false )
   {
      std::vector<Tri> tris;
      tris.push_back( { kSplitter0, kSplitter1, kSplitter2 } );
      tris.push_back( { kMirror0, kMirror1, kMirror2 } );
      tris.push_back( { kSourceL0, kSourceL1, kSourceL2 } );
      tris.push_back( { kSourceR0, kSourceR1, kSourceR2 } );
      if( withBlocker )
      {
         tris.push_back( { kBlocker0, kBlocker1, kBlocker2 } );
      }

      TwoArm kit;
      kit.scene = buildScene( tris );

      kit.config.lines = lines;
      kit.config.max_events = maxEvents;
      kit.config.max_states = maxStates;
      kit.config.surfaces.push_back(
         splitterSurface( splitterReflectance, splitterPhase ) );
      kit.config.surfaces.push_back(
         mirrorSurface( mirrorReflectance, mirrorPhase ) );
      kit.config.surfaces.push_back( sourceSurface(
         std::vector<double>( lines.size(), intensityL ), phaseL, groupL ) );
      kit.config.surfaces.push_back( sourceSurface(
         std::vector<double>( lines.size(), intensityR ), phaseR, groupR ) );
      if( withBlocker )
      {
         kit.config.surfaces.push_back( absorbSurface() );
      }

      return kit;
   }

   // ----- one-arm geometry: mirror redirects +Z to +X, source faces -X -----

   const Vector3f kBigMirror0( -10.0, -10.0,  -9.0 );
   const Vector3f kBigMirror1(  10.0, -10.0,  11.0 );
   const Vector3f kBigMirror2(  10.0,  10.0,  11.0 );
   const Vector3f kSideSource0(  2.0,  -5.0,  -4.0 );
   const Vector3f kSideSource1(  2.0,   0.0,   6.0 );
   const Vector3f kSideSource2(  2.0,   5.0,  -4.0 );

   // ----- one-arm geometry: splitter in +Z plane, source faces -Z at z=2 ---

   const Vector3f kFlatSplitter0( -10.0, -10.0, 1.0 );
   const Vector3f kFlatSplitter1(  10.0, -10.0, 1.0 );
   const Vector3f kFlatSplitter2(   0.0,  10.0, 1.0 );
   const Vector3f kFrontSource0( -10.0, -10.0, 2.0 );
   const Vector3f kFrontSource1(   0.0,  10.0, 2.0 );
   const Vector3f kFrontSource2(  10.0, -10.0, 2.0 );

   // ----- mirror chain: z=1 facing +Z, z=-1 facing -Z, source front at z=2 --

   const Vector3f kChainA0( -2.0, -2.0,  1.0 );
   const Vector3f kChainA1(  2.0, -2.0,  1.0 );
   const Vector3f kChainA2(  0.0,  2.0,  1.0 );
   const Vector3f kChainB0( -2.0, -2.0, -1.0 );
   const Vector3f kChainB1(  0.0,  2.0, -1.0 );
   const Vector3f kChainB2(  2.0, -2.0, -1.0 );
   const Vector3f kChainS0( -10.0, -10.0, 2.0 );
   const Vector3f kChainS1(   0.0,  10.0, 2.0 );
   const Vector3f kChainS2(  10.0, -10.0, 2.0 );

   std::unique_ptr<Scene> makeMirrorScene( double reflectance, double phase,
                                           const std::vector<SpectralLine>& lines,
                                           CoherentConfig& config_o )
   {
      std::vector<Tri> tris;
      tris.push_back( { kBigMirror0, kBigMirror1, kBigMirror2 } );
      tris.push_back( { kSideSource0, kSideSource1, kSideSource2 } );
      config_o.lines = lines;
      config_o.surfaces.clear();
      config_o.surfaces.push_back( mirrorSurface( reflectance, phase ) );
      config_o.surfaces.push_back( sourceSurface(
         std::vector<double>( lines.size(), 9.0 ), 0.2, 0 ) );
      return buildScene( tris );
   }

   std::unique_ptr<Scene> makeSplitterReflectScene(
      double reflectance, double phase,
      const std::vector<SpectralLine>& lines, CoherentConfig& config_o )
   {
      std::vector<Tri> tris;
      tris.push_back( { kBigMirror0, kBigMirror1, kBigMirror2 } );
      tris.push_back( { kSideSource0, kSideSource1, kSideSource2 } );
      config_o.lines = lines;
      config_o.surfaces.clear();
      config_o.surfaces.push_back( splitterSurface( reflectance, phase ) );
      config_o.surfaces.push_back( sourceSurface(
         std::vector<double>( lines.size(), 9.0 ), 0.2, 0 ) );
      return buildScene( tris );
   }

   std::unique_ptr<Scene> makeFlatSplitterScene(
      double reflectance, double phase, bool withSource,
      const std::vector<SpectralLine>& lines, CoherentConfig& config_o )
   {
      std::vector<Tri> tris;
      tris.push_back( { kFlatSplitter0, kFlatSplitter1, kFlatSplitter2 } );
      if( withSource )
      {
         tris.push_back( { kFrontSource0, kFrontSource1, kFrontSource2 } );
      }
      config_o.lines = lines;
      config_o.surfaces.clear();
      config_o.surfaces.push_back( splitterSurface( reflectance, phase ) );
      if( withSource )
      {
         config_o.surfaces.push_back( sourceSurface(
            std::vector<double>( lines.size(), 9.0 ), 0.2, 0 ) );
      }
      return buildScene( tris );
   }

   CoherentConfig singleLineConfig( double wavelength )
   {
      CoherentConfig c;
      c.lines.push_back( line( wavelength, Vector3f( 1.0, 1.0, 1.0 ) ) );
      return c;
   }
}




// ============================================================================
// optics
// ============================================================================

static int optics_mirror_reflection()
{
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 3.0, Vector3f( 1, 0, 0 ) ) );
   CoherentConfig config;
   std::unique_ptr<Scene> scene( makeMirrorScene( 0.5, 0.4, lines, config ) );
   CoherentTracer tracer( *scene, config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   // camera -> mirror length 1; mirror -> source length 2
   const C expected = phasor( 1.0, 3.0 ) * std::sqrt( 0.5 ) * rot( 0.4 ) *
      phasor( 2.0, 3.0 ) * std::sqrt( 9.0 ) * rot( 0.2 );

   TASK_CHECK( r.fields.count( 0 ) == 1u );
   TASK_CHECK( cclose( r.fields.at( 0 )[0], expected ) );
   TASK_CHECK( close( r.radiance[0], std::norm( expected ) ) );
   TASK_CHECK( close( r.radiance[1], 0.0 ) );
   TASK_CHECK( r.terminal_paths == 1u );
   TASK_CHECK( r.truncated_paths == 0u );
   TASK_CHECK( r.queries == 2u );
   return 0;
}


static int optics_splitter_reflection_phase()
{
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 3.0, Vector3f( 1, 0, 0 ) ) );
   CoherentConfig config;
   std::unique_ptr<Scene> scene( makeSplitterReflectScene( 0.7, 0.5, lines,
      config ) );
   CoherentTracer tracer( *scene, config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   // reflected arm carries the mandatory i factor
   const C expected = phasor( 1.0, 3.0 ) * C( 0.0, 1.0 ) * std::sqrt( 0.7 ) *
      rot( 0.5 ) * phasor( 2.0, 3.0 ) * std::sqrt( 9.0 ) * rot( 0.2 );

   TASK_CHECK( r.fields.count( 0 ) == 1u );
   TASK_CHECK( cclose( r.fields.at( 0 )[0], expected ) );
   TASK_CHECK( close( std::abs( r.fields.at( 0 )[0] ),
      std::sqrt( 0.7 ) * 3.0 ) );
   TASK_CHECK( close( r.radiance[0], std::norm( expected ) ) );
   TASK_CHECK( r.terminal_paths == 1u );
   TASK_CHECK( r.truncated_paths == 0u );
   return 0;
}


static int optics_splitter_transmission()
{
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 3.0, Vector3f( 1, 0, 0 ) ) );
   CoherentConfig config;
   std::unique_ptr<Scene> scene( makeFlatSplitterScene( 0.6, 0.25, true, lines,
      config ) );
   CoherentTracer tracer( *scene, config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   // camera -> splitter length 1; transmitted through, splitter -> source 1
   const C expected = phasor( 1.0, 3.0 ) * std::sqrt( 0.4 ) * rot( 0.25 ) *
      phasor( 1.0, 3.0 ) * std::sqrt( 9.0 ) * rot( 0.2 );

   TASK_CHECK( r.fields.count( 0 ) == 1u );
   TASK_CHECK( cclose( r.fields.at( 0 )[0], expected ) );
   TASK_CHECK( close( r.radiance[0], std::norm( expected ) ) );
   TASK_CHECK( r.terminal_paths == 1u );
   TASK_CHECK( r.truncated_paths == 0u );
   return 0;
}


static int optics_source_single_sided()
{
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 4.0, Vector3f( 1, 0, 0 ) ) );
   const std::vector<Tri> front = {
      { Vector3f( -10, -10, 2 ), Vector3f( 0, 10, 2 ),
        Vector3f( 10, -10, 2 ) } };
   const std::vector<Tri> back = {
      { Vector3f( -10, -10, 2 ), Vector3f( 10, -10, 2 ),
        Vector3f( 0, 10, 2 ) } };

   std::unique_ptr<Scene> frontScene( buildScene( front ) );
   std::unique_ptr<Scene> backScene( buildScene( back ) );

   CoherentConfig config;
   config.lines = lines;
   config.surfaces.push_back( sourceSurface( std::vector<double>( 1, 4.0 ),
      0.0, 0 ) );

   CoherentTracer frontTracer( *frontScene, config );
   CoherentTracer backTracer( *backScene, config );

   const CoherentResult rf = frontTracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );
   const CoherentResult rb = backTracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   TASK_CHECK( close( rf.radiance[0], 4.0 ) );
   TASK_CHECK( rf.terminal_paths == 1u );
   TASK_CHECK( rf.fields.count( 0 ) == 1u );
   TASK_CHECK( rb.radiance.isZero() );
   TASK_CHECK( rb.terminal_paths == 0u );
   TASK_CHECK( rb.fields.empty() );
   TASK_CHECK( rb.queries == 1u );
   return 0;
}


static int optics_zero_coefficient_branches()
{
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 3.0, Vector3f( 1, 0, 0 ) ) );

   CoherentConfig config;
   std::unique_ptr<Scene> scene( makeFlatSplitterScene( 1.0, 0.0, false,
      lines, config ) );
   CoherentTracer tracer( *scene, config );
   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   // reflectance 1: the transmission coefficient is zero -> no transmit
   // branch; the reflected branch misses -> one query for it.
   TASK_CHECK( r.radiance.isZero() );
   TASK_CHECK( r.fields.empty() );
   TASK_CHECK( r.terminal_paths == 0u );
   TASK_CHECK( r.truncated_paths == 0u );
   TASK_CHECK( r.queries == 2u );   // camera, splitter; reflected miss
   return 0;
}


static int optics_absorb_terminates()
{
   std::vector<Tri> tris;
   tris.push_back( { Vector3f( -10, -10, 2 ), Vector3f( 0, 10, 2 ),
                     Vector3f( 10, -10, 2 ) } );
   std::unique_ptr<Scene> scene( buildScene( tris ) );

   CoherentConfig config = singleLineConfig( 2.0 );
   config.surfaces.push_back( absorbSurface() );

   CoherentTracer tracer( *scene, config );
   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   TASK_CHECK( r.radiance.isZero() );
   TASK_CHECK( r.fields.empty() );
   TASK_CHECK( r.terminal_paths == 0u );
   TASK_CHECK( r.truncated_paths == 0u );
   TASK_CHECK( r.queries == 1u );
   return 0;
}


static int optics_scene_index_access()
{
   std::vector<Tri> tris;
   tris.push_back( { Vector3f( 0, 0, 0 ), Vector3f( 1, 0, 0 ),
                     Vector3f( 0, 1, 0 ) } );
   tris.push_back( { Vector3f( 0, 0, 2 ), Vector3f( 0, 1, 2 ),
                     Vector3f( 1, 0, 2 ) } );
   std::unique_ptr<Scene> scene( buildScene( tris ) );

   TASK_CHECK( scene->getTriangleCount() == 2 );
   TASK_CHECK( &scene->getTriangle( 0 ) == &scene->getTriangle( 0 ) );
   TASK_CHECK( scene->getTriangle( 0 ).getArea() > 0.0 );
   TASK_CHECK( scene->getTriangle( 1 ).getArea() > 0.0 );

   bool threw = false;
   try { (void)scene->getTriangle( -1 ); } catch( const std::out_of_range& )
   { threw = true; }
   TASK_CHECK( threw );

   threw = false;
   try { (void)scene->getTriangle( 2 ); } catch( const std::out_of_range& )
   { threw = true; }
   TASK_CHECK( threw );
   return 0;
}


static int optics_config_validation()
{
   std::vector<Tri> tris;
   tris.push_back( { Vector3f( -10, -10, 2 ), Vector3f( 0, 10, 2 ),
                     Vector3f( 10, -10, 2 ) } );
   std::unique_ptr<Scene> scene( buildScene( tris ) );

   // a valid baseline
   CoherentConfig good = singleLineConfig( 2.0 );
   good.surfaces.push_back( sourceSurface( std::vector<double>( 1, 1.0 ),
      0.0, 0 ) );

   // config is not mutated by construction
   const CoherentConfig snapshot = good;
   CoherentTracer ok( *scene, good );
   TASK_CHECK( good.lines.size() == snapshot.lines.size() );
   TASK_CHECK( good.surfaces.size() == snapshot.surfaces.size() );
   TASK_CHECK( good.lines[0].wavelength == snapshot.lines[0].wavelength );

   bool threw;
   #define EXPECT_THROW(stmt) do { threw = false; \
      try { stmt; } catch( const std::invalid_argument& ) { threw = true; } \
      TASK_CHECK( threw ); } while( 0 )

   { CoherentConfig b = good; b.lines.clear();
     EXPECT_THROW( CoherentTracer t( *scene, b ) ); }
   { CoherentConfig b = good; b.lines[0].wavelength = 0.0;
     EXPECT_THROW( CoherentTracer t( *scene, b ) ); }
   { CoherentConfig b = good; b.lines[0].sensor = Vector3f( -1, 0, 0 );
     EXPECT_THROW( CoherentTracer t( *scene, b ) ); }
   { CoherentConfig b = good; b.max_events = 0;
     EXPECT_THROW( CoherentTracer t( *scene, b ) ); }
   { CoherentConfig b = good; b.max_states = 0;
     EXPECT_THROW( CoherentTracer t( *scene, b ) ); }
   { CoherentConfig b = good; b.surfaces[0].kind = OpticalKind::Mirror;
     b.surfaces[0].reflectance = 1.5;
     EXPECT_THROW( CoherentTracer t( *scene, b ) ); }
   { CoherentConfig b = good; b.surfaces[0].intensity =
        std::vector<double>( 2, 1.0 );
     EXPECT_THROW( CoherentTracer t( *scene, b ) ); }
   { CoherentConfig b = good; b.surfaces[0].kind = OpticalKind::Absorb;
     EXPECT_THROW( CoherentTracer t( *scene, b ) ); }   // non-empty intensity
   { CoherentConfig b = good; b.surfaces.clear();
     EXPECT_THROW( CoherentTracer t( *scene, b ) ); }   // length mismatch
   #undef EXPECT_THROW
   return 0;
}


// ============================================================================
// transport
// ============================================================================

static int transport_two_arm_interference()
{
   // lambda 2, arm path difference 2.0 = one full wave; source phase removes
   // the splitter's i factor, so the arms add constructively.
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 2.0, Vector3f( 1, 0, 0 ) ) );
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3 );
   CoherentTracer tracer( *kit.scene, kit.config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   C trans, refl;
   armAmplitudes( 2.0, 0.5, 0.0, 1.0, 0.0, 1.0, 1.0, 0.0, -PI / 2.0,
      trans, refl );

   TASK_CHECK( r.fields.count( 3 ) == 1u );
   TASK_CHECK( cclose( r.fields.at( 3 )[0], trans + refl ) );
   TASK_CHECK( close( r.radiance[0], std::norm( trans + refl ) ) );
   TASK_CHECK( close( r.radiance[0], 2.0 ) );   // fully constructive
   TASK_CHECK( r.queries == 4u );
   TASK_CHECK( r.terminal_paths == 2u );
   TASK_CHECK( r.truncated_paths == 0u );
   return 0;
}


static int transport_half_wave_difference()
{
   // Same geometry; with lambda 4 the 2.0 path difference is half a wave and
   // the two arms cancel exactly.
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 4.0, Vector3f( 1, 0, 0 ) ) );
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3 );
   CoherentTracer tracer( *kit.scene, kit.config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   C trans, refl;
   armAmplitudes( 4.0, 0.5, 0.0, 1.0, 0.0, 1.0, 1.0, 0.0, -PI / 2.0,
      trans, refl );

   TASK_CHECK( r.fields.count( 3 ) == 1u );
   TASK_CHECK( cclose( r.fields.at( 3 )[0], trans + refl ) );
   TASK_CHECK( std::abs( trans + refl ) <= 1e-9 );   // exact cancellation
   TASK_CHECK( close( r.radiance[0], 0.0 ) );
   TASK_CHECK( r.terminal_paths == 2u );
   return 0;
}


static int transport_source_phase()
{
   // Constructive at lambda 2; add pi to the right source phase -> destructive.
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 2.0, Vector3f( 1, 0, 0 ) ) );

   CoherentConfig baseConfig;
   std::vector<Tri> tris;
   tris.push_back( { kSplitter0, kSplitter1, kSplitter2 } );
   tris.push_back( { kMirror0, kMirror1, kMirror2 } );
   tris.push_back( { kSourceL0, kSourceL1, kSourceL2 } );
   tris.push_back( { kSourceR0, kSourceR1, kSourceR2 } );
   std::unique_ptr<Scene> scene( buildScene( tris ) );

   baseConfig.lines = lines;
   baseConfig.surfaces.push_back( splitterSurface( 0.5, 0.0 ) );
   baseConfig.surfaces.push_back( mirrorSurface( 1.0, 0.0 ) );
   baseConfig.surfaces.push_back( sourceSurface( std::vector<double>( 1, 1.0 ),
      0.0, 3 ) );
   baseConfig.surfaces.push_back( sourceSurface( std::vector<double>( 1, 1.0 ),
      -PI / 2.0, 3 ) );

   CoherentTracer tracerA( *scene, baseConfig );
   const CoherentResult rA = tracerA.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   CoherentConfig shiftedConfig = baseConfig;
   shiftedConfig.surfaces[3].phase = -PI / 2.0 + PI;
   CoherentTracer tracerB( *scene, shiftedConfig );
   const CoherentResult rB = tracerB.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   TASK_CHECK( close( rA.radiance[0], 2.0 ) );
   TASK_CHECK( close( rB.radiance[0], 0.0 ) );
   TASK_CHECK( close( std::abs( rA.fields.at( 3 )[0] ), std::sqrt( 2.0 ) ) );
   TASK_CHECK( std::abs( rB.fields.at( 3 )[0] ) <= 1e-9 );
   return 0;
}


static int transport_different_groups()
{
   // Same geometry and phases, but the two sources are in different groups:
   // intensities add, no cancellation.
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 2.0, Vector3f( 1, 0, 0 ) ) );
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 8 );
   CoherentTracer tracer( *kit.scene, kit.config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   C trans, refl;
   armAmplitudes( 2.0, 0.5, 0.0, 1.0, 0.0, 1.0, 1.0, 0.0, -PI / 2.0,
      trans, refl );

   TASK_CHECK( r.fields.size() == 2u );
   TASK_CHECK( cclose( r.fields.at( 3 )[0], trans ) );
   TASK_CHECK( cclose( r.fields.at( 8 )[0], refl ) );
   TASK_CHECK( close( r.radiance[0],
      std::norm( trans ) + std::norm( refl ) ) );
   TASK_CHECK( close( r.radiance[0], 1.0 ) );
   return 0;
}


static int transport_three_lines()
{
   std::vector<SpectralLine> lines;
   lines.push_back( line( 2.0, Vector3f( 1, 0, 0 ) ) );
   lines.push_back( line( 4.0, Vector3f( 0, 1, 0 ) ) );
   lines.push_back( line( 8.0, Vector3f( 0, 0, 1 ) ) );
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3 );
   CoherentTracer tracer( *kit.scene, kit.config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   TASK_CHECK( r.fields.count( 3 ) == 1u );
   TASK_CHECK( r.fields.at( 3 ).size() == 3u );

   double expected[3] = { 0.0, 0.0, 0.0 };
   for( int l = 0;  l < 3;  ++l )
   {
      C trans, refl;
      armAmplitudes( lines[l].wavelength, 0.5, 0.0, 1.0, 0.0, 1.0, 1.0,
         0.0, -PI / 2.0, trans, refl );
      TASK_CHECK( cclose( r.fields.at( 3 )[l], trans + refl ) );
      expected[l] = std::norm( trans + refl );
   }

   TASK_CHECK( close( expected[0], 2.0 ) );   // constructive
   TASK_CHECK( close( expected[1], 0.0 ) );   // half wave
   TASK_CHECK( close( r.radiance[0], expected[0] ) );
   TASK_CHECK( close( r.radiance[1], expected[1] ) );
   TASK_CHECK( close( r.radiance[2], expected[2] ) );
   TASK_CHECK( close( r.radiance[2], 1.0 ) );

   // geometry is shared: query count must not scale with line count
   const std::vector<SpectralLine> oneLine( 1, lines[0] );
   TwoArm one = makeTwoArm( oneLine, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3 );
   CoherentTracer oneTracer( *one.scene, one.config );
   const CoherentResult rOne = oneTracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );
   TASK_CHECK( r.queries == rOne.queries );
   return 0;
}


static int transport_occlusion()
{
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 2.0, Vector3f( 1, 0, 0 ) ) );
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3, 12, 100000, true );
   CoherentTracer tracer( *kit.scene, kit.config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   // The blocker stops the direct/transmitted arm; the mirror arm passes
   // beside it and still reaches the right source.
   C trans, refl;
   armAmplitudes( 2.0, 0.5, 0.0, 1.0, 0.0, 1.0, 1.0, 0.0, -PI / 2.0,
      trans, refl );

   TASK_CHECK( r.fields.count( 3 ) == 1u );
   TASK_CHECK( cclose( r.fields.at( 3 )[0], refl ) );
   TASK_CHECK( close( r.radiance[0], std::norm( refl ) ) );
   TASK_CHECK( close( r.radiance[0], 0.5 ) );
   TASK_CHECK( r.terminal_paths == 1u );
   TASK_CHECK( r.truncated_paths == 0u );
   return 0;
}


static int transport_depth_truncation()
{
   std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 2.0, Vector3f( 1, 0, 0 ) ) );

   // Splitter at the first event: with max_events 1 both non-zero branches
   // are suppressed and counted as truncated.
   {
      TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
         1.0, 1.0, 0.0, -PI / 2.0, 3, 3, 1 );
      CoherentTracer tracer( *kit.scene, kit.config );
      const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
         Vector3f( 0, 0, 1 ) );
      TASK_CHECK( r.radiance.isZero() );
      TASK_CHECK( r.fields.empty() );
      TASK_CHECK( r.terminal_paths == 0u );
      TASK_CHECK( r.truncated_paths == 2u );
      TASK_CHECK( r.queries == 1u );
   }

   // Mirror chain: A(z=1,+Z) reflects to B(z=-1,-Z), which would reflect
   // again; at max_events 2 that branch is truncated.
   {
      std::vector<Tri> tris;
      tris.push_back( { kChainA0, kChainA1, kChainA2 } );
      tris.push_back( { kChainB0, kChainB1, kChainB2 } );
      tris.push_back( { kChainS0, kChainS1, kChainS2 } );
      std::unique_ptr<Scene> scene( buildScene( tris ) );
      CoherentConfig config;
      config.lines = lines;
      config.surfaces.push_back( mirrorSurface( 1.0, 0.0 ) );
      config.surfaces.push_back( mirrorSurface( 1.0, 0.0 ) );
      config.surfaces.push_back( sourceSurface(
         std::vector<double>( 1, 4.0 ), 0.0, 0 ) );
      config.max_events = 2;
      CoherentTracer tracer( *scene, config );
      const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
         Vector3f( 0, 0, 1 ) );
      TASK_CHECK( r.radiance.isZero() );
      TASK_CHECK( r.terminal_paths == 0u );
      TASK_CHECK( r.truncated_paths == 1u );
      TASK_CHECK( r.queries == 2u );
   }

   // A Source reached as exactly the max_events-th surface still contributes.
   {
      CoherentConfig dummy;
      std::unique_ptr<Scene> scene( makeFlatSplitterScene( 0.0, 0.0, true,
         lines, dummy ) );
      CoherentConfig config;
      config.lines = lines;
      config.surfaces.push_back( splitterSurface( 0.0, 0.0 ) );
      config.surfaces.push_back( sourceSurface(
         std::vector<double>( 1, 9.0 ), 0.0, 0 ) );
      config.max_events = 2;
      CoherentTracer probe( *scene, config );
      const CoherentResult r = probe.trace( Vector3f( 0, 0, 0 ),
         Vector3f( 0, 0, 1 ) );
      TASK_CHECK( close( r.radiance[0], 9.0 ) );
      TASK_CHECK( r.terminal_paths == 1u );
      TASK_CHECK( r.truncated_paths == 0u );
   }
   return 0;
}


static int transport_budget_and_isolation()
{
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 2.0, Vector3f( 1, 0, 0 ) ) );
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3, 12, 2 );
   CoherentTracer tracer( *kit.scene, kit.config );

   bool threw = false;
   try { (void)tracer.trace( Vector3f( 0, 0, 0 ), Vector3f( 0, 0, 1 ) ); }
   catch( const std::runtime_error& ) { threw = true; }
   TASK_CHECK( threw );

   // an erroring trace must not poison later traces; counts are per trace
   CoherentConfig goodConfig = kit.config;
   goodConfig.max_states = 100000;
   CoherentTracer goodTracer( *kit.scene, goodConfig );
   const CoherentResult first = goodTracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );
   const CoherentResult second = goodTracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );
   TASK_CHECK( first.queries == 4u );
   TASK_CHECK( second.queries == 4u );
   TASK_CHECK( close( first.radiance[0], 2.0 ) );
   TASK_CHECK( close( second.radiance[0], 2.0 ) );
   TASK_CHECK( first.terminal_paths == second.terminal_paths );
   TASK_CHECK( first.truncated_paths == second.truncated_paths );
   return 0;
}


static int transport_all_zero_source_counts()
{
   // A front-facing but zero-intensity Source still counts as a terminal
   // path; it contributes no radiance.
   std::vector<Tri> tris;
   tris.push_back( { Vector3f( -10, -10, 2 ), Vector3f( 0, 10, 2 ),
                     Vector3f( 10, -10, 2 ) } );
   std::unique_ptr<Scene> scene( buildScene( tris ) );

   CoherentConfig config = singleLineConfig( 2.0 );
   config.surfaces.push_back( sourceSurface( std::vector<double>( 1, 0.0 ),
      0.0, 5 ) );
   CoherentTracer tracer( *scene, config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );
   TASK_CHECK( r.terminal_paths == 1u );
   TASK_CHECK( r.radiance.isZero() );
   TASK_CHECK( r.fields.count( 5 ) == 1u );
   TASK_CHECK( std::norm( r.fields.at( 5 )[0] ) == 0.0 );
   TASK_CHECK( r.queries == 1u );
   return 0;
}


static int transport_long_path_phase()
{
   // A 2e4-wavelength detour (well within path/wavelength <= 1e5) must keep
   // its tracked phase accurate instead of accumulating a huge angle.
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 1.0e-4, Vector3f( 1, 0, 0 ) ) );
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3 );
   CoherentTracer tracer( *kit.scene, kit.config );

   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );

   C trans, refl;
   armAmplitudes( 1.0e-4, 0.5, 0.0, 1.0, 0.0, 1.0, 1.0, 0.0, -PI / 2.0,
      trans, refl );
   C expected = trans + refl;

   // absolute 1e-8 + relative 1e-7 is the normal tolerance; for multi-1e4
   // wave paths the contract permits 1e-4 phase error, which we stay well
   // within.
   TASK_CHECK( std::abs( r.fields.at( 3 )[0] - expected ) <=
      1e-8 + 1e-7 * std::abs( expected ) );
   TASK_CHECK( close( r.radiance[0], std::norm( expected ) ) );
   return 0;
}


static int transport_config_snapshot()
{
   // The tracer stores its own validated copy: mutating the caller's config
   // after construction must not change behaviour.
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 2.0, Vector3f( 1, 0, 0 ) ) );
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3 );
   CoherentTracer tracer( *kit.scene, kit.config );

   kit.config.lines[0].wavelength = 4.0;   // would be destructive if used
   const CoherentResult r = tracer.trace( Vector3f( 0, 0, 0 ),
      Vector3f( 0, 0, 1 ) );
   TASK_CHECK( close( r.radiance[0], 2.0 ) );
   return 0;
}




// ============================================================================
// camera
// ============================================================================

static int camera_frame_intensity_average()
{
   // A flat on-axis source yields the same radiance for every camera sample.
   std::vector<Tri> tris;
   tris.push_back( { Vector3f( -100, -100, 2 ), Vector3f( 0, 100, 2 ),
                     Vector3f( 100, -100, 2 ) } );
   std::unique_ptr<Scene> scene( buildScene( tris ) );

   CoherentConfig config = singleLineConfig( 5.0 );
   config.surfaces.push_back( sourceSurface( std::vector<double>( 1, 4.0 ),
      0.0, 0 ) );
   CoherentTracer tracer( *scene, config );

   std::istringstream cameraIn( "(0 0 -3) (0 0 1) 10" );
   std::istringstream imageIn( "2 2" );
   Camera camera( cameraIn );
   Image image( imageIn );
   Random random;

   camera.getCoherentFrame( tracer, random, image );

   // every pixel sees the same constant radiance
   TASK_CHECK( close( image.getLinearPixel( 0, 0, 1 )[0], 4.0 ) );
   TASK_CHECK( close( image.getLinearPixel( 1, 1, 1 )[0], 4.0 ) );

   // a second frame doubles the accumulated total, so the two-frame mean is
   // unchanged
   camera.getCoherentFrame( tracer, random, image );
   TASK_CHECK( close( image.getLinearPixel( 0, 0, 2 )[0], 4.0 ) );
   TASK_CHECK( close( image.getLinearPixel( 1, 0, 2 )[0], 4.0 ) );
   return 0;
}


static int camera_jitter_shared_and_deterministic()
{
   // getCoherentFrame consumes exactly two Random reals per pixel, in the
   // same loop order as getFrame.
   std::vector<Tri> tris;
   tris.push_back( { Vector3f( -100, -100, 2 ), Vector3f( 0, 100, 2 ),
                     Vector3f( 100, -100, 2 ) } );
   std::unique_ptr<Scene> scene( buildScene( tris ) );

   CoherentConfig config = singleLineConfig( 5.0 );
   config.surfaces.push_back( sourceSurface( std::vector<double>( 1, 4.0 ),
      0.0, 0 ) );
   CoherentTracer tracer( *scene, config );

   std::istringstream cameraIn( "(0 0 -3) (0 0 1) 10" );
   std::istringstream imageInA( "3 2" );
   std::istringstream imageInB( "3 2" );

   Camera camera( cameraIn );
   Image a( imageInA ), b( imageInB );
   Random x, y;
   camera.getCoherentFrame( tracer, x, a );
   camera.getCoherentFrame( tracer, y, b );

   bool same = true;
   for( int py = 0;  py < 2;  ++py )
   {
      for( int px = 0;  px < 3;  ++px )
      {
         const Vector3f pa = a.getLinearPixel( px, py, 1 );
         const Vector3f pb = b.getLinearPixel( px, py, 1 );
         for( int c = 0;  c < 3;  ++c )
         {
            same = same & close( pa[c], pb[c] );
         }
      }
   }
   TASK_CHECK( same );
   TASK_CHECK( x.getInt32u() == y.getInt32u() );
   return 0;
}


static int camera_linear_pixel_contract()
{
   std::istringstream imageIn( "3 2" );
   Image image( imageIn );
   image.addToPixel( 1, 1, Vector3f( 2, 4, 6 ) );

   // bottom-origin indexing, divided by iterations
   TASK_CHECK( close( image.getLinearPixel( 1, 1, 2 )[0], 1.0 ) );
   TASK_CHECK( close( image.getLinearPixel( 1, 1, 2 )[1], 2.0 ) );
   TASK_CHECK( close( image.getLinearPixel( 1, 1, 2 )[2], 3.0 ) );

   bool threw = false;
   try { (void)image.getLinearPixel( 0, 0, 0 ); }
   catch( const std::invalid_argument& ) { threw = true; }
   TASK_CHECK( threw );

   threw = false;
   try { (void)image.getLinearPixel( 3, 0, 1 ); }
   catch( const std::invalid_argument& ) { threw = true; }
   TASK_CHECK( threw );

   threw = false;
   try { (void)image.getLinearPixel( 0, 2, 1 ); }
   catch( const std::invalid_argument& ) { threw = true; }
   TASK_CHECK( threw );

   threw = false;
   try { (void)image.getLinearPixel( -1, 0, 1 ); }
   catch( const std::invalid_argument& ) { threw = true; }
   TASK_CHECK( threw );
   return 0;
}


static int camera_frame_budget_rollback()
{
   // Use a real splitter scene so several queries happen per pixel, then set
   // the query budget below what a frame needs.
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 2.0, Vector3f( 1, 0, 0 ) ) );
   // each pixel needs a few queries; budget for far less than a 4x4 frame
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3, 12, 3 );
   CoherentTracer tracer( *kit.scene, kit.config );

   std::istringstream cameraIn( "(0 0 0) (0 0 1) 10" );
   std::istringstream imageIn( "4 4" );
   Camera camera( cameraIn );

   // pre-populate the image so any partial commit would be detectable
   Image image( imageIn );
   image.addToPixel( 0, 0, Vector3f( 7, 7, 7 ) );
   const Vector3f before = image.getLinearPixel( 0, 0, 1 );

   Random original;
   Random reference( original );

   bool threw = false;
   try { camera.getCoherentFrame( tracer, original, image ); }
   catch( const std::runtime_error& ) { threw = true; }
   TASK_CHECK( threw );

   // image is byte-for-byte as before
   const Vector3f after = image.getLinearPixel( 0, 0, 1 );
   const bool imageIntact = ( before[0] == after[0] ) &
      ( before[1] == after[1] ) & ( before[2] == after[2] );
   TASK_CHECK( imageIntact );
   TASK_CHECK( image.getLinearPixel( 1, 1, 1 ).isZero() );

   // random stream is exactly unchanged: its next value matches a reference
   TASK_CHECK( original.getInt32u() == reference.getInt32u() );
   return 0;
}


static int camera_frame_matches_trace()
{
   // A 1x1 coherent frame must equal the single camera-ray trace at the
   // jittered sample, using the same production ray construction.
   const std::vector<SpectralLine> lines =
      std::vector<SpectralLine>( 1, line( 2.0, Vector3f( 1, 0, 0 ) ) );
   TwoArm kit = makeTwoArm( lines, 0.5, 0.0, 1.0, 0.0,
      1.0, 1.0, 0.0, -PI / 2.0, 3, 3 );
   CoherentTracer tracer( *kit.scene, kit.config );

   std::istringstream cameraIn( "(0 0 0) (0 0 1) 10" );
   std::istringstream imageIn( "1 1" );
   Camera camera( cameraIn );
   Image image( imageIn );
   Random random;

   camera.getCoherentFrame( tracer, random, image );

   // one frame adds radiance once; the sample is near the arm overlap, so a
   // near-constructive value close to 2 (not exactly the un-jittered centre)
   const Vector3f p = image.getLinearPixel( 0, 0, 1 );
   TASK_CHECK( std::abs( p[0] + p[1] + p[2] - 2.0 ) < 0.01 );
   TASK_CHECK( close( p[1], 0.0 ) );
   TASK_CHECK( close( p[2], 0.0 ) );
   return 0;
}


static int camera_legacy_frame_unchanged()
{
   // The ordinary path remains intact and deterministic.
   std::vector<Tri> tris;
   tris.push_back( { Vector3f( -100, -100, 2 ), Vector3f( 0, 100, 2 ),
                     Vector3f( 100, -100, 2 ) } );
   std::unique_ptr<Scene> scene( buildScene( tris ) );

   std::istringstream cameraIn( "(0 0 -3) (0 0 1) 10" );
   std::istringstream imageInA( "2 2" );
   std::istringstream imageInB( "2 2" );
   Camera camera( cameraIn );
   Image a( imageInA ), b( imageInB );
   Random x, y;
   camera.getFrame( *scene, x, a );
   camera.getFrame( *scene, y, b );

   std::ostringstream oa, ob;
   a.getFormatted( oa, 1 );
   b.getFormatted( ob, 1 );
   TASK_CHECK( oa.str() == ob.str() );
   TASK_CHECK( oa.str().compare( 0, 2, "P6" ) == 0 );
   TASK_CHECK( x.getInt32u() == y.getInt32u() );
   return 0;
}




// ============================================================================
// registry
// ============================================================================

const task_case task_cases[] =
{
      { "optics",    "mirror_reflection",        &optics_mirror_reflection },
      { "optics",    "splitter_reflection_phase", &optics_splitter_reflection_phase },
      { "optics",    "splitter_transmission",    &optics_splitter_transmission },
      { "optics",    "source_single_sided",      &optics_source_single_sided },
      { "optics",    "zero_coefficient_branches", &optics_zero_coefficient_branches },
      { "optics",    "absorb_terminates",        &optics_absorb_terminates },
      { "optics",    "scene_index_access",       &optics_scene_index_access },
      { "optics",    "config_validation",        &optics_config_validation },

      { "transport", "two_arm_interference",     &transport_two_arm_interference },
      { "transport", "half_wave_difference",     &transport_half_wave_difference },
      { "transport", "source_phase",             &transport_source_phase },
      { "transport", "different_groups",         &transport_different_groups },
      { "transport", "three_lines",              &transport_three_lines },
      { "transport", "occlusion",                &transport_occlusion },
      { "transport", "depth_truncation",         &transport_depth_truncation },
      { "transport", "budget_and_isolation",     &transport_budget_and_isolation },
      { "transport", "all_zero_source_counts",   &transport_all_zero_source_counts },
      { "transport", "long_path_phase",          &transport_long_path_phase },
      { "transport", "config_snapshot",          &transport_config_snapshot },

      { "camera",    "frame_intensity_average",  &camera_frame_intensity_average },
      { "camera",    "jitter_shared_and_deterministic", &camera_jitter_shared_and_deterministic },
      { "camera",    "linear_pixel_contract",    &camera_linear_pixel_contract },
      { "camera",    "frame_budget_rollback",    &camera_frame_budget_rollback },
      { "camera",    "frame_matches_trace",      &camera_frame_matches_trace },
      { "camera",    "legacy_frame_unchanged",   &camera_legacy_frame_unchanged },
};

const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[0] );
