#version 120
uniform float uScale;
#line 3
// Bounded recursive lowering: frame stacks and iterative dispatchers.
int br_depth;
bool br_overflow;
float br_fmod(float x, float y) {
    float d = x / y;
    float f = fract(abs(d)) * y;
    return d >= 0.0 ? f : -f;
}
float br_log10(float x) { return log(x) / 2.302585092994046; }
vec2 br_rc0_fn0(vec2 pa0, int pa1);
struct brFr0 {
    int _pc;
    float _rvf;
    vec2 _rv2;
    vec3 _rv3;
    vec4 _rv4;
    int _rvi;
    bool _rvb;
    vec2 _p0_0;
    int _p0_1;
    bool _t0;
    int _t1;
    int _t2;
    vec2 _l0_0;
    vec2 _t3;
    vec2 _t4;
    vec2 _t5;
    float _t6;
    float _t7;
    float _t8;
    int _l0_1;
    bool _t9;
    int _t10;
    int _t11;
    vec2 _t12;
    vec2 _t13;
    float _t14;
    float _t15;
    float _t16;
    int _t17;
    float _t18;
    int _t19;
    int _t20;
    vec2 _l0_2;
    vec2 _t21;
    int _t22;
    int _t23;
    int _t24;
    vec2 _t25;
    vec2 _t26;
    vec2 _t27;
    float _t28;
};
brFr0 brStk0[8];
int brSp0;
void br_rc0_run() {
    while (true) {
        if (br_overflow) { return; }
        if (brStk0[brSp0-1]._pc == 0) {
    brStk0[brSp0-1]._t1 = brStk0[brSp0-1]._p0_1;
    brStk0[brSp0-1]._t2 = 0;
    brStk0[brSp0-1]._t0 = (brStk0[brSp0-1]._t1 <= brStk0[brSp0-1]._t2);
    if (brStk0[brSp0-1]._t0) { brStk0[brSp0-1]._pc = 1; } else { brStk0[brSp0-1]._pc = 2; }
    continue;
            continue;
        }
        else if (brStk0[brSp0-1]._pc == 1) {
    brStk0[brSp0-1]._rv2 = brStk0[brSp0-1]._p0_0;
    if (brSp0 <= 1) {
        brSp0 = 0;
        br_depth = br_depth - 1;
        return;
    }
    brSp0 = brSp0 - 1;
    br_depth = br_depth - 1;
    continue;
    brStk0[brSp0-1]._pc = 2;
    continue;
            continue;
        }
        else if (brStk0[brSp0-1]._pc == 2) {
    brStk0[brSp0-1]._t5 = brStk0[brSp0-1]._p0_0;
    brStk0[brSp0-1]._t6 = 1.65;
    brStk0[brSp0-1]._t3 = (brStk0[brSp0-1]._t5 * brStk0[brSp0-1]._t6);
    brStk0[brSp0-1]._t7 = 0.13;
    brStk0[brSp0-1]._t8 = 0.07;
    brStk0[brSp0-1]._t4 = vec2(brStk0[brSp0-1]._t7, brStk0[brSp0-1]._t8);
    brStk0[brSp0-1]._l0_0 = (brStk0[brSp0-1]._t3 + brStk0[brSp0-1]._t4);
    brStk0[brSp0-1]._l0_1 = 0;
    brStk0[brSp0-1]._pc = 3;
    continue;
            continue;
        }
        else if (brStk0[brSp0-1]._pc == 3) {
    brStk0[brSp0-1]._t10 = brStk0[brSp0-1]._l0_1;
    brStk0[brSp0-1]._t11 = 3;
    brStk0[brSp0-1]._t9 = (brStk0[brSp0-1]._t10 < brStk0[brSp0-1]._t11);
    if (brStk0[brSp0-1]._t9) { brStk0[brSp0-1]._pc = 4; } else { brStk0[brSp0-1]._pc = 6; }
    continue;
            continue;
        }
        else if (brStk0[brSp0-1]._pc == 4) {
    brStk0[brSp0-1]._t12 = brStk0[brSp0-1]._l0_0;
    brStk0[brSp0-1]._t17 = brStk0[brSp0-1]._l0_1;
    brStk0[brSp0-1]._t15 = float(brStk0[brSp0-1]._t17);
    brStk0[brSp0-1]._t16 = 0.03;
    brStk0[brSp0-1]._t14 = (brStk0[brSp0-1]._t15 * brStk0[brSp0-1]._t16);
    brStk0[brSp0-1]._t18 = 0.017;
    brStk0[brSp0-1]._t13 = vec2(brStk0[brSp0-1]._t14, brStk0[brSp0-1]._t18);
    brStk0[brSp0-1]._l0_0 = (brStk0[brSp0-1]._t12 + brStk0[brSp0-1]._t13);
    brStk0[brSp0-1]._pc = 5;
    continue;
            continue;
        }
        else if (brStk0[brSp0-1]._pc == 5) {
    brStk0[brSp0-1]._t19 = brStk0[brSp0-1]._l0_1;
    brStk0[brSp0-1]._t20 = 1;
    brStk0[brSp0-1]._l0_1 = (brStk0[brSp0-1]._t19 + brStk0[brSp0-1]._t20);
    brStk0[brSp0-1]._pc = 3;
    continue;
            continue;
        }
        else if (brStk0[brSp0-1]._pc == 6) {
    brStk0[brSp0-1]._t21 = brStk0[brSp0-1]._l0_0;
    brStk0[brSp0-1]._t23 = brStk0[brSp0-1]._p0_1;
    brStk0[brSp0-1]._t24 = 1;
    brStk0[brSp0-1]._t22 = (brStk0[brSp0-1]._t23 - brStk0[brSp0-1]._t24);
    if (br_overflow) { return; }
    if (br_depth >= 8) { br_overflow = true; }
    else {
        brStk0[brSp0-1]._pc = 7;
        brStk0[brSp0]._pc = 0;
        brStk0[brSp0]._p0_0 = brStk0[brSp0-1]._t21;
        brStk0[brSp0]._p0_1 = brStk0[brSp0-1]._t22;
        brSp0 = brSp0 + 1;
        br_depth = br_depth + 1;
    }
    if (br_overflow) { return; }
    continue;
            continue;
        }
        else if (brStk0[brSp0-1]._pc == 7) {
    brStk0[brSp0-1]._l0_2 = brStk0[brSp0]._rv2;
    brStk0[brSp0-1]._t27 = brStk0[brSp0-1]._l0_2;
    brStk0[brSp0-1]._t28 = uScale;
    brStk0[brSp0-1]._t25 = (brStk0[brSp0-1]._t27 * brStk0[brSp0-1]._t28);
    brStk0[brSp0-1]._t26 = brStk0[brSp0-1]._p0_0;
    brStk0[brSp0-1]._rv2 = (brStk0[brSp0-1]._t25 + brStk0[brSp0-1]._t26);
    if (brSp0 <= 1) {
        brSp0 = 0;
        br_depth = br_depth - 1;
        return;
    }
    brSp0 = brSp0 - 1;
    br_depth = br_depth - 1;
    continue;
    if (brSp0 <= 1) {
        brSp0 = 0;
        br_depth = br_depth - 1;
        return;
    }
    brSp0 = brSp0 - 1;
    br_depth = br_depth - 1;
    continue;
            continue;
        }
    }
}
void br_reset_fragment() {
    br_depth = 0;
    br_overflow = false;
    brSp0 = 0;
}
#line 1
vec2 br_rc0_fn0( vec2 pa0, int pa1 ) {
    if (br_overflow) { return vec2(0.0); }
    if (br_depth >= 8) { br_overflow = true; }
    if (br_overflow) { return vec2(0.0); }
    brStk0[0]._pc = 0;
    brStk0[0]._p0_0 = pa0;
    brStk0[0]._p0_1 = pa1;
    brSp0 = 1;
    br_depth = br_depth + 1;
    br_rc0_run();
    return brStk0[0]._rv2;
}
#line 19
vec4 xlat_main(  ) {
    #line 21
    vec2 p = vec2( 0.5, 0.5);
    vec2 c = br_rc0_fn0( p, 5);
    float r = clamp( c.x, 0.0, 1.0);
    float g = clamp( c.y, 0.0, 1.0);
    #line 25
    float b = (0.35 + (0.25 * c.x));
    return vec4( r, g, b, 1.0);
}
void main() {
    vec4 xl_retval;
    br_reset_fragment();
    xl_retval = xlat_main( );
    if (br_overflow) { gl_FragData[0] = vec4(1.0, 0.0, 1.0, 1.0); return; }
    gl_FragData[0] = vec4(xl_retval);
}
