#include <cassert>
#include <cmath>
#include <cstdio>
#define main upstream_fit_main
#include "../fit/fitLTC.cpp"
#undef main
int main() {
    BrdfGGX brdf;
    float pdf=0;
    float value=brdf.eval(vec3(0,0,1),vec3(0,0,1),0.5f,pdf);
    assert(std::fabs(value-1.0f/3.14159f)<2e-6f);
    assert(std::fabs(pdf-value)<2e-6f);
    LTC ltc;
    assert(std::fabs(ltc.eval(vec3(0,0,1))-1.0f/3.14159f)<2e-6f);
    vec3 V(0,0,1),average;
    computeAvgTerms(brdf,V,0.5f,ltc.magnitude,ltc.fresnel,average);
    assert(ltc.magnitude>0.5f && ltc.magnitude<0.9f);
    assert(ltc.fresnel>=0 && ltc.fresnel<ltc.magnitude);
    assert(std::fabs(average.y)<1e-6f && average.z>0.999f);
    float before=computeError(ltc,brdf,V,0.5f);
    fit(ltc,brdf,V,0.5f,0.05f,true);
    float after=computeError(ltc,brdf,V,0.5f);
    assert(std::isfinite(after) && after<before && ltc.detM>0);
    assert(std::fabs(ltc.m11-ltc.m22)<1e-6f);
    for(int i=0;i<128;i++) {
        vec3 L=ltc.sample((i+0.5f)/128, std::fmod(i*0.61803398875f+0.1f,1.0f));
        assert(std::fabs(length(L)-1)<2e-6f);
        assert(std::isfinite(ltc.eval(L)) && ltc.eval(L)>=0);
    }
    mat3 matrices[1]={ltc.M}; vec2 amplitudes[1]={vec2(ltc.magnitude,ltc.fresnel)};
    float sphere[1]={0.5f}; vec4 packed1[1],packed2[1];
    packTab(packed1,packed2,matrices,amplitudes,sphere,1);
    assert(std::fabs(packed1[0].x-1)<2e-5f);
    assert(std::fabs(packed1[0].y)<1e-6f && std::fabs(packed1[0].z)<1e-6f);
    assert(std::fabs(packed2[0].x-ltc.magnitude)<1e-6f);
    std::printf("BASELINE_GGX value=%.9g pdf=%.9g\n",value,pdf);
    std::printf("BASELINE_FIT magnitude=%.9g before=%.9g after=%.9g det=%.9g\n",ltc.magnitude,before,after,ltc.detM);
    std::printf("BASELINE_PACK x=%.9g y=%.9g z=%.9g w=%.9g\n",packed1[0].x,packed1[0].y,packed1[0].z,packed1[0].w);
    std::puts("BASELINE_COMPLETE production_GGX_fit_pack");
}
