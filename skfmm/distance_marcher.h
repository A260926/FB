//distance_marcher.h
#pragma once
#include "base_marcher.h"

class distanceMarcher : public baseMarcher
{
public:
  distanceMarcher(const DoubleField &phi, const DoubleField &speed,
                  const MaskField &mask, const MaskField &extMask,
                  double *dx, double *distance, double *f_ext,
                  int ndim, const int *shape,
                  bool self_test, int order, double narrow, int periodic):
    baseMarcher(phi, speed, mask, extMask, dx, distance, f_ext, ndim,
                shape, self_test, order, narrow, periodic) { }
  virtual ~distanceMarcher() { }

protected:
  virtual double           solveQuadratic(int i, const double &a,
                                          const double &b, double &c);

  virtual void             initializeFrozen();
  virtual double           updatePointOrderOne(int i);
  virtual double           updatePointOrderTwo(int i);
};
