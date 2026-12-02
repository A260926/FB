#ifndef STK_MESH2D_H
#define STK_MESH2D_H

#include "Instrmnt.h"
#include "OnePole.h"
#include <vector>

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

    An optional explicit contour (setContour) restricts the membrane to
    an arbitrary subset of the velocity-junction grid, allowing cut
    corners and local holes inside the fixed outer frame.  When no
    contour is installed, the legacy rectangular membrane with its
    asymmetric boundary path is used unchanged.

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

const unsigned short NXMAX = 12;
const unsigned short NYMAX = 12;

//! Boundary direction identifiers for explicit-contour reflection coefficients.
enum Mesh2DDirection {
  MESH2D_DIR_XP = 0, //!< positive x direction
  MESH2D_DIR_XM = 1, //!< negative x direction
  MESH2D_DIR_YP = 2, //!< positive y direction
  MESH2D_DIR_YM = 3  //!< negative y direction
};

class Mesh2D : public Instrmnt
{
 public:
  //! Class constructor, taking the x and y dimensions in samples.
  Mesh2D( unsigned short nX, unsigned short nY );

  //! Class destructor.
  ~Mesh2D( void );

  //! Reset and clear all internal state.
  void clear( void );

  //! Set the x dimension size in samples.
  /*!
    Installing a new x dimension while an explicit contour is active
    discards the contour (the junction grid it was defined on changes).
  */
  void setNX( unsigned short lenX );

  //! Set the y dimension size in samples.
  /*!
    Installing a new y dimension while an explicit contour is active
    discards the contour (the junction grid it was defined on changes).
  */
  void setNY( unsigned short lenY );

  //! Set the x, y input position on a 0.0 - 1.0 scale.
  void setInputPosition( StkFloat xFactor, StkFloat yFactor );

  //! Set the loss filters gains (0.0 - 1.0).
  void setDecay( StkFloat decayFactor );

  //! Install an explicit contour for the membrane.
  /*!
    The contour is described by an activity mask over the velocity
    junction grid [0, NX-2] x [0, NY-2], together with a reflection
    coefficient for each of the four directions of every active
    junction.  Inactive junctions (cut corners, holes) do not scatter
    waves: neighboring junctions treat the missing directions as
    boundaries, reflecting their outgoing waves through independent
    OnePole filters (pole fixed at 0.05, gain = the corresponding
    reflection coefficient).  Adjacent junctions can thus carry
    boundaries of different orientations.

    The \c active mask must contain (NX-1)*(NY-1) entries laid out as
    \c active[x*(NY-1)+y] for junction (x, y).  The \c reflection
    argument must contain four entries per junction in the same
    junction order, indexed as \c reflection[4*(x*(NY-1)+y)+d] with
    \c d one of MESH2D_DIR_XP, MESH2D_DIR_XM, MESH2D_DIR_YP,
    MESH2D_DIR_YM.  Reflection coefficients of active junctions must
    be finite and within [-1, 1]; coefficients of inactive junctions
    are ignored.

    If the arguments are invalid, the entire current scene (contour,
    waves, and filter states) is left untouched and \e false is
    returned.

    The contour may be replaced between any two ticks.  Waveguides
    that already exist with unchanged endpoint identities keep their
    incoming waves; newly created edges start from rest, and edges
    whose topology changed do not reuse previous boundary filter
    state.  A fully active mask is processed with the same four-edge
    boundary rules (not the legacy asymmetric ones).  While a contour
    is installed, changing the mesh dimensions with setNX()/setNY()
    discards the contour.
  */
  bool setContour( const std::vector< bool >& active, const std::vector< StkFloat >& reflection );

  //! Remove the explicit contour, resuming the legacy rectangular membrane.
  /*!
    Waveguides whose endpoint identity also exists in the full
    rectangle keep their incoming waves; all other edges restart from
    rest and the legacy boundary filters are cleared.
  */
  void clearContour( void );

  //! Return true if an explicit contour is currently installed.
  bool hasContour( void ) const { return contourEnabled_; }

  //! Return true if junction grid point (x, y) exists and is active.
  /*!
    Without an explicit contour, every grid point in [0, NX-2] x
    [0, NY-2] is active.
  */
  bool junctionActive( unsigned short x, unsigned short y ) const;

  //! Return the junction velocity of grid point (x, y) as computed during the most recent tick's scattering.
  /*!
    Empty (inactive) or out-of-range grid points return zero.
  */
  StkFloat sampleJunction( unsigned short x, unsigned short y ) const;

  //! Impulse the mesh with the given amplitude (frequency ignored).
  /*!
    With an explicit contour, a strike landing on an inactive junction
    (a hole) does not excite the mesh.
  */
  void noteOn( StkFloat frequency, StkFloat amplitude );

  //! Stop a note with the given amplitude (speed of decay) ... currently ignored.
  void noteOff( StkFloat amplitude );

  //! Calculate and return the signal energy stored in the mesh.
  StkFloat energy( void );

  //! Input a sample to the mesh and compute one output sample.
  /*!
    With an explicit contour, input at an inactive junction (a hole)
    is not injected, though one output sample is still computed.
  */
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

 protected:

  StkFloat tick0();
  StkFloat tick1();
  StkFloat tickContour( StkFloat rxp[][NYMAX], StkFloat rxm[][NYMAX],
                        StkFloat ryp[][NYMAX], StkFloat rym[][NYMAX],
                        StkFloat wxp[][NYMAX], StkFloat wxm[][NYMAX],
                        StkFloat wyp[][NYMAX], StkFloat wym[][NYMAX] );
  void commitContour( const std::vector< bool >& active, const std::vector< StkFloat >& reflection );
  void reconcileWaveguides( const bool oldActive[][NYMAX-1], const bool newActive[][NYMAX-1] );
  bool inputJunctionActive( void ) const;
  void clearMesh();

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

  // Explicit contour state.  The mask covers the junction grid
  // [0, NX-2] x [0, NY-2]; each active junction owns four boundary
  // filters, one per direction, used only while the corresponding
  // port is terminated (no active neighbor).
  bool contourEnabled_;
  bool active_[NXMAX-1][NYMAX-1];        // junction activity mask
  StkFloat reflect_[NXMAX-1][NYMAX-1][4]; // per-direction reflection coefficients
  OnePole contourFilter_[NXMAX-1][NYMAX-1][4]; // per-direction boundary filters

  int counter_; // time in samples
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
