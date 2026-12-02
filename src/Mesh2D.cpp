/***************************************************/
/*! \class Mesh2D
    \brief Two-dimensional rectilinear waveguide mesh class.

    This class implements a rectilinear,
    two-dimensional digital waveguide mesh
    structure.  For details, see Van Duyne and
    Smith, "Physical Modeling with the 2-D Digital
    Waveguide Mesh", Proceedings of the 1993
    International Computer Music Conference.

    This is a digital waveguide model, making its
    use possibly subject to patents held by Stanford
    University, Yamaha, and others.

    Control Change Numbers: 
       - X Dimension = 2
       - Y Dimension = 4
       - Mesh Decay = 11
       - X-Y Input Position = 1

    by Julius Smith, 2000--2002.
    Revised by Gary Scavone for STK, 2002.
*/
/***************************************************/

#include "Mesh2D.h"
#include "SKINImsg.h"
#include <cmath>

namespace stk {

namespace {

// Waveguide slot identity kinds.  A wave-variable array slot sits
// between the junctions on its two sides (or between one junction and
// the frame).  Two activity masks give the same identity for a given
// slot iff the kinds match, because the participating junctions are
// fully determined by the slot coordinates and the kind.
const int SLOT_DEAD = 0; // no active junction on either side
const int SLOT_LINK = 1; // active junctions on both sides
const int SLOT_LOW  = 2; // boundary stub of the junction on the low side
const int SLOT_HIGH = 3; // boundary stub of the junction on the high side

// Identity of the horizontal slot (x, y) holding the vxp/vxm wave pair
// between junctions (x-1, y) and (x, y).
int hSlotKind( int x, int y, int nx, const bool active[][NYMAX-1] )
{
  bool low  = ( x >= 1 )    && active[x-1][y]; // junction (x-1, y)
  bool high = ( x <= nx-2 ) && active[x][y];   // junction (x, y)
  if ( low && high ) return SLOT_LINK;
  if ( low )  return SLOT_LOW;  // +x port of junction (x-1, y)
  if ( high ) return SLOT_HIGH; // -x port of junction (x, y)
  return SLOT_DEAD;
}

// Identity of the vertical slot (x, y) holding the vyp/vym wave pair
// between junctions (x, y-1) and (x, y).
int vSlotKind( int x, int y, int ny, const bool active[][NYMAX-1] )
{
  bool low  = ( y >= 1 )    && active[x][y-1]; // junction (x, y-1)
  bool high = ( y <= ny-2 ) && active[x][y];   // junction (x, y)
  if ( low && high ) return SLOT_LINK;
  if ( low )  return SLOT_LOW;  // +y port of junction (x, y-1)
  if ( high ) return SLOT_HIGH; // -y port of junction (x, y)
  return SLOT_DEAD;
}

// Return true if the given port of junction (x, y) is terminated at a
// boundary (no active neighbor in that direction).
bool portTerminated( int x, int y, int dir, int nx, int ny, const bool active[][NYMAX-1] )
{
  switch ( dir ) {
  case MESH2D_DIR_XP: return x >= nx-2 || !active[x+1][y];
  case MESH2D_DIR_XM: return x <= 0    || !active[x-1][y];
  case MESH2D_DIR_YP: return y >= ny-2 || !active[x][y+1];
  default:            return y <= 0    || !active[x][y-1];
  }
}

} // anonymous namespace

Mesh2D :: Mesh2D( unsigned short nX, unsigned short nY )
{
  if ( nX == 0.0 || nY == 0.0 ) {
    oStream_ << "Mesh2D::Mesh2D: one or more argument is equal to zero!";
    handleError( StkError::FUNCTION_ARGUMENT );
  }

  contourEnabled_ = false;

  this->setNX( nX );
  this->setNY( nY );

  StkFloat pole = 0.05;
  unsigned short i;
  for ( i=0; i<NYMAX; i++ ) {
    filterY_[i].setPole( pole );
    filterY_[i].setGain( 0.99 );
  }

  for ( i=0; i<NXMAX; i++ ) {
    filterX_[i].setPole( pole );
    filterX_[i].setGain( 0.99 );
  }

  unsigned short x, y, d;
  for ( x=0; x<NXMAX-1; x++ ) {
    for ( y=0; y<NYMAX-1; y++ ) {
      active_[x][y] = true;
      for ( d=0; d<4; d++ ) {
        reflect_[x][y][d] = 1.0;
        contourFilter_[x][y][d].setPole( 0.05 );
        contourFilter_[x][y][d].setGain( 1.0 );
      }
    }
  }

  this->clearMesh();

  counter_ = 0;
  xInput_ = 0;
  yInput_ = 0;
}

Mesh2D :: ~Mesh2D( void )
{
}

void Mesh2D :: clear( void )
{
  this->clearMesh();

  unsigned short i;
  for ( i=0; i<NY_; i++ )
    filterY_[i].clear();

  for ( i=0; i<NX_; i++ )
    filterX_[i].clear();

  int x, y, d;
  for ( x=0; x<NXMAX-1; x++ )
    for ( y=0; y<NYMAX-1; y++ )
      for ( d=0; d<4; d++ )
        contourFilter_[x][y][d].clear();

  counter_ = 0;
}

void Mesh2D :: clearMesh( void )
{
  int x, y;
  for ( x=0; x<NXMAX-1; x++ ) {
    for ( y=0; y<NYMAX-1; y++ ) {
      v_[x][y] = 0;
    }
  }
  for ( x=0; x<NXMAX; x++ ) {
    for ( y=0; y<NYMAX; y++ ) {

      vxp_[x][y] = 0;
      vxm_[x][y] = 0;
      vyp_[x][y] = 0;
      vym_[x][y] = 0;

      vxp1_[x][y] = 0;
      vxm1_[x][y] = 0;
      vyp1_[x][y] = 0;
      vym1_[x][y] = 0;
    }
  }
}

StkFloat Mesh2D :: energy( void )
{
  // Return total energy contained in wave variables Note that some
  // energy is also contained in any filter delay elements.

  int x, y;
  StkFloat t;
  StkFloat e = 0;
  if ( counter_ & 1 ) { // Ready for Mesh2D::tick1() to be called.
    for ( x=0; x<NX_; x++ ) {
      for ( y=0; y<NY_; y++ ) {
        t = vxp1_[x][y];
        e += t*t;
        t = vxm1_[x][y];
        e += t*t;
        t = vyp1_[x][y];
        e += t*t;
        t = vym1_[x][y];
        e += t*t;
      }
    }
  }
  else { // Ready for Mesh2D::tick0() to be called.
    for ( x=0; x<NX_; x++ ) {
      for ( y=0; y<NY_; y++ ) {
        t = vxp_[x][y];
        e += t*t;
        t = vxm_[x][y];
        e += t*t;
        t = vyp_[x][y];
        e += t*t;
        t = vym_[x][y];
        e += t*t;
      }
    }
  }

  return e;
}

void Mesh2D :: setNX( unsigned short lenX )
{
  if ( lenX < 2 ) {
    oStream_ << "Mesh2D::setNX(" << lenX << "): Minimum length is 2!";
    handleError( StkError::WARNING ); return;
  }
  else if ( lenX > NXMAX ) {
    oStream_ << "Mesh2D::setNX(" << lenX << "): Maximum length is " << NXMAX << '!';
    handleError( StkError::WARNING ); return;
  }

  if ( contourEnabled_ && lenX != NX_ ) {
    oStream_ << "Mesh2D::setNX(" << lenX << "): discarding explicit contour (junction grid changed).";
    handleError( StkError::STATUS );
    this->clearContour();
  }

  NX_ = lenX;
}

void Mesh2D :: setNY( unsigned short lenY )
{
  if ( lenY < 2 ) {
    oStream_ << "Mesh2D::setNY(" << lenY << "): Minimum length is 2!";
    handleError( StkError::WARNING ); return;
  }
  else if ( lenY > NYMAX ) {
    oStream_ << "Mesh2D::setNY(" << lenY << "): Maximum length is " << NXMAX << '!';
    handleError( StkError::WARNING ); return;
  }

  if ( contourEnabled_ && lenY != NY_ ) {
    oStream_ << "Mesh2D::setNY(" << lenY << "): discarding explicit contour (junction grid changed).";
    handleError( StkError::STATUS );
    this->clearContour();
  }

  NY_ = lenY;
}

void Mesh2D :: setDecay( StkFloat decayFactor )
{
  if ( decayFactor < 0.0 || decayFactor > 1.0 ) {
    oStream_ << "Mesh2D::setDecay: decayFactor is out of range!";
    handleError( StkError::WARNING ); return;
  }

  int i;
  for ( i=0; i<NYMAX; i++ )
    filterY_[i].setGain( decayFactor );

  for (i=0; i<NXMAX; i++)
    filterX_[i].setGain( decayFactor );
}

void Mesh2D :: setInputPosition( StkFloat xFactor, StkFloat yFactor )
{
  if ( xFactor < 0.0 || xFactor > 1.0 ) {
    oStream_ << "Mesh2D::setInputPosition xFactor value is out of range!";
    handleError( StkError::WARNING ); return;
  }

  if ( yFactor < 0.0 || yFactor > 1.0 ) {
    oStream_ << "Mesh2D::setInputPosition yFactor value is out of range!";
    handleError( StkError::WARNING ); return;
  }

  xInput_ = (unsigned short) (xFactor * (NX_ - 1));
  yInput_ = (unsigned short) (yFactor * (NY_ - 1));
}

bool Mesh2D :: setContour( const std::vector< bool >& active, const std::vector< StkFloat >& reflection )
{
  unsigned int nJunctions = (unsigned int) (NX_ - 1) * (NY_ - 1);
  if ( active.size() != nJunctions || reflection.size() != 4 * nJunctions ) {
    oStream_ << "Mesh2D::setContour: argument sizes (" << active.size() << ", " << reflection.size()
             << ") do not match the " << (NX_-1) << " x " << (NY_-1) << " junction grid!";
    handleError( StkError::WARNING );
    return false;
  }

  // Validate everything before touching any state, so that an invalid
  // contour leaves the entire current scene untouched.
  int x, y, d;
  for ( x=0; x<NX_-1; x++ ) {
    for ( y=0; y<NY_-1; y++ ) {
      if ( !active[ x*(NY_-1) + y ] ) continue; // coefficients of inactive junctions are ignored
      for ( d=0; d<4; d++ ) {
        StkFloat r = reflection[ 4*(x*(NY_-1)+y) + d ];
        if ( !std::isfinite( r ) || r < -1.0 || r > 1.0 ) {
          oStream_ << "Mesh2D::setContour: reflection coefficient (" << r << ") at junction ("
                   << x << ", " << y << "), direction " << d << " is not finite or out of [-1, 1]!";
          handleError( StkError::WARNING );
          return false;
        }
      }
    }
  }

  this->commitContour( active, reflection );
  return true;
}

void Mesh2D :: commitContour( const std::vector< bool >& active, const std::vector< StkFloat >& reflection )
{
  bool oldActive[NXMAX-1][NYMAX-1];
  bool newActive[NXMAX-1][NYMAX-1];
  int x, y, d;

  // The legacy rectangular path corresponds to a fully active mask.
  for ( x=0; x<NXMAX-1; x++ ) {
    for ( y=0; y<NYMAX-1; y++ ) {
      oldActive[x][y] = contourEnabled_ ? active_[x][y] : true;
      newActive[x][y] = false;
    }
  }

  for ( x=0; x<NX_-1; x++ )
    for ( y=0; y<NY_-1; y++ )
      newActive[x][y] = active[ x*(NY_-1) + y ];

  // Waveguides whose endpoint identity is unchanged keep their
  // incoming waves; new or topology-changed edges restart from rest.
  this->reconcileWaveguides( oldActive, newActive );

  // Boundary filters keep their state only where the same junction
  // port was terminated in the same direction before and after.
  for ( x=0; x<NX_-1; x++ ) {
    for ( y=0; y<NY_-1; y++ ) {
      for ( d=0; d<4; d++ ) {
        if ( newActive[x][y] && portTerminated( x, y, d, NX_, NY_, newActive ) ) {
          bool wasTerminated = contourEnabled_ && oldActive[x][y] &&
                               portTerminated( x, y, d, NX_, NY_, oldActive );
          contourFilter_[x][y][d].setGain( reflection[ 4*(x*(NY_-1)+y) + d ] );
          if ( !wasTerminated )
            contourFilter_[x][y][d].clear();
        }
      }
    }
  }

  // Commit the new mask and coefficients.
  for ( x=0; x<NX_-1; x++ ) {
    for ( y=0; y<NY_-1; y++ ) {
      active_[x][y] = newActive[x][y];
      for ( d=0; d<4; d++ )
        reflect_[x][y][d] = reflection[ 4*(x*(NY_-1)+y) + d ];
    }
  }

  contourEnabled_ = true;
}

void Mesh2D :: clearContour( void )
{
  if ( !contourEnabled_ ) return;

  // The legacy rectangular path corresponds to a fully active mask, so
  // reconcile the waveguides against it before resuming the asymmetric
  // boundary rules.
  bool fullActive[NXMAX-1][NYMAX-1];
  int x, y;
  for ( x=0; x<NXMAX-1; x++ )
    for ( y=0; y<NYMAX-1; y++ )
      fullActive[x][y] = true;

  this->reconcileWaveguides( active_, fullActive );
  contourEnabled_ = false;

  // Restart the legacy boundary filters from rest.
  for ( x=0; x<NYMAX; x++ )
    filterY_[x].clear();

  for ( x=0; x<NXMAX; x++ )
    filterX_[x].clear();
}

void Mesh2D :: reconcileWaveguides( const bool oldActive[][NYMAX-1], const bool newActive[][NYMAX-1] )
{
  int x, y;

  // Horizontal slots hold the vxp/vxm wave pair.
  for ( x=0; x<NX_; x++ ) {
    for ( y=0; y<NY_-1; y++ ) {
      if ( hSlotKind( x, y, NX_, oldActive ) != hSlotKind( x, y, NX_, newActive ) ) {
        vxp_[x][y] = 0.0;
        vxm_[x][y] = 0.0;
        vxp1_[x][y] = 0.0;
        vxm1_[x][y] = 0.0;
      }
    }
  }

  // Vertical slots hold the vyp/vym wave pair.
  for ( x=0; x<NX_-1; x++ ) {
    for ( y=0; y<NY_; y++ ) {
      if ( vSlotKind( x, y, NY_, oldActive ) != vSlotKind( x, y, NY_, newActive ) ) {
        vyp_[x][y] = 0.0;
        vym_[x][y] = 0.0;
        vyp1_[x][y] = 0.0;
        vym1_[x][y] = 0.0;
      }
    }
  }
}

bool Mesh2D :: junctionActive( unsigned short x, unsigned short y ) const
{
  if ( x >= NX_-1 || y >= NY_-1 ) return false;
  return contourEnabled_ ? active_[x][y] : true;
}

StkFloat Mesh2D :: sampleJunction( unsigned short x, unsigned short y ) const
{
  if ( !this->junctionActive( x, y ) ) return 0.0;
  return v_[x][y];
}

bool Mesh2D :: inputJunctionActive( void ) const
{
  return ( xInput_ <= NX_-2 && yInput_ <= NY_-2 ) && active_[xInput_][yInput_];
}

void Mesh2D :: noteOn( StkFloat frequency, StkFloat amplitude )
{
  // A strike landing on an inactive contour junction (a hole) does not
  // excite the mesh.
  if ( contourEnabled_ && !this->inputJunctionActive() ) return;

  // Input at corner.
  if ( counter_ & 1 ) {
    vxp1_[xInput_][yInput_] += amplitude;
    vyp1_[xInput_][yInput_] += amplitude;
  }
  else {
    vxp_[xInput_][yInput_] += amplitude;
    vyp_[xInput_][yInput_] += amplitude;
  }
}

void Mesh2D :: noteOff( StkFloat amplitude )
{
  return;
}

StkFloat Mesh2D :: inputTick( StkFloat input )
{
  bool inject = !contourEnabled_ || this->inputJunctionActive();
  if ( counter_ & 1 ) {
    if ( inject ) {
      vxp1_[xInput_][yInput_] += input;
      vyp1_[xInput_][yInput_] += input;
    }
    lastFrame_[0] = tick1();
  }
  else {
    if ( inject ) {
      vxp_[xInput_][yInput_] += input;
      vyp_[xInput_][yInput_] += input;
    }
    lastFrame_[0] = tick0();
  }

  counter_++;
  return lastFrame_[0];
}

StkFloat Mesh2D :: tick( unsigned int )
{
  lastFrame_[0] = ((counter_ & 1) ? this->tick1() : this->tick0());
  counter_++;
  return lastFrame_[0];
}

const StkFloat VSCALE = 0.5;

StkFloat Mesh2D :: tick0( void )
{
  int x, y;
  StkFloat outsamp = 0;

  if ( contourEnabled_ )
    return tickContour( vxp_, vxm_, vyp_, vym_, vxp1_, vxm1_, vyp1_, vym1_ );

  // Update junction velocities.
  for (x=0; x<NX_-1; x++) {
    for (y=0; y<NY_-1; y++) {
      v_[x][y] = ( vxp_[x][y] + vxm_[x+1][y] + 
		  vyp_[x][y] + vym_[x][y+1] ) * VSCALE;
    }
  }    

  // Update junction outgoing waves, using alternate wave-variable buffers.
  for (x=0; x<NX_-1; x++) {
    for (y=0; y<NY_-1; y++) {
      StkFloat vxy = v_[x][y];
      // Update positive-going waves.
      vxp1_[x+1][y] = vxy - vxm_[x+1][y];
      vyp1_[x][y+1] = vxy - vym_[x][y+1];
      // Update minus-going waves.
      vxm1_[x][y] = vxy - vxp_[x][y];
      vym1_[x][y] = vxy - vyp_[x][y];
    }
  }    

  // Loop over velocity-junction boundary faces, update edge
  // reflections, with filtering.  We're only filtering on one x and y
  // edge here and even this could be made much sparser.
  for (y=0; y<NY_-1; y++) {
    vxp1_[0][y] = filterY_[y].tick(vxm_[0][y]);
    vxm1_[NX_-1][y] = vxp_[NX_-1][y];
  }
  for (x=0; x<NX_-1; x++) {
    vyp1_[x][0] = filterX_[x].tick(vym_[x][0]);
    vym1_[x][NY_-1] = vyp_[x][NY_-1];
  }

  // Output = sum of outgoing waves at far corner.  Note that the last
  // index in each coordinate direction is used only with the other
  // coordinate indices at their next-to-last values.  This is because
  // the "unit strings" attached to each velocity node to terminate
  // the mesh are not themselves connected together.
  outsamp = vxp_[NX_-1][NY_-2] + vyp_[NX_-2][NY_-1];

  return outsamp;
}

StkFloat Mesh2D :: tick1( void )
{
  int x, y;
  StkFloat outsamp = 0;

  if ( contourEnabled_ )
    return tickContour( vxp1_, vxm1_, vyp1_, vym1_, vxp_, vxm_, vyp_, vym_ );

  // Update junction velocities.
  for (x=0; x<NX_-1; x++) {
    for (y=0; y<NY_-1; y++) {
      v_[x][y] = ( vxp1_[x][y] + vxm1_[x+1][y] + 
		  vyp1_[x][y] + vym1_[x][y+1] ) * VSCALE;
    }
  }

  // Update junction outgoing waves, 
  // using alternate wave-variable buffers.
  for (x=0; x<NX_-1; x++) {
    for (y=0; y<NY_-1; y++) {
      StkFloat vxy = v_[x][y];

      // Update positive-going waves.
      vxp_[x+1][y] = vxy - vxm1_[x+1][y];
      vyp_[x][y+1] = vxy - vym1_[x][y+1];

      // Update minus-going waves.
      vxm_[x][y] = vxy - vxp1_[x][y];
      vym_[x][y] = vxy - vyp1_[x][y];
    }
  }

  // Loop over velocity-junction boundary faces, update edge
  // reflections, with filtering.  We're only filtering on one x and y
  // edge here and even this could be made much sparser.
  for (y=0; y<NY_-1; y++) {
    vxp_[0][y] = filterY_[y].tick(vxm1_[0][y]);
    vxm_[NX_-1][y] = vxp1_[NX_-1][y];
  }
  for (x=0; x<NX_-1; x++) {
    vyp_[x][0] = filterX_[x].tick(vym1_[x][0]);
    vym_[x][NY_-1] = vyp1_[x][NY_-1];
  }

  // Output = sum of outgoing waves at far corner.
  outsamp = vxp1_[NX_-1][NY_-2] + vyp1_[NX_-2][NY_-1];

  return outsamp;
}

StkFloat Mesh2D :: tickContour( StkFloat rxp[][NYMAX], StkFloat rxm[][NYMAX],
                                StkFloat ryp[][NYMAX], StkFloat rym[][NYMAX],
                                StkFloat wxp[][NYMAX], StkFloat wxm[][NYMAX],
                                StkFloat wyp[][NYMAX], StkFloat wym[][NYMAX] )
{
  int x, y;

  // Update junction velocities at active junctions only; holes hold no
  // junctions and never scatter.
  for ( x=0; x<NX_-1; x++ ) {
    for ( y=0; y<NY_-1; y++ ) {
      if ( active_[x][y] )
        v_[x][y] = ( rxp[x][y] + rxm[x+1][y] +
                     ryp[x][y] + rym[x][y+1] ) * VSCALE;
      else
        v_[x][y] = 0.0;
    }
  }

  // Update junction outgoing waves, using alternate wave-variable buffers.
  for ( x=0; x<NX_-1; x++ ) {
    for ( y=0; y<NY_-1; y++ ) {
      if ( !active_[x][y] ) continue;
      StkFloat vxy = v_[x][y];
      // Update positive-going waves.
      wxp[x+1][y] = vxy - rxm[x+1][y];
      wyp[x][y+1] = vxy - rym[x][y+1];
      // Update minus-going waves.
      wxm[x][y] = vxy - rxp[x][y];
      wym[x][y] = vxy - ryp[x][y];
    }
  }

  // Terminated ports (no active neighbor in that direction) reflect
  // the wave that left one tick ago through an independent OnePole
  // (pole 0.05, gain = the port's reflection coefficient); the
  // reflection becomes the port's incoming wave on the next tick.
  for ( x=0; x<NX_-1; x++ ) {
    for ( y=0; y<NY_-1; y++ ) {
      if ( !active_[x][y] ) continue;
      if ( portTerminated( x, y, MESH2D_DIR_XP, NX_, NY_, active_ ) )
        wxm[x+1][y] = contourFilter_[x][y][MESH2D_DIR_XP].tick( rxp[x+1][y] );
      if ( portTerminated( x, y, MESH2D_DIR_XM, NX_, NY_, active_ ) )
        wxp[x][y] = contourFilter_[x][y][MESH2D_DIR_XM].tick( rxm[x][y] );
      if ( portTerminated( x, y, MESH2D_DIR_YP, NX_, NY_, active_ ) )
        wym[x][y+1] = contourFilter_[x][y][MESH2D_DIR_YP].tick( ryp[x][y+1] );
      if ( portTerminated( x, y, MESH2D_DIR_YM, NX_, NY_, active_ ) )
        wyp[x][y] = contourFilter_[x][y][MESH2D_DIR_YM].tick( rym[x][y] );
    }
  }

  // Output = sum of outgoing waves at far corner (as in the legacy path).
  return rxp[NX_-1][NY_-2] + ryp[NX_-2][NY_-1];
}

void Mesh2D :: controlChange( int number, StkFloat value )
{
#if defined(_STK_DEBUG_)
  if ( Stk::inRange( value, 0.0, 128.0 ) == false ) {
    oStream_ << "Mesh2D::controlChange: value (" << value << ") is out of range!";
    handleError( StkError::WARNING ); return;
  }
#endif

  StkFloat normalizedValue = value * ONE_OVER_128;
  if ( number == 2 ) // 2
    this->setNX( (unsigned short) (normalizedValue * (NXMAX-2) + 2) );
  else if ( number == 4 ) // 4
    this->setNY( (unsigned short) (normalizedValue * (NYMAX-2) + 2) );
  else if ( number == 11 ) // 11
    this->setDecay( 0.9 + (normalizedValue * 0.1) );
  else if ( number == __SK_ModWheel_ ) // 1
    this->setInputPosition( normalizedValue, normalizedValue );
#if defined(_STK_DEBUG_)
  else {
    oStream_ << "Mesh2D::controlChange: undefined control number (" << number << ")!";
    handleError( StkError::WARNING );
  }
#endif
}

} // stk namespace
