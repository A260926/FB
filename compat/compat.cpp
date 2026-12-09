#include "universe.h"
#include "gentools.h"
#include "geotools.h"
bool universe::isaxisymmetric = false;
std::vector<bool> gentools::inttobinary(int numbits, int num)
{
    std::vector<bool> output(numbits, false);
    int index = numbits-1;
    while (num > 0)
    {
        if (num%2 == 1) { output[index] = true; num--; }
        num = num/2; index--;
    }
    return output;
}
int gentools::binarytoint(std::vector<bool> num)
{
    int output = 0, pow2 = 1;
    for (int i = num.size()-1; i >= 0; i--) { if (num[i]) output += pow2; pow2 = pow2*2; }
    return output;
}
double geotools::getdistance(std::vector<double> a, std::vector<double> b)
{ return std::sqrt(std::pow(a[0]-b[0],2)+std::pow(a[1]-b[1],2)+std::pow(a[2]-b[2],2)); }
double geotools::getdistance(int p1, int p2, std::vector<double>& c)
{ return std::sqrt(std::pow(c[3*p1]-c[3*p2],2)+std::pow(c[3*p1+1]-c[3*p2+1],2)+std::pow(c[3*p1+2]-c[3*p2+2],2)); }
int gentools::counttrue(std::vector<bool>& tocount)
{
    int cnt = 0;
    for (int i = 0; i < tocount.size(); i++) if (tocount[i]) cnt++;
    return cnt;
}
