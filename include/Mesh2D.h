#ifndef STK_MESH2D_H
#define STK_MESH2D_H

#include "Instrmnt.h"
#include "OnePole.h"
#include <vector>
#include <cstddef>

namespace stk {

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

    In addition to the original fixed rectangular mesh
    (the "legacy" asymmetric boundary path, used when no
    explicit contour is installed), this class supports an
    explicit contour represented by an activity mask on the
    velocity-node grid [0,NX-2] x [0,NY-2] together with four
    reflection coefficients per active node.  In the contour
    engine every active junction scatters four incoming waves
    as v = 0.5 * sum(in), each outgoing wave is out = v - in,
    legal adjacent ports exchange the outgoing wave with a
    one-beat delay, and every missing-neighbour direction is
    reflected through its own OnePole (pole fixed at 0.05,
    gain equal to that direction's reflection coefficient).
*/
/***************************************************/

const unsigned short NXMAX = 12;
const unsigned short NYMAX = 12;

class Mesh2D : public Instrmnt
{
 public:
  //! Direction indices for the four per-node reflection channels.
  /*!
    Channel \c d of node (x,y) is the port pointing towards the
    neighbour at offset \a dirOffset[d].  The flat coefficient
    arrays use the layout \c index = (y * nodeNX + x) * 4 + d.
  */
  enum GridDirection {
    GRID_NEG_X = 0, //!< port towards (x-1, y) (west,  -x)
    GRID_POS_X = 1, //!< port towards (x+1, y) (east,  +x)
    GRID_NEG_Y = 2, //!< port towards (x, y-1) (south, -y)
    GRID_POS_Y = 3  //!< port towards (x, y+1) (north, +y)
  };

  //! Class constructor, taking the x and y dimensions in samples.
  Mesh2D( unsigned short nX, unsigned short nY );

  //! Class destructor.
  ~Mesh2D( void );

  //! Reset and clear all internal state.
  void clear( void );

  //! Set the x dimension size in samples.
  void setNX( unsigned short lenX );

  //! Set the y dimension size in samples.
  void setNY( unsigned short lenY );

  //! Set the x, y input position on a 0.0 - 1.0 scale.
  void setInputPosition( StkFloat xFactor, StkFloat yFactor );

  //! Set the loss filters gains (0.0 - 1.0).
  void setDecay( StkFloat decayFactor );

  //! Impulse the mesh with the given amplitude (frequency ignored).
  void noteOn( StkFloat frequency, StkFloat amplitude );

  //! Stop a note with the given amplitude (speed of decay) ... currently ignored.
  void noteOff( StkFloat amplitude );

  //! Calculate and return the signal energy stored in the mesh.
  StkFloat energy( void );

  //! Input a sample to the mesh and compute one output sample.
  StkFloat inputTick( StkFloat input );

  //! Perform the control change specified by \e number and \e value (0.0 - 128.0).
  void controlChange( int number, StkFloat value );

  //! Compute and return one output sample.
  StkFloat tick( unsigned int channel = 0 );

  //! Fill a channel of the StkFrames object with computed outputs.
  /*!
    The \c channel argument must be less than the number of
    channels in the StkFrames argument (the first channel is specified
    by 0).  However, range checking is only performed if _STK_DEBUG_
    is defined during compilation, in which case an out-of-range value
    will trigger an StkError exception.
  */
  StkFrames& tick( StkFrames& frames, unsigned int channel = 0 );

  //================================================================
  // Explicit contour (activity mask + per-direction reflections)
  //================================================================

  //! Number of velocity-node columns on the contour grid (NX_-1).
  unsigned short contourNodeNX( void ) const { return (unsigned short)( NX_ - 1 ); }

  //! Number of velocity-node rows on the contour grid (NY_-1).
  unsigned short contourNodeNY( void ) const { return (unsigned short)( NY_ - 1 ); }

  //! Install an explicit contour from a raw activity mask and coefficient array.
  /*!
    \param active   Array of contourNodeNX()*contourNodeNY() mask flags,
                    indexed \c (y*nodeNX + x).  Any non-zero value marks
                    node (x,y) active.  Mask cells outside the active set
                    are holes: they have no junction and never participate
                    in the update.
    \param reflect  Array of 4*nodeNX*nodeNY StkFloat reflection
                    coefficients in GridDirection order.  Every value must
                    be finite and within [-1,1]; coefficients attached to
                    inactive cells are still validated but unused.

    The contour is installed atomically: if any argument is invalid the
    previous contour, its wave variables and its boundary filter states
    are preserved exactly and \c false is returned (a warning is emitted
    through the STK error handler).

    When replacing a contour between two ticks, waveguides whose endpoint
    identities are unchanged keep their in-flight waves, unchanged boundary
    ports keep their OnePole state, newly created edges start from rest,
    and edges whose connectivity changed (internal <-> boundary or endpoint
    appearing/disappearing) are reset together with their filter state.
  */
  bool setContour( const unsigned char* active, const StkFloat* reflect );

  //! Install an explicit contour from a bool mask and coefficient array.
  bool setContour( const bool* active, const StkFloat* reflect );

  //! Install an explicit contour from a char mask and coefficient array.
  bool setContour( const char* active, const StkFloat* reflect );

  //! Install an explicit contour from an int mask and coefficient array.
  bool setContour( const int* active, const StkFloat* reflect );

  //! Install an explicit contour from STK-float vector arrays.
  /*!
    \p active.size() must equal contourNodeNX()*contourNodeNY() and
    \p reflect.size() must equal 4 times that value.
  */
  bool setContour( const std::vector<unsigned char>& active,
                   const std::vector<StkFloat>& reflect );

  //! Install an explicit contour from bool/StkFloat vectors.
  bool setContour( const std::vector<bool>& active,
                   const std::vector<StkFloat>& reflect );

  //! Install an explicit contour from char/StkFloat vectors.
  bool setContour( const std::vector<char>& active,
                   const std::vector<StkFloat>& reflect );

  //! Install an explicit contour from int/StkFloat vectors.
  bool setContour( const std::vector<int>& active,
                   const std::vector<StkFloat>& reflect );

  //! Install an explicit contour from float coefficient vectors.
  bool setContour( const std::vector<unsigned char>& active,
                   const std::vector<float>& reflect );

  //! Remove the explicit contour and return to the legacy rectangular path.
  /*! The contour wave/filter state is discarded.  The legacy wave arrays
      are left as they were (they are only used by the legacy tick path). */
  void clearContour( void );

  //! Return true while the explicit contour engine is active.
  bool hasContour( void ) const { return contourEnabled_; }

  //! Return true if grid node (x,y) is an active contour node.
  bool isGridActive( int x, int y ) const;

  //! Return the reflection coefficient of node (x,y), direction d.
  /*! Returns 0 for out-of-range or inactive cells. */
  StkFloat gridReflection( int x, int y, int direction ) const;

  //! Return a copy of the current activity mask (nodeNX*nodeNY bytes).
  std::vector<unsigned char> contourMask( void ) const;

  //! Return a copy of the current flat reflection array (4*nodeNX*nodeNY).
  std::vector<StkFloat> contourReflections( void ) const;

  //! Strike grid node (x,y) with a short pulse of the given amplitude.
  /*!
    The pulse is added to the node's incoming wave channels for the next
    scattering (same two-channel coupling as the legacy noteOn: the -x
    and -y incoming ports).  Striking an inactive or out-of-range grid
    point (a hole) has no effect and does not excite the mesh.
  */
  void strikeGrid( int x, int y, StkFloat amplitude );

  //! Return the node velocity computed at the most recent contour scattering.
  /*!
    This is the velocity \f$v = 0.5\sum_{d=0}^{3} in_d\f$ of the beat
    currently/last computed for node (x,y).  Inactive, out-of-range and
    never-yet-computed grid points return zero.
  */
  StkFloat sampleGrid( int x, int y ) const;

  //! Strike a grid node and advance exactly one scattering beat.
  /*!
    Returns the struck node's velocity during that beat's scattering, or
    zero when the point is empty or out of range (in which case no tick is
    advanced by the strike itself; call tick() to advance the mesh).
  */
  StkFloat strikeGridTick( int x, int y, StkFloat amplitude );

  //! Set the grid point whose node velocity is returned by contour-mode tick().
  void setGridSamplePosition( int x, int y );

  //! Return the configured contour tick() sample column.
  int gridSampleX( void ) const { return sampleX_; }

  //! Return the configured contour tick() sample row.
  int gridSampleY( void ) const { return sampleY_; }

  // ---- Convenience aliases for the contour API ----
  bool setMask( const unsigned char* active, const StkFloat* reflect )
    { return this->setContour( active, reflect ); }
  bool setMask( const std::vector<unsigned char>& active,
                const std::vector<StkFloat>& reflect )
    { return this->setContour( active, reflect ); }
  bool setExplicitContour( const unsigned char* active, const StkFloat* reflect )
    { return this->setContour( active, reflect ); }
  void strikeAtGrid( int x, int y, StkFloat amplitude )
    { this->strikeGrid( x, y, amplitude ); }
  void hitGrid( int x, int y, StkFloat amplitude )
    { this->strikeGrid( x, y, amplitude ); }
  // Short natural names for grid strike / sampling.
  void strike( int x, int y, StkFloat amplitude )
    { this->strikeGrid( x, y, amplitude ); }
  void hit( int x, int y, StkFloat amplitude )
    { this->strikeGrid( x, y, amplitude ); }
  StkFloat sample( int x, int y ) const { return this->sampleGrid( x, y ); }
  StkFloat gridSample( int x, int y ) const { return this->sampleGrid( x, y ); }
  StkFloat gridVelocity( int x, int y ) const { return this->sampleGrid( x, y ); }
  StkFloat sampleAtGrid( int x, int y ) const { return this->sampleGrid( x, y ); }

 protected:

  StkFloat tick0();
  StkFloat tick1();
  void clearMesh();

  //! One contour scattering beat (spec four-way rule + port exchange).
  StkFloat tickContour();

  //! Validate the flat contour parameters without touching state.
  bool validContourParameters( const unsigned char* active,
                               const StkFloat* reflect ) const;

  //! Zero all contour wave variables, node velocities and filter states.
  void clearContourState();

  unsigned short NX_, NY_;
  unsigned short xInput_, yInput_;
  OnePole  filterX_[NXMAX];
  OnePole  filterY_[NYMAX];
  StkFloat v_[NXMAX-1][NYMAX-1]; // junction velocities
  StkFloat vxp_[NXMAX][NYMAX];   // positive-x velocity wave
  StkFloat vxm_[NXMAX][NYMAX];   // negative-x velocity wave
  StkFloat vyp_[NXMAX][NYMAX];   // positive-y velocity wave
  StkFloat vym_[NXMAX][NYMAX];   // negative-y velocity wave

  // Alternate buffers
  StkFloat vxp1_[NXMAX][NYMAX];  // positive-x velocity wave
  StkFloat vxm1_[NXMAX][NYMAX];  // negative-x velocity wave
  StkFloat vyp1_[NXMAX][NYMAX];  // positive-y velocity wave
  StkFloat vym1_[NXMAX][NYMAX];  // negative-y velocity wave

  int counter_; // time in samples

  // ---- Explicit contour engine state (independent of the legacy arrays) ----
  bool contourEnabled_;          //!< false until a valid setContour() call
  int cW_;                       //!< node columns = NX_-1 at install
  int cH_;                       //!< node rows    = NY_-1 at install
  int sampleX_;                  //!< grid point reported by contour tick()
  int sampleY_;
  std::vector<unsigned char> cActive_;   //!< cW_*cH_ activity mask
  std::vector<StkFloat> cRefl_;          //!< 4*cW_*cH_ coefficients
  std::vector<int>      cNeighbor_;      //!< 4*cW_*cH_ neighbour node or -1
  std::vector<StkFloat> cIn_;            //!< incoming waves for next scattering
  std::vector<StkFloat> cNext_;          //!< outgoing/routed next-beat waves
  std::vector<StkFloat> cVel_;           //!< velocities of the last scattering
  std::vector<OnePole>  cReflFilter_;    //!< one independent OnePole per port
};

inline StkFrames& Mesh2D :: tick( StkFrames& frames, unsigned int channel )
{
  unsigned int nChannels = lastFrame_.channels();
#if defined(_STK_DEBUG_)
  if ( channel > frames.channels() - nChannels ) {
    oStream_ << "Mesh2D::tick(): channel and StkFrames arguments are incompatible!";
    handleError( StkError::FUNCTION_ARGUMENT );
  }
#endif

  StkFloat *samples = &frames[channel];
  unsigned int j, hop = frames.channels() - nChannels;
  if ( nChannels == 1 ) {
    for ( unsigned int i=0; i<frames.frames(); i++, samples += hop )
      *samples++ = tick();
  }
  else {
    for ( unsigned int i=0; i<frames.frames(); i++, samples += hop ) {
      *samples++ = tick();
      for ( j=1; j<nChannels; j++ )
        *samples++ = lastFrame_[j];
    }
  }

  return frames;
}

} // stk namespace

#endif
