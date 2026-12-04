#include <cassert>
#include <cmath>
#include <cstdio>
struct vec4 {float x,y,z,w; vec4():x(0),y(0),z(0),w(0){} explicit vec4(float a):x(a),y(a),z(a),w(a){} vec4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){} };
vec4 gl_FragData[1];
#define uniform
#define in
#define main translated_shader_main
uniform float gain;
float shade( in float x ) {
    return ((x * x) + 0.5);
}
vec4 xlat_main(  ) {
    return vec4( shade( gain), (gain * 2.0), 0.25, 1.0);
}
void main() {
    vec4 xl_retval;
    xl_retval = xlat_main( );
    gl_FragData[0] = vec4(xl_retval);
}
#undef main
int main(){gain=0.5f; translated_shader_main();vec4 c=gl_FragData[0];assert(std::isfinite(c.x)&&std::fabs(c.x-0.75f)<1e-6f);assert(c.y==1.0f&&c.z==0.25f&&c.w==1.0f);std::printf("SHADER_VALUE_OK rgba=%.2f,%.2f,%.2f,%.2f\n",c.x,c.y,c.z,c.w);}
