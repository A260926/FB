#include "Hoa_Encoder.hpp"
#include "Hoa_Optim.hpp"
#include "Hoa_Wider.hpp"
#include "Hoa_Rotate.hpp"
#include <cstdio>
#include <stdexcept>
#include <vector>
static void require(bool ok) { if(!ok) throw std::runtime_error("production baseline mismatch"); }
int main() {
    double worst=0, checksum=0;
    for(size_t n=1;n<=5;++n) {
        hoa::Encoder<hoa::Hoa3d,double> enc(n);
        hoa::Optim<hoa::Hoa3d,double> opt(n);
        hoa::Wider<hoa::Hoa3d,double> wider(n);
        const size_t count=(n+1)*(n+1);
        std::vector<double> a(count),b(count),c(count);
        for(int k=0;k<21;++k) {
            const double x=0.03125*(k+1);
            enc.setCoordinates(1.0,0.173*k+0.11,-1.1+0.103*k);
            enc.process(&x,a.data());
            require(std::abs(a[0]-x)<1e-13);
            for(size_t l=0;l<=n;++l) {
                double sum=0;
                for(size_t i=l*l;i<(l+1)*(l+1);++i) sum+=a[i]*a[i];
                const double error=std::abs(sum-x*x);
                worst=std::max(worst,error); require(error<2e-12);
            }
            opt.setMode(hoa::Optim<hoa::Hoa3d,double>::Basic);
            opt.process(a.data(),b.data());
            wider.setWidening(1.0); wider.process(b.data(),c.data());
            for(size_t i=0;i<count;++i) { require(std::abs(c[i]-a[i])<1e-13); checksum+=c[i]*(i+1); }
            opt.setMode(hoa::Optim<hoa::Hoa3d,double>::MaxRe); opt.process(a.data(),b.data());
            for(size_t i=0;i<count;++i) {
                const size_t l=hoa::Harmonic<hoa::Hoa3d,double>::getDegree(i);
                const double expected=a[i]*std::cos(l*HOA_PI/(2*n+2));
                require(std::abs(b[i]-expected)<1e-13);
            }
        }
    }
    hoa::Encoder<hoa::Hoa2d,double> enc2(5);
    hoa::Rotate<hoa::Hoa2d,double> rot(5);
    std::vector<double> a(11),b(11),expected(11);
    double one=1;
    enc2.setAzimuth(0.37); enc2.process(&one,a.data()); rot.setYaw(0.41); rot.process(a.data(),b.data());
    enc2.setAzimuth(0.78); enc2.process(&one,expected.data());
    for(size_t i=0;i<11;++i) require(std::abs(b[i]-expected[i])<1e-12);
    require(std::abs(checksum)>1);
    std::printf("BASELINE_HOA_OK orders=5 directions=21 max_degree_error=%.3g checksum=%.12g\n",worst,checksum);
}
