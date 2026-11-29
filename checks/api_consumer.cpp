#include "fixture.hpp"
#include "Render/Software/DistortionSoft.h"
int main(){
 fixture::Target t;t.triangle(0);
 t.r.beginDistortionCapture();
 auto capture=t.r.endDistortionCapture();
 if(!capture)return 21;
 auto out=SoftGL::resolveDistortion(*capture);
 if(out.width!=17||out.height!=13||out.pixels.size()!=221)return 22;
 auto c=out.pixels[6*17+8];
 if(std::abs(c.r-1.f)>1e-6f||std::abs(c.g)>1e-6f||std::abs(c.b)>1e-6f)return 23;
 std::cout<<"API_CONSUMER_OK opaque_capture\n";
}
