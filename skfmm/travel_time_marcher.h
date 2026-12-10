//travel_time_marcher.h
#include "distance_marcher.h"

class travelTimeMarcher : public distanceMarcher
{
public:
  travelTimeMarcher(const DoubleField &phi, const DoubleField &speed,
                    const MaskField &mask, const MaskField &extMask,
                    double *dx, double *distance, double *f_ext,
                    int ndim, const int *shape,
                    bool self_test, int order,
                    double narrow, int periodic) :
    distanceMarcher(phi, speed, mask, extMask, dx, distance, f_ext, ndim,
                    shape, self_test, order, narrow, periodic) { }

  virtual ~travelTimeMarcher() { }

protected:
  virtual void             prepareState();
  virtual void             initializeFrozen();
  virtual double           updatePointOrderTwo(int i);
  virtual double           solveQuadratic(int i, const double &a,
                                          const double &b, double &c);

private:
  // Recursive second-order update. avoidMask is a bitmask of the
  // dimensions dropped from the stencil. Fixed-size stack storage keeps
  // this allocation-free (the dimensionality is at most MaximumDimension).
  double                   updatePointOrderTwoMasked(int i, unsigned avoidMask);
};
