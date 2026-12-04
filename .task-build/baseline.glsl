#version 120
uniform float gain;
#line 1
float shade( in float x ) {
    return ((x * x) + 0.5);
}
#line 1
vec4 xlat_main(  ) {
    return vec4( shade( gain), (gain * 2.0), 0.25, 1.0);
}
void main() {
    vec4 xl_retval;
    xl_retval = xlat_main( );
    gl_FragData[0] = vec4(xl_retval);
}
