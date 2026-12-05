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
#include <algorithm>

namespace stk {

// Fixed boundary-filter pole for every explicit-contour direction port.
static const StkFloat CONTOUR_POLE = 0.05;

Mesh2D :: Mesh2D( unsigned short nX, unsigned short nY )
{
  if ( nX == 0.0 || nY == 0.0 ) {
    oStream_ << "Mesh2D::Mesh2D: one or more argument is equal to zero!";
    handleError( StkError::FUNCTION_ARGUMENT );
  }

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

  this->clearMesh();

  counter_ = 0;
  xInput_ = 0;
  yInput_ = 0;

  // Explicit contour engine starts disabled; the legacy path is unchanged.
  contourEnabled_ = false;
  cW_ = 0;
  cH_ = 0;
  sampleX_ = 0;
  sampleY_ = 0;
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

  // Reset the explicit contour wave/filter state while keeping the
  // installed mask and reflection coefficients.
  if ( contourEnabled_ )
    this->clearContourState();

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

  // Explicit contour engine: sum the live incoming wave variables of
  // every active port (plus a small contribution from filter states).
  if ( contourEnabled_ ) {
    StkFloat e = 0.0;
    int n = cW_ * cH_;
    for ( int k=0; k<4*n; k++ ) {
      StkFloat t = cIn_[k];
      e += t*t;
    }
    for ( size_t k=0; k<cReflFilter_.size(); k++ ) {
      StkFloat t = cReflFilter_[k].lastOut();
      e += 0.25 * t*t;
    }
    return e;
  }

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

void Mesh2D :: noteOn( StkFloat frequency, StkFloat amplitude )
{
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
  // With an explicit contour installed, route the legacy input position
  // onto the corresponding contour node (clamped to the node grid) and
  // run the contour scattering beat.  The legacy path below is untouched
  // when no contour is installed.
  if ( contourEnabled_ ) {
    int gx = (int) xInput_;
    int gy = (int) yInput_;
    if ( gx >= cW_ ) gx = cW_ - 1;
    if ( gy >= cH_ ) gy = cH_ - 1;
    this->strikeGrid( gx, gy, input );
    lastFrame_[0] = this->tick();
    return lastFrame_[0];
  }

  if ( counter_ & 1 ) {
    vxp1_[xInput_][yInput_] += input;
    vyp1_[xInput_][yInput_] += input;
    lastFrame_[0] = tick1();
  }
  else {
    vxp_[xInput_][yInput_] += input;
    vyp_[xInput_][yInput_] += input;
    lastFrame_[0] = tick0();
  }

  counter_++;
  return lastFrame_[0];
}

StkFloat Mesh2D :: tick( unsigned int )
{
  if ( contourEnabled_ ) {
    lastFrame_[0] = this->tickContour();
    counter_++;
    return lastFrame_[0];
  }

  lastFrame_[0] = ((counter_ & 1) ? this->tick1() : this->tick0());
  counter_++;
  return lastFrame_[0];
}

const StkFloat VSCALE = 0.5;

StkFloat Mesh2D :: tick0( void )
{
  int x, y;
  StkFloat outsamp = 0;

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

//================================================================
// Explicit contour engine
//
// The contour lives entirely in the vectors below; the legacy
// v_/vxp_/... arrays and the filterX_/filterY_ banks are only used by
// the original tick0()/tick1() path when no contour is installed.
//================================================================

bool Mesh2D :: validContourParameters( const unsigned char* active,
                                       const StkFloat* reflect ) const
{
  if ( active == 0 || reflect == 0 ) {
    oStream_ << "Mesh2D::setContour: null mask or reflection coefficient array!";
    handleError( StkError::WARNING );
    return false;
  }

  const int nodes = (int)( NX_ - 1 ) * (int)( NY_ - 1 );
  for ( int k=0; k<4*nodes; k++ ) {
    StkFloat c = reflect[k];
    if ( !std::isfinite( c ) || c < (StkFloat)(-1.0) || c > (StkFloat)1.0 ) {
      oStream_ << "Mesh2D::setContour: reflection coefficient index " << k
               << " (" << c << ") is not finite and within [-1,1]!";
      handleError( StkError::WARNING );
      return false;
    }
  }
  return true;
}

bool Mesh2D :: setContour( const unsigned char* active, const StkFloat* reflect )
{
  // Validate everything before mutating any state: invalid contour
  // parameters must preserve the entire previous scene.
  if ( !this->validContourParameters( active, reflect ) )
    return false;

  const int W = (int)( NX_ - 1 );
  const int H = (int)( NY_ - 1 );
  const int N = W * H;

  // Snapshot the previous scene for endpoint-identity migration.
  const bool hadOld = contourEnabled_ && cW_ == W && cH_ == H;
  std::vector<unsigned char> oldActive;
  std::vector<StkFloat>      oldIn;
  std::vector<StkFloat>      oldVel;
  std::vector<int>           oldNeighbor;
  if ( hadOld ) {
    oldActive   = cActive_;
    oldIn       = cIn_;
    oldVel      = cVel_;
    oldNeighbor = cNeighbor_;
  }

  // Build the new mask, coefficients and neighbour topology locally.
  std::vector<unsigned char> newActive( N, 0 );
  for ( int i=0; i<N; ++i )
    newActive[i] = active[i] ? (unsigned char)1 : (unsigned char)0;

  std::vector<StkFloat> newRefl( 4*N );
  for ( int k=0; k<4*N; ++k )
    newRefl[k] = reflect[k];

  static const int dirDx[4] = { -1, +1, 0,  0 };
  static const int dirDy[4] = {  0,  0, -1, +1 };

  std::vector<int> newNeighbor( 4*N, -1 );
  for ( int y=0; y<H; ++y ) {
    for ( int x=0; x<W; ++x ) {
      int i = y*W + x;
      if ( !newActive[i] ) continue;
      for ( int d=0; d<4; ++d ) {
        int nx = x + dirDx[d];
        int ny = y + dirDy[d];
        if ( nx >= 0 && nx < W && ny >= 0 && ny < H && newActive[ny*W+nx] )
          newNeighbor[i*4+d] = ny*W + nx;
      }
    }
  }

  std::vector<StkFloat> newIn( 4*N, (StkFloat)0.0 );
  std::vector<StkFloat> newVel( N, (StkFloat)0.0 );

  // One independent OnePole per node-direction port (pole fixed at 0.05;
  // the gain is the direction reflection coefficient).
  if ( (int)cReflFilter_.size() != 4*N )
    cReflFilter_.assign( 4*N, OnePole( CONTOUR_POLE ) );

  // Migrate wave/filter state according to waveguide endpoint identity.
  for ( int y=0; y<H; ++y ) {
    for ( int x=0; x<W; ++x ) {
      int i = y*W + x;
      if ( !newActive[i] ) continue;

      newVel[i] = ( hadOld && oldActive[i] ) ? oldVel[i] : (StkFloat)0.0;

      for ( int d=0; d<4; ++d ) {
        int k = i*4 + d;
        cReflFilter_[k].setPole( CONTOUR_POLE );
        cReflFilter_[k].setGain( newRefl[k] );

        bool newConnected = ( newNeighbor[k] >= 0 );
        bool identityKept = false;
        bool oldConnected = false;
        if ( hadOld && oldActive[i] ) {
          oldConnected = ( oldNeighbor[k] >= 0 );
          // The port identity is the fixed grid coordinate + direction;
          // the waveguide identity survives only while connectivity in
          // that direction is unchanged.
          identityKept = ( oldConnected == newConnected );
        }

        if ( identityKept ) {
          // Existing waveguide with unchanged endpoints: retain the wave
          // currently arriving on this port.
          newIn[k] = oldIn[k];
          if ( newConnected ) {
            // Internal ports never use their OnePole; keep it quiet.
            cReflFilter_[k].clear();
          }
          // Unchanged boundary port: the same OnePole object keeps its
          // delay state (only pole/gain were refreshed above).
        }
        else {
          // New edge/port or changed topology: start from rest and do
          // not carry over any previous boundary filter state.
          newIn[k] = (StkFloat)0.0;
          cReflFilter_[k].clear();
        }
      }
    }
  }

  // Commit the new scene.
  cW_ = W;
  cH_ = H;
  cActive_.swap( newActive );
  cRefl_.swap( newRefl );
  cNeighbor_.swap( newNeighbor );
  cIn_.swap( newIn );
  cNext_.assign( 4*N, (StkFloat)0.0 );
  cVel_.swap( newVel );
  if ( sampleX_ < 0 || sampleX_ >= W ) sampleX_ = W - 1;
  if ( sampleY_ < 0 || sampleY_ >= H ) sampleY_ = H - 1;
  contourEnabled_ = true;
  return true;
}

bool Mesh2D :: setContour( const bool* active, const StkFloat* reflect )
{
  if ( active == 0 || reflect == 0 ) return false;
  const int nodes = (int)( NX_ - 1 ) * (int)( NY_ - 1 );
  std::vector<unsigned char> mask( nodes );
  for ( int i=0; i<nodes; ++i )
    mask[i] = active[i] ? (unsigned char)1 : (unsigned char)0;
  return this->setContour( mask.data(), reflect );
}

bool Mesh2D :: setContour( const char* active, const StkFloat* reflect )
{
  if ( active == 0 || reflect == 0 ) return false;
  const int nodes = (int)( NX_ - 1 ) * (int)( NY_ - 1 );
  std::vector<unsigned char> mask( nodes );
  for ( int i=0; i<nodes; ++i )
    mask[i] = active[i] ? (unsigned char)1 : (unsigned char)0;
  return this->setContour( mask.data(), reflect );
}

bool Mesh2D :: setContour( const int* active, const StkFloat* reflect )
{
  if ( active == 0 || reflect == 0 ) return false;
  const int nodes = (int)( NX_ - 1 ) * (int)( NY_ - 1 );
  std::vector<unsigned char> mask( nodes );
  for ( int i=0; i<nodes; ++i )
    mask[i] = active[i] ? (unsigned char)1 : (unsigned char)0;
  return this->setContour( mask.data(), reflect );
}

bool Mesh2D :: setContour( const std::vector<unsigned char>& active,
                           const std::vector<StkFloat>& reflect )
{
  const int nodes = (int)( NX_ - 1 ) * (int)( NY_ - 1 );
  if ( (int)active.size() != nodes || (int)reflect.size() != 4*nodes ) {
    oStream_ << "Mesh2D::setContour: vector size mismatch (mask="
             << active.size() << " expected " << nodes
             << ", reflect=" << reflect.size() << " expected " << 4*nodes
             << ").";
    handleError( StkError::WARNING );
    return false;
  }
  return this->setContour( active.data(), reflect.data() );
}

bool Mesh2D :: setContour( const std::vector<bool>& active,
                           const std::vector<StkFloat>& reflect )
{
  const int nodes = (int)( NX_ - 1 ) * (int)( NY_ - 1 );
  if ( (int)active.size() != nodes || (int)reflect.size() != 4*nodes ) {
    oStream_ << "Mesh2D::setContour: vector<bool> size mismatch.";
    handleError( StkError::WARNING );
    return false;
  }
  std::vector<unsigned char> mask( nodes );
  for ( int i=0; i<nodes; ++i )
    mask[i] = active[i] ? (unsigned char)1 : (unsigned char)0;
  return this->setContour( mask.data(), reflect.data() );
}

bool Mesh2D :: setContour( const std::vector<char>& active,
                           const std::vector<StkFloat>& reflect )
{
  const int nodes = (int)( NX_ - 1 ) * (int)( NY_ - 1 );
  if ( (int)active.size() != nodes || (int)reflect.size() != 4*nodes ) {
    oStream_ << "Mesh2D::setContour: vector<char> size mismatch.";
    handleError( StkError::WARNING );
    return false;
  }
  std::vector<unsigned char> mask( nodes );
  for ( int i=0; i<nodes; ++i )
    mask[i] = active[i] ? (unsigned char)1 : (unsigned char)0;
  return this->setContour( mask.data(), reflect.data() );
}

bool Mesh2D :: setContour( const std::vector<int>& active,
                           const std::vector<StkFloat>& reflect )
{
  const int nodes = (int)( NX_ - 1 ) * (int)( NY_ - 1 );
  if ( (int)active.size() != nodes || (int)reflect.size() != 4*nodes ) {
    oStream_ << "Mesh2D::setContour: vector<int> size mismatch.";
    handleError( StkError::WARNING );
    return false;
  }
  std::vector<unsigned char> mask( nodes );
  for ( int i=0; i<nodes; ++i )
    mask[i] = active[i] ? (unsigned char)1 : (unsigned char)0;
  return this->setContour( mask.data(), reflect.data() );
}

bool Mesh2D :: setContour( const std::vector<unsigned char>& active,
                           const std::vector<float>& reflect )
{
  const int nodes = (int)( NX_ - 1 ) * (int)( NY_ - 1 );
  if ( (int)active.size() != nodes || (int)reflect.size() != 4*nodes ) {
    oStream_ << "Mesh2D::setContour: float vector size mismatch.";
    handleError( StkError::WARNING );
    return false;
  }
  std::vector<StkFloat> coefficients( reflect.begin(), reflect.end() );
  return this->setContour( active.data(), coefficients.data() );
}

void Mesh2D :: clearContour( void )
{
  contourEnabled_ = false;
  cW_ = 0;
  cH_ = 0;
  cActive_.clear();
  cRefl_.clear();
  cNeighbor_.clear();
  cIn_.clear();
  cNext_.clear();
  cVel_.clear();
  cReflFilter_.clear();
}

bool Mesh2D :: isGridActive( int x, int y ) const
{
  if ( !contourEnabled_ || x < 0 || y < 0 || x >= cW_ || y >= cH_ )
    return false;
  return cActive_[ y*cW_ + x ] != 0;
}

StkFloat Mesh2D :: gridReflection( int x, int y, int direction ) const
{
  if ( direction < 0 || direction > 3 || !this->isGridActive( x, y ) )
    return (StkFloat)0.0;
  return cRefl_[ ( y*cW_ + x )*4 + direction ];
}

std::vector<unsigned char> Mesh2D :: contourMask( void ) const
{
  return cActive_;
}

std::vector<StkFloat> Mesh2D :: contourReflections( void ) const
{
  return cRefl_;
}

void Mesh2D :: setGridSamplePosition( int x, int y )
{
  sampleX_ = x;
  sampleY_ = y;
}

void Mesh2D :: strikeGrid( int x, int y, StkFloat amplitude )
{
  if ( !contourEnabled_ ) return;
  if ( x < 0 || y < 0 || x >= cW_ || y >= cH_ ) return;
  int i = y*cW_ + x;
  if ( !cActive_[i] ) return; // a strike landing in a hole does not excite

  // Same two-incoming-port coupling as the legacy noteOn(): the pulse is
  // added to the -x and -y incoming channels of the junction.  It is read
  // by the next contour scattering beat (cIn_ is the live input buffer
  // between ticks).
  int b = i*4;
  cIn_[ b + GRID_NEG_X ] += amplitude;
  cIn_[ b + GRID_NEG_Y ] += amplitude;
}

StkFloat Mesh2D :: sampleGrid( int x, int y ) const
{
  if ( !contourEnabled_ ) return (StkFloat)0.0;
  if ( x < 0 || y < 0 || x >= cW_ || y >= cH_ ) return (StkFloat)0.0;
  int i = y*cW_ + x;
  if ( !cActive_[i] ) return (StkFloat)0.0; // empty grid point
  return cVel_[i];
}

StkFloat Mesh2D :: strikeGridTick( int x, int y, StkFloat amplitude )
{
  if ( !this->isGridActive( x, y ) )
    return (StkFloat)0.0; // hole / out of range: no excitation
  this->strikeGrid( x, y, amplitude );
  (void)this->tick(); // one scattering beat; counter advances as usual
  return this->sampleGrid( x, y );
}

void Mesh2D :: clearContourState( void )
{
  std::fill( cIn_.begin(), cIn_.end(), (StkFloat)0.0 );
  std::fill( cNext_.begin(), cNext_.end(), (StkFloat)0.0 );
  std::fill( cVel_.begin(), cVel_.end(), (StkFloat)0.0 );
  for ( size_t k=0; k<cReflFilter_.size(); ++k )
    cReflFilter_[k].clear();
}

StkFloat Mesh2D :: tickContour( void )
{
  const int W = cW_;
  const int H = cH_;

  // Update junction velocities and the four outgoing waves per node.
  for ( int y=0; y<H; ++y ) {
    for ( int x=0; x<W; ++x ) {
      int i = y*W + x;
      if ( !cActive_[i] ) {
        cVel_[i] = (StkFloat)0.0;
        continue;
      }

      int b = i*4;
      StkFloat in0 = cIn_[b+GRID_NEG_X];
      StkFloat in1 = cIn_[b+GRID_POS_X];
      StkFloat in2 = cIn_[b+GRID_NEG_Y];
      StkFloat in3 = cIn_[b+GRID_POS_Y];
      StkFloat v = ( in0 + in1 + in2 + in3 ) * (StkFloat)0.5;
      cVel_[i] = v;

      for ( int d=0; d<4; ++d ) {
        StkFloat outD = v - cIn_[b+d];
        int k = b + d;
        int neighbour = cNeighbor_[k];

        if ( neighbour >= 0 ) {
          // Legal adjacent port: hand the outgoing wave to the neighbour's
          // opposite channel.  The buffer swap at the end of the beat
          // delays the exchange by exactly one tick.
          int opposite;
          if ( d == GRID_NEG_X )      opposite = GRID_POS_X;
          else if ( d == GRID_POS_X ) opposite = GRID_NEG_X;
          else if ( d == GRID_NEG_Y ) opposite = GRID_POS_Y;
          else                        opposite = GRID_NEG_Y;
          cNext_[ neighbour*4 + opposite ] = outD;
        }
        else {
          // Missing neighbour: this direction's outgoing wave drives its
          // own independent OnePole (pole 0.05, gain = reflection coeff);
          // the filtered reflection is next beat's incoming on this port.
          cNext_[k] = cReflFilter_[k].tick( outD );
        }
      }
    }
  }

  // Ping-pong the incoming buffers.  Every active port slot in cNext_ was
  // written exactly once during the scattering above.
  cIn_.swap( cNext_ );

  // The scalar tick() output is the velocity at the configured grid sample
  // point (zero when that point is a hole).  Arbitrary grid points are
  // read with sampleGrid() after each beat.
  StkFloat outSample = (StkFloat)0.0;
  if ( sampleX_ >= 0 && sampleX_ < W && sampleY_ >= 0 && sampleY_ < H ) {
    int i = sampleY_*W + sampleX_;
    if ( cActive_[i] )
      outSample = cVel_[i];
  }
  lastFrame_[0] = outSample;
  return outSample;
}

} // stk namespace
