#include "field_view.h"
#include "distance_marcher.h"
#include "math.h"

int main(void)
{
  int size = 1500;
  int dim  = 2;
  double dx[] = { 0.1, 0.1, 0.1 };
  int shape[3];
  shape[0]=size;
  shape[1]=size;
  shape[2]=size;

  int lsize =pow(size,dim);
  double *phi         = new double[lsize];
  double *distance    = new double[lsize];

  for (int i=0; i<lsize; i++)
  {
    phi[i]=1.0;
    distance[i]=0.0;
  }
  phi[0]=-1;

  DoubleField phiView(phi, dim, shape);
  distanceMarcher *fm = new distanceMarcher(
    phiView, DoubleField(), MaskField(), MaskField(),
    dx, distance, nullptr, dim, shape, false, 2, 0.0, 0);
  fm->march();

  delete fm;
  delete [] phi;
  delete [] distance;

  return 0;
}
