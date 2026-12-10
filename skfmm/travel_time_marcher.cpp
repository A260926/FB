//travel_time_marcher.cpp

#include "travel_time_marcher.h"
#include "math.h"
#include "fmheap.h"
#include <limits>
#include <stdexcept>

void travelTimeMarcher::prepareState()
{
  // we need to be carefull here: very small speed values can result
  // in an overflow. Mask them off exactly as the original constructor did.
  for (int i=0; i<size_; i++)
  {
    if (speed_(i) < doubleEpsilon) setState(i, ST_MASK);
  }
}

void travelTimeMarcher::initializeFrozen()
{
  distanceMarcher::initializeFrozen();
  for (int i=0; i<size_; i++)
  {
    if (stateAt(i)==ST_FROZEN)
    {
      // convert distance to time
      distance_[i]=fabs(distance_[i]/speed_(i));
    }
  }
}

double travelTimeMarcher::updatePointOrderTwo(int i)
{
    double res = updatePointOrderTwoMasked(i, 0u);
    if(res == std::numeric_limits<double>::infinity())
        throw std::runtime_error("Unreachable voxel");
    else
        return res;
}


// second order point update
// update the distance from the frozen points
const double aa         =  9.0/4.0;
const double oneThird   =  1.0/3.0;
double travelTimeMarcher::updatePointOrderTwoMasked(int i, unsigned avoidMask)
{
  double a,b,c;
  a=b=c=0;
  int naddr=0;
  for (int dim=0; dim<dim_; dim++)
  {
    if((avoidMask >> dim) & 1u) continue; //we should avoid this dimension
    double value1 = maxDouble;
    double value2 = maxDouble;
    for (int j=-1; j<2; j+=2) // each direction
    {
      naddr = _getN(i,dim,j,ST_MASK);
      if (naddr!=-1 && stateAt(naddr)==ST_FROZEN)
      {
        if (fabs(distance_[naddr])<fabs(value1))
        {
          value1 = distance_[naddr];
          int naddr2 = _getN(i,dim,j*2,ST_MASK);
          if (naddr2!=-1 &&
              stateAt(naddr2)==ST_FROZEN &&
              ((distance_[naddr2]<=value1 && value1 >=0) ||
               (distance_[naddr2]>=value1 && value1 <=0)))
          {
            value2=distance_[naddr2];
            if (phi_(naddr2) * phi_(naddr) < 0  || phi_(naddr2) * phi_(i) < 0)
              value2 *= -1;
          }
        }
      }
    }
    if (value2<maxDouble)
    {
      double tp = oneThird*(4*value1-value2);
      a+=idx2_[dim]*aa;
      b-=idx2_[dim]*2*aa*tp;
      c+=idx2_[dim]*aa*pow(tp,2);
    }
    else if (value1<maxDouble)
    {
      a+=idx2_[dim];
      b-=idx2_[dim]*2*value1;
      c+=idx2_[dim]*pow(value1,2);
    }
  }
  try {
    double res = solveQuadratic(i,a,b,c);
    return res;
  } catch(std::runtime_error& err) {
    //if the determinant is negative, we try to reach the voxel with one dimension less and take the minimum
    int avoided = 0;
    for (int d=0; d<dim_; d++) avoided += (avoidMask >> d) & 1u;
    if(avoided == dim_) return std::numeric_limits<double>::infinity(); //end of the recursion, use inf so that it is discarded selecting the minimum
    double sols[MaximumDimension];
    int nSols = 0;
    for (int ind=0; ind<dim_; ind++){
        //remove one dimension more than what we are already doing
        if((avoidMask >> ind) & 1u) continue; //dimension already avoided
        sols[nSols++] = updatePointOrderTwoMasked(i, avoidMask | (1u << ind));
    }
    if(nSols==0) return std::numeric_limits<double>::infinity();//All the derivates with different dimensionalities are 0
    double best = sols[0];
    for (int k=1; k<nSols; k++)
      if (sols[k] < best) best = sols[k];
    return best;
  }
}


double travelTimeMarcher::solveQuadratic(int i, const double &a,
                                         const double &b,
                                         double &c)
{
  c -= 1/pow(speed_(i),2);
  double r0=0;
  double det = pow(b,2)-4*a*c;
  if (det>=0)
  {
    r0 = (-b+sqrt(det))/2.0/a;
  }
  else
  {
    throw std::runtime_error("Negative discriminant in time marcher quadratic.");
  }
  return r0;
}
