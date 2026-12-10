//extension_velocity_marcher.h

#include "distance_marcher.h"

class extensionVelocityMarcher : public distanceMarcher
{
public:
  extensionVelocityMarcher(const DoubleField &phi, const DoubleField &speed,
                           const MaskField &mask, const MaskField &extMask,
                           double *dx, double *distance, double *f_ext,
                           int ndim, const int *shape,
                           bool self_test, int order,
                           double narrow, int periodic) :
    distanceMarcher(phi, speed, mask, extMask, dx, distance, f_ext, ndim,
                    shape, self_test, order, narrow, periodic) { }
  virtual ~extensionVelocityMarcher() { }

protected:
  virtual void             initializeFrozen();
  virtual void             finalizePoint(int i, double phi_i);
  virtual void             cleanUp();
};
