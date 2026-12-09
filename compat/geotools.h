#ifndef GEOTOOLS_H
#define GEOTOOLS_H
#include <vector>
#include <cmath>
#include <string>
#include "densemat.h"
// element::write() needs the paraview/gmsh writers, which are not part of this subset.
class iodata
{
    public:
        iodata(int, int, bool, std::vector<double>) {}
        void addcoordinates(int, densemat, densemat, densemat) {}
        void adddata(int, std::vector<densemat>) {}
};
namespace iointerface
{
    inline void writetofile(std::string, iodata) { throw std::runtime_error("file output not available in this build"); }
}
namespace geotools
{
    double getdistance(std::vector<double> pt1coords, std::vector<double> pt2coords);
    double getdistance(int pt1, int pt2, std::vector<double>& coords);
}
#endif
