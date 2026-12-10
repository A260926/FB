//base_marcher.h
#pragma once
#include "field_view.h"
#include "fmheap.h"
#include <memory>

const unsigned int MaximumDimension = 12;

// Cell states held in the int32 state_ array. Non-negative values are
// current heap slots (the cell is in the narrow band); the negative
// sentinels below mark the other lifecycle stages. This single array
// replaces both the old long long flag array and the int heapptr array.
const int ST_FAR    = -1;
const int ST_FROZEN = -2;
const int ST_MASK   = -3;

#include <limits>
#define doubleEpsilon            std::numeric_limits<double>::epsilon()
#define maxDouble                std::numeric_limits<double>::max()

class baseMarcher
{
public:
  baseMarcher(const DoubleField &phi, const DoubleField &speed,
              const MaskField &mask, const MaskField &extMask,
              double *dx, double *distance, double *f_ext,
              int ndim, const int *shape,
              bool self_test, int order, double narrow, int periodic);

  virtual ~baseMarcher();
  void             march();
  int              getError() const { return error_; }

private:
  void             buildState();
  void             initalizeNarrow();
  void             solve();
  void             _setIndex(int current, int coord[MaximumDimension])
  {
    int rem = current;
    for (int i = 0; i < dim_; i++)
    {
      coord[i] = rem / shift_[i]; // integer assignment is like floor()
      rem -= coord[i] * shift_[i];
    }
  }

  int              _getIndex(int coord[MaximumDimension])
  {
    int ret = 0;
    for (int i = 0; i < dim_; i++) ret += coord[i] * shift_[i];
    return ret;
  }

  double            narrow_;
  int               order_;
  std::unique_ptr<fmheap> heap_;
  int               shape_[MaximumDimension];    // size of each dimension
  int               shift_[MaximumDimension];
  int               periodic_;
  bool              self_test_;

  // One entry per cell for lifecycle state (sentinels or current heap
  // slot), plus the narrow-band address heap sized to the far-field count.
  int             * state_;
  int             * heapStorage_;
  int               maxHeap_;

protected:
  // derived classes must implement these functions
  virtual void     initializeFrozen() = 0;
  virtual double   updatePointOrderTwo(int i) = 0;
  virtual double   updatePointOrderOne(int i) = 0;

  // hook for subclasses that need to alter the state before marching,
  // e.g. the travel time marcher masks cells with negligible speed
  virtual void     prepareState() { }

  // derived classes may implement these functions
  virtual void     cleanUp() { }
  virtual void     finalizePoint(int i, double phi_i) { }

  int              _getN(int current, int dim, int dir, int blockedState)
  {
    // for a given point find the neighbor in the given dimension and
    // direction.
    // Return -1 if neighbor point is invalid (out of bounds)
    // Return -1 if neighbor point has state_ value equal to blockedState
    int coord[MaximumDimension];
    _setIndex(current, coord);
    int newc = coord[dim] + dir;

    if (periodic_ & 1 << dim) {
      if (newc == -1)                  newc = shape_[dim] - 1;
      else if (newc == -2)             newc = shape_[dim] - 2;
      else if (newc == shape_[dim])    newc = 0;
      else if (newc == shape_[dim] + 1) newc = 1;
      coord[dim] = newc;
      return _getIndex(coord);
    }

    if (newc >= shape_[dim] || newc < 0) return -1;
    int newa = current + dir * shift_[dim];
    if (state_[newa] == blockedState) return -1;
    return newa;
  }

  // lifecycle state accessors for the derived marchers
  int              stateAt(int i) const { return state_[i]; }
  void             setState(int i, int s) { state_[i] = s; }

  double          * distance_; // return value modified in place
  double          * f_ext_;
  DoubleField       phi_;
  DoubleField       speed_;
  MaskField         mask_;
  MaskField         extMask_;
  double          * dx_;
  int               error_;
  int               dim_;            // number of dimensions
  int               size_;           // flat size
  double            idx2_[MaximumDimension];
};
