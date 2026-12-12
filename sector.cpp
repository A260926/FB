#include <libInterpolate/Interpolators/_2D/LinearDelaunayTriangleInterpolator.hpp>
#include <cmath>
#include <iostream>
#include <vector>

int main()
{
    using Model = _2D::LinearDelaunayTriangleInterpolator<double>;
    std::vector<double> x,y,z;
    const double ox=0x1p42, oy=-0x1p43;
    for (int j=0;j<10;++j)
        for (int i=0;i<11;++i) {
            double dx=2.75*i, dy=2.375*j;
            x.push_back(ox+dx);
            y.push_back(oy+dy);
            z.push_back(0.125+0.35*dx+1.2*dy);
        }
    Model model;
    model.setData(x,y,z);
    double error=0;
    for (int j=0;j<19;++j)
        for (int i=0;i<20;++i) {
            double px=ox+i+0.5, py=oy+j+0.125;
            double value=0.125+0.35*(px-ox)+1.2*(py-oy);
            error=std::max(error,std::abs(model(px,py)-value));
        }
    std::cout<<"max regional error "<<error<<"\n";
}
