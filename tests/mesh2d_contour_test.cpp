// Tests and demonstrations for the Mesh2D explicit-contour extension.
//
//  * Legacy-behavior goldens captured from the pre-contour
//    implementation (scalar tick, energy, setNX/setNY, controlChange,
//    inputTick, StkFrames tick, clear).
//  * RefMesh: a cell-by-cell reference implementation of the
//    documented semantics (legacy rectangular path and
//    explicit-contour path).  The optimized Mesh2D must match it bit
//    for bit across masks, mid-stream edits in both buffer parities,
//    and mode switches.
//  * An L-shaped membrane and a holed membrane struck with the same
//    short pulse: arrival times and tails at two sample points are
//    recorded (printed as a report).
//  * Contour edits in both buffer parities compared against the same
//    unedited rectangle baseline.
//  * A full-height hole barrier proving that no sound passes through
//    holes: the far side stays exactly zero, even when the barrier is
//    punched while a wavefront is in flight toward it.

#include "Mesh2D.h"
#include "OnePole.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

using stk::Mesh2D;
using stk::StkFloat;
using stk::StkFrames;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK( cond )                                                 \
  do {                                                                \
    ++g_checks;                                                       \
    if ( !(cond) ) {                                                  \
      ++g_failures;                                                   \
      std::printf( "FAIL line %d: %s\n", __LINE__, #cond );           \
    }                                                                 \
  } while ( 0 )

// ------------------------------------------------------------------
// Cell-by-cell reference implementation of the documented Mesh2D
// semantics.  Waves live in one set of "current" arrays plus one
// "next" set; every tick updates each cell scalarly and swaps.
// ------------------------------------------------------------------
struct RefMesh {
  int NX, NY;
  bool legacy;                  // true: legacy asymmetric rectangular boundaries
  bool hasMask;                 // false until the first setContour
  std::vector<char> act;        // junction mask, index x*(NY-1)+y
  std::vector<double> coef;     // 4 reflection coefficients per junction
  std::vector<stk::OnePole> bf; // 4 boundary filters per junction (contour)
  std::vector<stk::OnePole> fx, fy; // legacy shared edge filters
  std::vector<double> xp, xm, yp, ym;     // current waves, index x*NY+y
  std::vector<double> xpN, xmN, ypN, ymN; // next waves
  std::vector<double> vel;      // junction velocities

  int j( int x, int y ) const { return x*(NY-1) + y; }
  int w( int x, int y ) const { return x*NY + y; }

  RefMesh( int nx, int ny ) : NX( nx ), NY( ny ), legacy( true ), hasMask( false ) {
    size_t nj = (size_t) (NX-1) * (NY-1);
    act.assign( nj, 1 );
    coef.assign( 4*nj, 1.0 );
    bf.resize( 4*nj );
    for ( size_t i = 0; i < bf.size(); ++i ) { bf[i].setPole( 0.05 ); bf[i].setGain( 1.0 ); }
    fx.resize( NX ); fy.resize( NY );
    for ( int i = 0; i < NX; ++i ) { fx[i].setPole( 0.05 ); fx[i].setGain( 0.99 ); }
    for ( int i = 0; i < NY; ++i ) { fy[i].setPole( 0.05 ); fy[i].setGain( 0.99 ); }
    size_t nw = (size_t) NX * NY;
    xp.assign( nw, 0.0 ); xm.assign( nw, 0.0 ); yp.assign( nw, 0.0 ); ym.assign( nw, 0.0 );
    xpN.assign( nw, 0.0 ); xmN.assign( nw, 0.0 ); ypN.assign( nw, 0.0 ); ymN.assign( nw, 0.0 );
    vel.assign( nj, 0.0 );
  }

  bool active( int x, int y ) const { return act[j(x,y)] != 0; }

  bool terminated( int x, int y, int d, const std::vector<char>& m ) const {
    switch ( d ) {
    case 0: return x >= NX-2 || !m[(x+1)*(NY-1)+y];
    case 1: return x <= 0    || !m[(x-1)*(NY-1)+y];
    case 2: return y >= NY-2 || !m[x*(NY-1)+y+1];
    default:return y <= 0    || !m[x*(NY-1)+y-1];
    }
  }

  static int hKind( int x, int y, int nx, int ny, const std::vector<char>& m ) {
    bool low  = ( x >= 1 )    && m[(x-1)*(ny-1)+y];
    bool high = ( x <= nx-2 ) && m[x*(ny-1)+y];
    if ( low && high ) return 1;
    if ( low )  return 2;
    if ( high ) return 3;
    return 0;
  }

  static int vKind( int x, int y, int ny, const std::vector<char>& m ) {
    bool low  = ( y >= 1 )    && m[x*(ny-1)+y-1];
    bool high = ( y <= ny-2 ) && m[x*(ny-1)+y];
    if ( low && high ) return 1;
    if ( low )  return 2;
    if ( high ) return 3;
    return 0;
  }

  // Keep waves on slots whose endpoint identity is unchanged; zero all
  // other slots (both buffer sets).
  void reconcile( const std::vector<char>& oldM, const std::vector<char>& newM ) {
    for ( int x = 0; x < NX; ++x )
      for ( int y = 0; y < NY-1; ++y )
        if ( hKind( x, y, NX, NY, oldM ) != hKind( x, y, NX, NY, newM ) )
          xp[w(x,y)] = xm[w(x,y)] = xpN[w(x,y)] = xmN[w(x,y)] = 0.0;
    for ( int x = 0; x < NX-1; ++x )
      for ( int y = 0; y < NY; ++y )
        if ( vKind( x, y, NY, oldM ) != vKind( x, y, NY, newM ) )
          yp[w(x,y)] = ym[w(x,y)] = ypN[w(x,y)] = ymN[w(x,y)] = 0.0;
  }

  void setContour( const std::vector<char>& newAct, const std::vector<double>& newCoef ) {
    std::vector<char> oldAct = hasMask ? act : std::vector<char>( act.size(), 1 );
    reconcile( oldAct, newAct );
    for ( int x = 0; x < NX-1; ++x )
      for ( int y = 0; y < NY-1; ++y )
        for ( int d = 0; d < 4; ++d ) {
          if ( newAct[j(x,y)] && terminated( x, y, d, newAct ) ) {
            bool was = hasMask && oldAct[j(x,y)] && terminated( x, y, d, oldAct );
            bf[4*j(x,y)+d].setGain( newCoef[4*j(x,y)+d] );
            if ( !was ) bf[4*j(x,y)+d].clear();
          }
        }
    act = newAct;
    coef = newCoef;
    hasMask = true;
    legacy = false;
  }

  void clearContour() {
    if ( legacy ) return;
    std::vector<char> full( act.size(), 1 );
    reconcile( act, full );
    for ( int i = 0; i < NX; ++i ) fx[i].clear();
    for ( int i = 0; i < NY; ++i ) fy[i].clear();
    hasMask = false;
    legacy = true;
  }

  void clear() {
    for ( int x = 0; x < NX; ++x )
      for ( int y = 0; y < NY; ++y ) {
        xp[w(x,y)] = xm[w(x,y)] = yp[w(x,y)] = ym[w(x,y)] = 0.0;
        xpN[w(x,y)] = xmN[w(x,y)] = ypN[w(x,y)] = ymN[w(x,y)] = 0.0;
      }
    for ( size_t i = 0; i < vel.size(); ++i ) vel[i] = 0.0;
    for ( size_t i = 0; i < bf.size(); ++i ) bf[i].clear();
    for ( int i = 0; i < NX; ++i ) fx[i].clear();
    for ( int i = 0; i < NY; ++i ) fy[i].clear();
  }

  void noteOn( int xi, int yi, double amp ) {
    if ( !legacy && ( xi > NX-2 || yi > NY-2 || !active( xi, yi ) ) ) return;
    xp[w(xi,yi)] += amp;
    yp[w(xi,yi)] += amp;
  }

  double tick() {
    if ( legacy ) return tickLegacy();
    // Scatter: junction velocity = 0.5 * sum of the four incoming waves.
    for ( int x = 0; x < NX-1; ++x )
      for ( int y = 0; y < NY-1; ++y )
        vel[j(x,y)] = active( x, y )
          ? ( xp[w(x,y)] + xm[w(x+1,y)] + yp[w(x,y)] + ym[w(x,y+1)] ) * 0.5
          : 0.0;
    // Outgoing waves: each port emits v - (its incoming wave).
    for ( int x = 0; x < NX-1; ++x )
      for ( int y = 0; y < NY-1; ++y ) {
        if ( !active( x, y ) ) continue;
        double v = vel[j(x,y)];
        xpN[w(x+1,y)] = v - xm[w(x+1,y)];
        ypN[w(x,y+1)] = v - ym[w(x,y+1)];
        xmN[w(x,y)]   = v - xp[w(x,y)];
        ymN[w(x,y)]   = v - yp[w(x,y)];
      }
    // Terminated ports reflect through their own OnePole (pole 0.05).
    for ( int x = 0; x < NX-1; ++x )
      for ( int y = 0; y < NY-1; ++y ) {
        if ( !active( x, y ) ) continue;
        if ( terminated( x, y, 0, act ) ) xmN[w(x+1,y)] = bf[4*j(x,y)+0].tick( xp[w(x+1,y)] );
        if ( terminated( x, y, 1, act ) ) xpN[w(x,y)]   = bf[4*j(x,y)+1].tick( xm[w(x,y)] );
        if ( terminated( x, y, 2, act ) ) ymN[w(x,y+1)] = bf[4*j(x,y)+2].tick( yp[w(x,y+1)] );
        if ( terminated( x, y, 3, act ) ) ypN[w(x,y)]   = bf[4*j(x,y)+3].tick( ym[w(x,y)] );
      }
    double out = xp[w(NX-1,NY-2)] + yp[w(NX-2,NY-1)];
    xp.swap( xpN ); xm.swap( xmN ); yp.swap( ypN ); ym.swap( ymN );
    return out;
  }

  double tickLegacy() {
    for ( int x = 0; x < NX-1; ++x )
      for ( int y = 0; y < NY-1; ++y )
        vel[j(x,y)] = ( xp[w(x,y)] + xm[w(x+1,y)] + yp[w(x,y)] + ym[w(x,y+1)] ) * 0.5;
    for ( int x = 0; x < NX-1; ++x )
      for ( int y = 0; y < NY-1; ++y ) {
        double v = vel[j(x,y)];
        xpN[w(x+1,y)] = v - xm[w(x+1,y)];
        ypN[w(x,y+1)] = v - ym[w(x,y+1)];
        xmN[w(x,y)]   = v - xp[w(x,y)];
        ymN[w(x,y)]   = v - yp[w(x,y)];
      }
    for ( int y = 0; y < NY-1; ++y ) {
      xpN[w(0,y)]    = fy[y].tick( xm[w(0,y)] );
      xmN[w(NX-1,y)] = xp[w(NX-1,y)];
    }
    for ( int x = 0; x < NX-1; ++x ) {
      ypN[w(x,0)]    = fx[x].tick( ym[w(x,0)] );
      ymN[w(x,NY-1)] = yp[w(x,NY-1)];
    }
    double out = xp[w(NX-1,NY-2)] + yp[w(NX-2,NY-1)];
    xp.swap( xpN ); xm.swap( xmN ); yp.swap( ypN ); ym.swap( ymN );
    return out;
  }

  double sample( int x, int y ) const {
    if ( x > NX-2 || y > NY-2 ) return 0.0;
    if ( !legacy && !active( x, y ) ) return 0.0;
    return vel[j(x,y)];
  }
};

// ------------------------------------------------------------------
// Helpers
// ------------------------------------------------------------------
static std::vector<bool> fullMask( int nx, int ny ) {
  return std::vector<bool>( (size_t)(nx-1)*(ny-1), true );
}

static std::vector<StkFloat> constCoef( int nx, int ny, StkFloat r ) {
  return std::vector<StkFloat>( 4*(size_t)(nx-1)*(ny-1), r );
}

static std::vector<char> toChar( const std::vector<bool>& m ) {
  return std::vector<char>( m.begin(), m.end() );
}

static std::vector<double> toDbl( const std::vector<StkFloat>& c ) {
  return std::vector<double>( c.begin(), c.end() );
}

static int jidx( int nx, int ny, int x, int y ) { (void) nx; return x*(ny-1) + y; }

// Map a junction index through the 0..1 input-position factors.
static void setInputJunction( Mesh2D& m, int nx, int ny, int jx, int jy ) {
  m.setInputPosition( (StkFloat) (jx + 0.5) / (nx - 1), (StkFloat) (jy + 0.5) / (ny - 1) );
}

// ------------------------------------------------------------------
// 1. Legacy behavior goldens (captured from the pre-contour code).
// ------------------------------------------------------------------
static const double GOLD_L1[8] = {
  0.0, 0.0, 0.0,
  0.17404742993919572,   // y[31]
  0.03444699038104107,   // y[63]
  0.95036330424266047,   // energy after 32 ticks
  -0.032331886396011332, // y[64] after setNX(6)/setNY(5)
  0.12221909802468556    // y[71]
};
static const double GOLD_L2[6] = {
  -0.058227641282025039,  // inputTick(0.5) x4
  -0.014132821455362746,
  -0.078164804146213684,
  -0.0078799478815325657,
  1.201729137050618,      // sum of 16 StkFrames outputs
  2.7871916892753581      // energy
};
static const double GOLD_L3[2] = {
  3.7622433685852625,     // 180-tick output energy
  0.0                     // sum of 17 ticks after clear()
};

static void testLegacyGolden()
{
  { // Scenario L1: scalar tick + energy + setNX/setNY mid-stream.
    Mesh2D m( 8, 7 );
    m.setInputPosition( 0.4, 0.3 );
    m.noteOn( 220.0, 0.75 );
    double got[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    for ( int i = 0; i < 64; ++i ) {
      double y = m.tick();
      if ( i == 0 ) got[0] = y;
      if ( i == 1 ) got[1] = y;
      if ( i == 2 ) got[2] = y;
      if ( i == 31 ) { got[3] = y; got[5] = m.energy(); }
      if ( i == 63 ) got[4] = y;
    }
    m.setNX( 6 );
    m.setNY( 5 );
    for ( int i = 0; i < 8; ++i ) {
      double y = m.tick();
      if ( i == 0 ) got[6] = y;
      if ( i == 7 ) got[7] = y;
    }
    for ( int i = 0; i < 8; ++i ) CHECK( got[i] == GOLD_L1[i] );
    CHECK( !m.hasContour() );
  }
  { // Scenario L2: controlChange + inputTick + StkFrames tick.
    Mesh2D m( 8, 7 );
    m.setInputPosition( 0.4, 0.3 );
    m.noteOn( 220.0, 0.75 );
    for ( int i = 0; i < 64; ++i ) m.tick();
    m.setNX( 6 );
    m.setNY( 5 );
    for ( int i = 0; i < 8; ++i ) m.tick();
    m.controlChange( 2, 64.0 );
    m.controlChange( 4, 64.0 );
    m.controlChange( 11, 100.0 );
    m.controlChange( 1, 32.0 );
    double got[6];
    got[0] = m.inputTick( 0.5 );
    got[1] = m.inputTick( 0.5 );
    got[2] = m.inputTick( 0.5 );
    got[3] = m.inputTick( 0.5 );
    StkFrames f( 16, 1 );
    m.tick( f );
    double sum = 0.0;
    for ( unsigned int i = 0; i < f.frames(); ++i ) sum += f[i];
    got[4] = sum;
    got[5] = m.energy();
    for ( int i = 0; i < 6; ++i ) CHECK( got[i] == GOLD_L2[i] );
  }
  { // Scenario L3: clear() silences the mesh (baseline probe behavior).
    Mesh2D m( 5, 4 );
    m.setInputPosition( 0.4, 0.3 );
    m.noteOn( 220.0, 0.75 );
    double energy = 0.0;
    for ( int i = 0; i < 180; ++i ) { double y = m.tick(); energy += y*y; }
    m.clear();
    double after = 0.0;
    for ( int i = 0; i < 17; ++i ) after += m.tick();
    CHECK( energy == GOLD_L3[0] );
    CHECK( after == GOLD_L3[1] );
  }
}

// ------------------------------------------------------------------
// 2. Full rectangle under an explicit contour: four-edge boundary
//    rules, bit-exact against the reference, distinct from the legacy
//    asymmetric path.
// ------------------------------------------------------------------
static void testFullRectContour()
{
  const int NX = 8, NY = 7;
  Mesh2D m( NX, NY );
  RefMesh r( NX, NY );
  std::vector<bool> mask = fullMask( NX, NY );
  std::vector<StkFloat> cf = constCoef( NX, NY, 0.93 );
  CHECK( m.setContour( mask, cf ) );
  CHECK( m.hasContour() );
  r.setContour( toChar( mask ), toDbl( cf ) );

  setInputJunction( m, NX, NY, 3, 2 );
  m.noteOn( 220.0, 0.7 );
  r.noteOn( 3, 2, 0.7 );

  Mesh2D legacy( NX, NY ); // same strike on the legacy path
  setInputJunction( legacy, NX, NY, 3, 2 );
  legacy.noteOn( 220.0, 0.7 );

  bool differsFromLegacy = false;
  for ( int i = 0; i < 300; ++i ) {
    double a = m.tick();
    double b = r.tick();
    CHECK( a == b );
    CHECK( m.sampleJunction( 1, 1 ) == r.sample( 1, 1 ) );
    CHECK( m.sampleJunction( 3, 2 ) == r.sample( 3, 2 ) );
    CHECK( m.sampleJunction( 6, 5 ) == r.sample( 6, 5 ) );
    CHECK( m.sampleJunction( 0, 0 ) == r.sample( 0, 0 ) );
    if ( a != legacy.tick() ) differsFromLegacy = true;
  }
  // The contour path applies the four-edge OnePole rule on all four
  // sides, so it must eventually diverge from the asymmetric legacy
  // rectangle (whose far edges are unfiltered +1 reflections).
  CHECK( differsFromLegacy );

  // Out-of-grid sample points return zero.
  CHECK( m.sampleJunction( NX-1, 0 ) == 0.0 );
  CHECK( m.sampleJunction( 0, NY-1 ) == 0.0 );
  CHECK( m.sampleJunction( 100, 100 ) == 0.0 );
  CHECK( !m.junctionActive( NX-1, 0 ) );
  CHECK( m.junctionActive( NX-2, NY-2 ) );
}

// ------------------------------------------------------------------
// 3. Re-installing the identical contour must be invisible, in both
//    buffer parities: compare against the unedited rectangle baseline.
// ------------------------------------------------------------------
static std::vector<double> runRectWithIdentityEdit( int nx, int ny, int editAt )
{
  Mesh2D m( nx, ny );
  std::vector<bool> mask = fullMask( nx, ny );
  std::vector<StkFloat> cf = constCoef( nx, ny, 0.9 );
  CHECK( m.setContour( mask, cf ) );
  setInputJunction( m, nx, ny, 2, 3 );
  m.noteOn( 220.0, 0.7 );
  std::vector<double> out;
  for ( int i = 0; i < 200; ++i ) {
    if ( i == editAt ) CHECK( m.setContour( mask, cf ) ); // identical re-install
    out.push_back( m.tick() );
    out.push_back( m.sampleJunction( 3, 3 ) );
    out.push_back( m.sampleJunction( 5, 6 ) );
  }
  return out;
}

static void testIdentityEditParity()
{
  std::vector<double> baseline = runRectWithIdentityEdit( 8, 8, -1 );
  std::vector<double> editEven = runRectWithIdentityEdit( 8, 8, 40 ); // counter_ even (tick0 next)
  std::vector<double> editOdd  = runRectWithIdentityEdit( 8, 8, 41 ); // counter_ odd  (tick1 next)
  CHECK( baseline.size() == editEven.size() );
  for ( size_t i = 0; i < baseline.size(); ++i ) {
    CHECK( editEven[i] == baseline[i] );
    CHECK( editOdd[i] == baseline[i] );
  }
}

// ------------------------------------------------------------------
// 4. Real topology edits (hole punched, then restored) in both buffer
//    parities, bit-exact against the reference; restored edges restart
//    from rest.
// ------------------------------------------------------------------
static void testTopologyEditParity()
{
  const int NX = 8, NY = 8;
  const int edits[2] = { 40, 41 }; // counter_ even / odd at edit time
  for ( int e = 0; e < 2; ++e ) {
    const int editAt = edits[e];
    Mesh2D m( NX, NY );
    RefMesh r( NX, NY );
    std::vector<bool> full = fullMask( NX, NY );
    std::vector<StkFloat> cf = constCoef( NX, NY, 0.9 );
    std::vector<bool> hole = full;
    for ( int x = 4; x <= 5; ++x )
      for ( int y = 4; y <= 5; ++y )
        hole[jidx( NX, NY, x, y )] = false;

    CHECK( m.setContour( full, cf ) );
    r.setContour( toChar( full ), toDbl( cf ) );
    setInputJunction( m, NX, NY, 2, 3 );
    m.noteOn( 220.0, 0.7 );
    r.noteOn( 2, 3, 0.7 );

    for ( int i = 0; i < 200; ++i ) {
      if ( i == editAt ) { // punch the hole
        CHECK( m.setContour( hole, cf ) );
        r.setContour( toChar( hole ), toDbl( cf ) );
        CHECK( !m.junctionActive( 4, 4 ) );
      }
      if ( i == editAt + 60 ) { // restore the full rectangle
        CHECK( m.setContour( full, cf ) );
        r.setContour( toChar( full ), toDbl( cf ) );
        CHECK( m.junctionActive( 4, 4 ) );
      }
      double a = m.tick();
      double b = r.tick();
      CHECK( a == b );
      CHECK( m.sampleJunction( 3, 3 ) == r.sample( 3, 3 ) );
      CHECK( m.sampleJunction( 4, 4 ) == r.sample( 4, 4 ) );
      CHECK( m.sampleJunction( 6, 6 ) == r.sample( 6, 6 ) );
      if ( i == editAt + 60 ) {
        // The restored junction's four links restarted from rest, so
        // its first scattering after the restore sees no incoming wave.
        CHECK( m.sampleJunction( 4, 4 ) == 0.0 );
      }
    }
  }
}

// ------------------------------------------------------------------
// 5. No sound through holes, I: a static full-height barrier splits
//    the membrane; the far side stays exactly zero.
// ------------------------------------------------------------------
static void testBarrierStatic()
{
  const int NX = 12, NY = 7;
  Mesh2D m( NX, NY );
  RefMesh r( NX, NY );
  std::vector<bool> mask = fullMask( NX, NY );
  for ( int y = 0; y < NY-1; ++y )
    mask[jidx( NX, NY, 5, y )] = false; // barrier column
  std::vector<StkFloat> cf = constCoef( NX, NY, 0.95 );
  CHECK( m.setContour( mask, cf ) );
  r.setContour( toChar( mask ), toDbl( cf ) );

  setInputJunction( m, NX, NY, 2, 3 );
  m.noteOn( 220.0, 0.8 );
  r.noteOn( 2, 3, 0.8 );

  for ( int i = 0; i < 400; ++i ) {
    double a = m.tick();
    double b = r.tick();
    CHECK( a == b );
    CHECK( m.sampleJunction( 8, 3 ) == 0.0 );  // beyond the barrier
    CHECK( m.sampleJunction( 10, 5 ) == 0.0 ); // beyond the barrier
    CHECK( m.sampleJunction( 5, 3 ) == 0.0 );  // inside the barrier
    CHECK( m.sampleJunction( 2, 3 ) == r.sample( 2, 3 ) );
    CHECK( m.sampleJunction( 8, 3 ) == r.sample( 8, 3 ) );
    CHECK( m.sampleJunction( 4, 6 ) == r.sample( 4, 6 ) );
  }
  CHECK( m.energy() > 0.0 ); // the near side keeps ringing
}

// ------------------------------------------------------------------
// 6. No sound through holes, II: the barrier is punched while the
//    wavefront is in flight toward it (both buffer parities).  The
//    commit must sever the links so that no stale wave leaks across.
// ------------------------------------------------------------------
static void testBarrierPunched()
{
  const int NX = 12, NY = 7;
  const int punches[2] = { 8, 9 }; // counter_ even / odd at punch time
  for ( int p = 0; p < 2; ++p ) {
    const int punchAt = punches[p];
    Mesh2D m( NX, NY );
    RefMesh r( NX, NY );
    std::vector<bool> full = fullMask( NX, NY );
    std::vector<StkFloat> cf = constCoef( NX, NY, 0.95 );
    CHECK( m.setContour( full, cf ) );
    r.setContour( toChar( full ), toDbl( cf ) );

    std::vector<bool> barrier = full;
    for ( int y = 0; y < NY-1; ++y )
      barrier[jidx( NX, NY, 8, y )] = false;

    setInputJunction( m, NX, NY, 0, 3 );
    m.noteOn( 220.0, 0.8 );
    r.noteOn( 0, 3, 0.8 );

    for ( int i = 0; i < 400; ++i ) {
      if ( i == punchAt ) { // wavefront is inside the barrier's link slots now
        CHECK( m.setContour( barrier, cf ) );
        r.setContour( toChar( barrier ), toDbl( cf ) );
      }
      double a = m.tick();
      double b = r.tick();
      CHECK( a == b );
      CHECK( m.sampleJunction( 3, 3 ) == r.sample( 3, 3 ) );
      if ( i >= punchAt ) {
        CHECK( m.sampleJunction( 8, 3 ) == 0.0 );  // punched column
        CHECK( m.sampleJunction( 9, 3 ) == 0.0 );  // far side
        CHECK( m.sampleJunction( 10, 6 ) == 0.0 ); // far side
        CHECK( m.sampleJunction( 9, 3 ) == r.sample( 9, 3 ) );
      }
    }
    CHECK( m.energy() > 0.0 ); // the near side keeps ringing
  }
}

// ------------------------------------------------------------------
// 7. L-shaped and holed membranes struck with the same short pulse:
//    record arrival times and tails at two sample points.
// ------------------------------------------------------------------
struct Probe {
  int x, y;
  int arrival;
  double earlySum, earlyCount, tailSum;
  double last[4];
  Probe( int px, int py ) : x( px ), y( py ), arrival( -1 ), earlySum( 0.0 ),
                            earlyCount( 0.0 ), tailSum( 0.0 ) {
    last[0] = last[1] = last[2] = last[3] = 0.0;
  }
};

static void runMembraneReport( const char* name, const std::vector<bool>& mask,
                               const std::vector<StkFloat>& cf, int nx, int ny,
                               Probe& p1, Probe& p2 )
{
  const int TICKS = 600;
  const int TAIL = 128;
  Mesh2D m( nx, ny );
  RefMesh r( nx, ny );
  CHECK( m.setContour( mask, cf ) );
  r.setContour( toChar( mask ), toDbl( cf ) );

  setInputJunction( m, nx, ny, 1, 4 ); // same short pulse for both membranes
  m.noteOn( 220.0, 0.8 );
  r.noteOn( 1, 4, 0.8 );

  Probe* probes[2] = { &p1, &p2 };
  bool scalarNonzero = false;
  for ( int t = 0; t < TICKS; ++t ) {
    double out = m.tick();
    if ( out != 0.0 ) scalarNonzero = true;
    CHECK( out == r.tick() );
    for ( int k = 0; k < 2; ++k ) {
      Probe& p = *probes[k];
      double v = m.sampleJunction( p.x, p.y );
      CHECK( v == r.sample( p.x, p.y ) );
      CHECK( std::isfinite( v ) );
      if ( p.arrival < 0 && v != 0.0 ) p.arrival = t;
      if ( p.arrival >= 0 && t < p.arrival + 100 ) { p.earlySum += v*v; p.earlyCount += 1.0; }
      if ( t >= TICKS - TAIL ) p.tailSum += v*v;
      p.last[0] = p.last[1]; p.last[1] = p.last[2]; p.last[2] = p.last[3]; p.last[3] = v;
    }
  }

  std::printf( "  %s\n", name );
  for ( int k = 0; k < 2; ++k ) {
    Probe& p = *probes[k];
    double earlyRms = p.earlyCount > 0.0 ? std::sqrt( p.earlySum / p.earlyCount ) : 0.0;
    double tailRms = std::sqrt( p.tailSum / TAIL );
    std::printf( "    probe (%d,%d): arrival tick %d, early RMS %.6g, tail RMS %.6g, tail %.4g %.4g %.4g %.4g\n",
                 p.x, p.y, p.arrival, earlyRms, tailRms,
                 (double) p.last[0], (double) p.last[1], (double) p.last[2], (double) p.last[3] );
    CHECK( p.arrival >= 0 );
    CHECK( tailRms < earlyRms ); // lossy boundaries: the tail decays
    p.earlySum = earlyRms; p.tailSum = tailRms; // reuse slots for the report below
  }
  std::printf( "    scalar corner output %s (corner junction %s)\n",
               scalarNonzero ? "nonzero" : "silent",
               scalarNonzero ? "active" : "cut" );
}

static void testLShapeAndHole()
{
  const int NX = 10, NY = 10;
  std::vector<StkFloat> cf = constCoef( NX, NY, 0.95 );

  // L shape: the x>=5 && y>=5 corner block is cut away.  Cells along
  // the cut carry boundaries of different orientations on adjacent
  // grid points (e.g. (8,4) ends in +x and +y, (4,8) in +x and +y of
  // the other axis).
  std::vector<bool> lmask = fullMask( NX, NY );
  for ( int x = 5; x < NX-1; ++x )
    for ( int y = 5; y < NY-1; ++y )
      lmask[jidx( NX, NY, x, y )] = false;

  // Holed: a 4x3 block of holes at x in [3,6], y in [3,5].
  std::vector<bool> hmask = fullMask( NX, NY );
  for ( int x = 3; x <= 6; ++x )
    for ( int y = 3; y <= 5; ++y )
      hmask[jidx( NX, NY, x, y )] = false;

  std::printf( "L-shape / holed membrane report (strike at junction (1,4), amplitude 0.8):\n" );
  Probe lp1( 2, 2 ), lp2( 8, 4 );
  runMembraneReport( "L-shaped membrane:", lmask, cf, NX, NY, lp1, lp2 );
  Probe hp1( 2, 2 ), hp2( 8, 4 );
  runMembraneReport( "holed membrane:", hmask, cf, NX, NY, hp1, hp2 );

  // Wavefront geometry: Manhattan distance from (1,4).
  CHECK( lp1.arrival == 3 );  // direct path
  CHECK( lp2.arrival == 7 );  // straight down the y=4 row
  CHECK( hp1.arrival == 3 );  // direct path
  CHECK( hp2.arrival == 11 ); // hole blocks the row: 4-tick detour
}

// ------------------------------------------------------------------
// 8. A strike landing in a hole does not excite the mesh; sample
//    points in a hole return zero.
// ------------------------------------------------------------------
static void testStrikeAndSampleInHole()
{
  const int NX = 10, NY = 10;
  Mesh2D m( NX, NY );
  std::vector<bool> mask = fullMask( NX, NY );
  for ( int x = 3; x <= 6; ++x )
    for ( int y = 3; y <= 5; ++y )
      mask[jidx( NX, NY, x, y )] = false;
  CHECK( m.setContour( mask, constCoef( NX, NY, 0.95 ) ) );

  setInputJunction( m, NX, NY, 4, 4 ); // inside the hole
  m.noteOn( 220.0, 0.8 );
  for ( int i = 0; i < 50; ++i ) CHECK( m.tick() == 0.0 );
  CHECK( m.energy() == 0.0 );
  CHECK( m.sampleJunction( 4, 4 ) == 0.0 ); // hole
  CHECK( m.sampleJunction( 0, 0 ) == 0.0 ); // active but unexcited

  // inputTick into a hole: no injection, but one sample is still computed.
  CHECK( m.inputTick( 1.0 ) == 0.0 );
  CHECK( m.energy() == 0.0 );

  // Aiming at an active junction excites the mesh as usual.
  setInputJunction( m, NX, NY, 1, 1 );
  m.noteOn( 220.0, 0.8 );
  CHECK( m.energy() > 0.0 );
}

// ------------------------------------------------------------------
// 9. Invalid contour arguments leave the entire old scene untouched.
// ------------------------------------------------------------------
static void testInvalidContourKeepsScene()
{
  const int NX = 6, NY = 6;
  Mesh2D m( NX, NY );
  RefMesh r( NX, NY );
  std::vector<bool> mask = fullMask( NX, NY );
  std::vector<StkFloat> cf = constCoef( NX, NY, 0.9 );
  CHECK( m.setContour( mask, cf ) );
  r.setContour( toChar( mask ), toDbl( cf ) );
  setInputJunction( m, NX, NY, 2, 2 );
  m.noteOn( 220.0, 0.6 );
  r.noteOn( 2, 2, 0.6 );
  for ( int i = 0; i < 20; ++i ) CHECK( m.tick() == r.tick() );

  double e0 = m.energy();

  // Wrong argument sizes.
  CHECK( !m.setContour( fullMask( 5, 5 ), constCoef( 5, 5, 0.9 ) ) );
  CHECK( !m.setContour( mask, constCoef( 5, 5, 0.9 ) ) );
  CHECK( !m.setContour( fullMask( 5, 5 ), cf ) );

  // Out-of-range / non-finite coefficients on active junctions.
  std::vector<StkFloat> bad = cf;
  bad[4*jidx( NX, NY, 2, 2 )+1] = 1.5;
  CHECK( !m.setContour( mask, bad ) );
  bad = cf;
  bad[4*jidx( NX, NY, 0, 0 )+0] = -1.0000001;
  CHECK( !m.setContour( mask, bad ) );
  bad = cf;
  bad[4*jidx( NX, NY, 3, 4 )+3] = std::numeric_limits<double>::quiet_NaN();
  CHECK( !m.setContour( mask, bad ) );
  bad = cf;
  bad[4*jidx( NX, NY, 3, 4 )+2] = std::numeric_limits<double>::infinity();
  CHECK( !m.setContour( mask, bad ) );

  // The old scene is fully preserved.
  CHECK( m.hasContour() );
  CHECK( m.energy() == e0 );
  for ( int i = 0; i < 60; ++i ) {
    CHECK( m.tick() == r.tick() );
    CHECK( m.sampleJunction( 2, 2 ) == r.sample( 2, 2 ) );
    CHECK( m.sampleJunction( 4, 4 ) == r.sample( 4, 4 ) );
  }

  // Boundary coefficients of exactly +/-1 are legal.
  CHECK( m.setContour( mask, constCoef( NX, NY, 1.0 ) ) );
  r.setContour( toChar( mask ), toDbl( constCoef( NX, NY, 1.0 ) ) );
  CHECK( m.setContour( mask, constCoef( NX, NY, -1.0 ) ) );
  r.setContour( toChar( mask ), toDbl( constCoef( NX, NY, -1.0 ) ) );
  CHECK( m.setContour( mask, cf ) );
  r.setContour( toChar( mask ), toDbl( cf ) );

  // Coefficients of inactive junctions are ignored (even NaN).
  std::vector<bool> hole = mask;
  hole[jidx( NX, NY, 3, 3 )] = false;
  std::vector<StkFloat> nanCoef = cf;
  for ( int d = 0; d < 4; ++d )
    nanCoef[4*jidx( NX, NY, 3, 3 )+d] = std::numeric_limits<double>::quiet_NaN();
  CHECK( m.setContour( hole, nanCoef ) );
  r.setContour( toChar( hole ), toDbl( nanCoef ) );
  for ( int i = 0; i < 60; ++i ) {
    CHECK( m.tick() == r.tick() );
    CHECK( m.sampleJunction( 2, 2 ) == r.sample( 2, 2 ) );
    CHECK( m.sampleJunction( 3, 3 ) == 0.0 );
  }
}

// ------------------------------------------------------------------
// 10. A coefficient-only edit keeps every waveguide (and its waves)
//     intact: the stored energy is unchanged by the edit.
// ------------------------------------------------------------------
static void testCoefficientEditPreservesWaves()
{
  const int NX = 7, NY = 7;
  Mesh2D m( NX, NY );
  RefMesh r( NX, NY );
  std::vector<bool> mask = fullMask( NX, NY );
  CHECK( m.setContour( mask, constCoef( NX, NY, 0.9 ) ) );
  r.setContour( toChar( mask ), toDbl( constCoef( NX, NY, 0.9 ) ) );
  setInputJunction( m, NX, NY, 3, 3 );
  m.noteOn( 220.0, 0.9 );
  r.noteOn( 3, 3, 0.9 );
  for ( int i = 0; i < 30; ++i ) CHECK( m.tick() == r.tick() );

  double e0 = m.energy();
  CHECK( m.setContour( mask, constCoef( NX, NY, 0.4 ) ) ); // same mask, new gains
  r.setContour( toChar( mask ), toDbl( constCoef( NX, NY, 0.4 ) ) );
  CHECK( m.energy() == e0 ); // incoming waves kept

  for ( int i = 0; i < 100; ++i ) {
    CHECK( m.tick() == r.tick() );
    CHECK( m.sampleJunction( 3, 3 ) == r.sample( 3, 3 ) );
    CHECK( m.sampleJunction( 5, 1 ) == r.sample( 5, 1 ) );
  }
}

// ------------------------------------------------------------------
// 11. Mode switches: legacy <-> contour mid-stream, and setNX/setNY
//     discarding the contour on grid changes.
// ------------------------------------------------------------------
static void testModeSwitch()
{
  const int NX = 8, NY = 8;
  Mesh2D m( NX, NY );
  RefMesh r( NX, NY );

  // Legacy phase (also cross-checks legacy-mode sampleJunction).
  setInputJunction( m, NX, NY, 2, 2 );
  m.noteOn( 220.0, 0.7 );
  r.noteOn( 2, 2, 0.7 );
  for ( int i = 0; i < 25; ++i ) {
    CHECK( m.tick() == r.tick() );
    CHECK( m.sampleJunction( 2, 2 ) == r.sample( 2, 2 ) );
    CHECK( m.sampleJunction( 6, 6 ) == r.sample( 6, 6 ) );
  }

  // Enabling a full-rectangle contour mid-stream keeps the waves.
  double e0 = m.energy();
  CHECK( m.setContour( fullMask( NX, NY ), constCoef( NX, NY, 0.9 ) ) );
  r.setContour( toChar( fullMask( NX, NY ) ), toDbl( constCoef( NX, NY, 0.9 ) ) );
  CHECK( m.energy() == e0 );
  for ( int i = 0; i < 40; ++i ) CHECK( m.tick() == r.tick() );

  // Punch a hole, then return to the legacy rectangular path.
  std::vector<bool> hole = fullMask( NX, NY );
  for ( int x = 4; x <= 5; ++x )
    for ( int y = 4; y <= 5; ++y )
      hole[jidx( NX, NY, x, y )] = false;
  CHECK( m.setContour( hole, constCoef( NX, NY, 0.9 ) ) );
  r.setContour( toChar( hole ), toDbl( constCoef( NX, NY, 0.9 ) ) );
  for ( int i = 0; i < 40; ++i ) CHECK( m.tick() == r.tick() );

  m.clearContour();
  r.clearContour();
  CHECK( !m.hasContour() );
  CHECK( m.junctionActive( 4, 4 ) ); // legacy: every grid point active
  for ( int i = 0; i < 40; ++i ) {
    CHECK( m.tick() == r.tick() );
    CHECK( m.sampleJunction( 4, 4 ) == r.sample( 4, 4 ) );
  }

  // setNX/setNY keep the contour when the size is unchanged ...
  CHECK( m.setContour( hole, constCoef( NX, NY, 0.9 ) ) );
  r.setContour( toChar( hole ), toDbl( constCoef( NX, NY, 0.9 ) ) );
  for ( int i = 0; i < 20; ++i ) CHECK( m.tick() == r.tick() );
  m.setNX( NX );
  CHECK( m.hasContour() );
  m.setNY( NY );
  CHECK( m.hasContour() );
  for ( int i = 0; i < 20; ++i ) CHECK( m.tick() == r.tick() );

  // ... and discard it when the junction grid changes.
  m.setNX( 6 );
  CHECK( !m.hasContour() );
  for ( int i = 0; i < 20; ++i ) CHECK( std::isfinite( m.tick() ) );
  CHECK( m.setContour( fullMask( 6, NY ), constCoef( 6, NY, 0.9 ) ) ); // new grid size
  CHECK( m.hasContour() );
  m.setNY( 7 );
  CHECK( !m.hasContour() );
  for ( int i = 0; i < 20; ++i ) CHECK( std::isfinite( m.tick() ) );
}

// ------------------------------------------------------------------
// 12. StkFrames ticking matches scalar ticking; clear() silences the
//     field but keeps the contour.
// ------------------------------------------------------------------
static void testFramesAndClear()
{
  const int NX = 9, NY = 8;
  Mesh2D a( NX, NY ), b( NX, NY );
  std::vector<bool> mask = fullMask( NX, NY );
  std::vector<StkFloat> cf = constCoef( NX, NY, 0.88 );
  CHECK( a.setContour( mask, cf ) );
  CHECK( b.setContour( mask, cf ) );
  setInputJunction( a, NX, NY, 3, 4 );
  setInputJunction( b, NX, NY, 3, 4 );
  a.noteOn( 200.0, 0.65 );
  b.noteOn( 200.0, 0.65 );

  std::vector<double> scalar;
  for ( int i = 0; i < 64; ++i ) scalar.push_back( a.tick() );
  StkFrames f( 64, 1 );
  b.tick( f );
  for ( int i = 0; i < 64; ++i ) CHECK( f[i] == scalar[i] );

  // clear() silences the field, keeps the contour installed.
  Mesh2D c( NX, NY );
  RefMesh rc( NX, NY );
  std::vector<bool> hole = mask;
  hole[jidx( NX, NY, 4, 3 )] = false;
  CHECK( c.setContour( hole, constCoef( NX, NY, 0.9 ) ) );
  rc.setContour( toChar( hole ), toDbl( constCoef( NX, NY, 0.9 ) ) );
  setInputJunction( c, NX, NY, 2, 2 );
  c.noteOn( 210.0, 0.5 );
  rc.noteOn( 2, 2, 0.5 );
  for ( int i = 0; i < 30; ++i ) CHECK( c.tick() == rc.tick() );

  c.clear();
  rc.clear();
  CHECK( c.hasContour() );
  CHECK( !c.junctionActive( 4, 3 ) ); // mask retained
  CHECK( c.sampleJunction( 2, 2 ) == 0.0 );
  for ( int i = 0; i < 30; ++i ) {
    CHECK( c.tick() == 0.0 );
    CHECK( rc.tick() == 0.0 );
  }

  setInputJunction( c, NX, NY, 2, 2 );
  c.noteOn( 210.0, 0.5 );
  rc.noteOn( 2, 2, 0.5 );
  for ( int i = 0; i < 60; ++i ) {
    CHECK( c.tick() == rc.tick() );
    CHECK( c.sampleJunction( 2, 2 ) == rc.sample( 2, 2 ) );
  }
}

int main()
{
  testLegacyGolden();
  testFullRectContour();
  testIdentityEditParity();
  testTopologyEditParity();
  testBarrierStatic();
  testBarrierPunched();
  testLShapeAndHole();
  testStrikeAndSampleInHole();
  testInvalidContourKeepsScene();
  testCoefficientEditPreservesWaves();
  testModeSwitch();
  testFramesAndClear();

  std::printf( "%d checks, %d failures\n", g_checks, g_failures );
  return g_failures == 0 ? 0 : 1;
}
