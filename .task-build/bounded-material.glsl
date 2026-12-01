#version 120
uniform float gain;
#line 3
uniform vec2 scale;
#line 15
#line 15
// --- bounded-recursion runtime ---
int xlat_br_depth = 0;
bool xlat_br_overflow = false;
float xlat_br_rvf = 0.0;
int xlat_br_rvi = 0;
bool xlat_br_rvb = false;
vec2 xlat_br_rvv2 = vec2(0.0);
vec3 xlat_br_rvv3 = vec3(0.0);
vec4 xlat_br_rvv4 = vec4(0.0);
bvec2 xlat_br_rvbv2 = bvec2(false);
bvec3 xlat_br_rvbv3 = bvec3(false);
bvec4 xlat_br_rvbv4 = bvec4(false);
vec4 xlat_br_ret(vec4 c) { if (xlat_br_overflow) return vec4(1.0, 0.0, 1.0, 1.0); return c; }
struct xlat_br_fr_c0 {
    int pc;
    int fn;
    float f0_r0;
    vec2 f0_r1;
    float f0_r2;
    float f0_r3;
    int f0_r4;
    int f0_r5;
    int f0_r6;
    bool f0_r7;
    float f0_r9;
    float f0_r10;
    float f0_r11;
    float f0_r12;
    float f0_r13;
    float f0_r14;
    int f0_r15;
    int f0_r16;
    float f0_r17;
    bool f0_r18;
    float f0_r19;
    float f0_r20;
    float f0_r21;
    float f0_r22;
    float f0_r23;
    vec2 f0_r24;
    float f0_r25;
    float f0_r26;
};
xlat_br_fr_c0 xlat_br_make_c0();
xlat_br_fr_c0 xlat_br_stack_c0[9];
int xlat_br_sp_c0 = 0;
int xlat_br_pc_c0[9];
float xlat_br_f0_ripple(in float p0, in vec2 p1);
void xlat_br_step_c0();
xlat_br_fr_c0 xlat_br_make_c0() {
    xlat_br_fr_c0 f;
    f.pc = -1;
    f.fn = 0;
    f.f0_r0 = 0.0;
    f.f0_r1 = vec2(0.0, 0.0);
    f.f0_r2 = 0.0;
    f.f0_r3 = 0.0;
    f.f0_r4 = 0;
    f.f0_r5 = 0;
    f.f0_r6 = 0;
    f.f0_r7 = false;
    f.f0_r9 = 0.0;
    f.f0_r10 = 0.0;
    f.f0_r11 = 0.0;
    f.f0_r12 = 0.0;
    f.f0_r13 = 0.0;
    f.f0_r14 = 0.0;
    f.f0_r15 = 0;
    f.f0_r16 = 0;
    f.f0_r17 = 0.0;
    f.f0_r18 = false;
    f.f0_r19 = 0.0;
    f.f0_r20 = 0.0;
    f.f0_r21 = 0.0;
    f.f0_r22 = 0.0;
    f.f0_r23 = 0.0;
    f.f0_r24 = vec2(0.0, 0.0);
    f.f0_r25 = 0.0;
    f.f0_r26 = 0.0;
    return f;
}
float xlat_br_f0_ripple(in float p0, in vec2 p1) {
    if (xlat_br_depth == 0) { xlat_br_overflow = false; }
    if (xlat_br_overflow) return 0.0;
    xlat_br_sp_c0 = 0;
    xlat_br_stack_c0[0] = xlat_br_make_c0();
    xlat_br_stack_c0[0].f0_r0 = p0;
    xlat_br_stack_c0[0].f0_r1 = p1;
    if (xlat_br_depth >= 8) { xlat_br_overflow = true; return 0.0; }
    xlat_br_depth = xlat_br_depth + 1;
    xlat_br_stack_c0[0].pc = 0;
    xlat_br_step_c0();
    return xlat_br_rvf;
}
void xlat_br_step_c0() {
    while (true) {
        if (xlat_br_overflow) return;
        xlat_br_fr_c0 f = xlat_br_stack_c0[xlat_br_sp_c0];
        if (f.pc == 0) {
            f.f0_r2 = 0.0;
            f.pc = 1;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 1) {
            f.f0_r3 = 0.0;
            f.pc = 2;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 2) {
            f.f0_r2 = f.f0_r3;
            f.pc = 3;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 3) {
            f.f0_r4 = 0;
            f.pc = 4;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 4) {
            f.f0_r5 = 0;
            f.pc = 5;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 5) {
            f.f0_r4 = f.f0_r5;
            f.pc = 6;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 6) {
            f.f0_r6 = 3;
            f.pc = 7;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 7) {
            f.f0_r7 = (f.f0_r4 < f.f0_r6);
            f.pc = 8;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 8) {
            if (!f.f0_r7) f.pc = 20;
            else f.pc = 9;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 9) {
            f.f0_r9 = dot(f.f0_r1, scale);
            f.pc = 10;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 10) {
            f.f0_r10 = float(f.f0_r4);
            f.pc = 11;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 11) {
            f.f0_r11 = 1.0;
            f.pc = 12;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 12) {
            f.f0_r12 = (f.f0_r10 + f.f0_r11);
            f.pc = 13;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 13) {
            f.f0_r13 = (f.f0_r9 * f.f0_r12);
            f.pc = 14;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 14) {
            f.f0_r14 = (f.f0_r2 + f.f0_r13);
            f.pc = 15;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 15) {
            f.f0_r2 = f.f0_r14;
            f.pc = 16;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 16) {
            f.f0_r15 = 1;
            f.pc = 17;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 17) {
            f.f0_r16 = (f.f0_r4 + f.f0_r15);
            f.pc = 18;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 18) {
            f.f0_r4 = f.f0_r16;
            f.pc = 19;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 19) {
            f.pc = 6;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 20) {
            f.f0_r17 = 0.0;
            f.pc = 21;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 21) {
            f.f0_r18 = (f.f0_r0 <= f.f0_r17);
            f.pc = 22;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 22) {
            if (!f.f0_r18) f.pc = 24;
            else f.pc = 23;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 23) {
            xlat_br_rvf = f.f0_r2;
            xlat_br_sp_c0 = xlat_br_sp_c0 - 1;
            xlat_br_depth = xlat_br_depth - 1;
            if (xlat_br_sp_c0 < 0) return;
        }
        else if (f.pc == 24) {
            f.f0_r19 = 0.5;
            f.pc = 25;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 25) {
            f.f0_r20 = (f.f0_r19 * f.f0_r2);
            f.pc = 26;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 26) {
            f.f0_r21 = 1.0;
            f.pc = 27;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 27) {
            f.f0_r22 = (f.f0_r0 - f.f0_r21);
            f.pc = 28;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 28) {
            f.f0_r23 = 0.5;
            f.pc = 29;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 29) {
            f.f0_r24 = (f.f0_r1 + vec2(f.f0_r23));
            f.pc = 30;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 30) {
            if (xlat_br_depth >= 8) { xlat_br_overflow = true; return; }
            f.pc = 31;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
            xlat_br_depth = xlat_br_depth + 1;
            xlat_br_sp_c0 = xlat_br_sp_c0 + 1;
            xlat_br_stack_c0[xlat_br_sp_c0] = xlat_br_make_c0();
            xlat_br_stack_c0[xlat_br_sp_c0].f0_r0 = f.f0_r22;
            xlat_br_stack_c0[xlat_br_sp_c0].f0_r1 = f.f0_r24;
            xlat_br_stack_c0[xlat_br_sp_c0].pc = 0;
        }
        else if (f.pc == 31) {
            f.f0_r25 = xlat_br_rvf;
            f.pc = 32;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 32) {
            f.f0_r26 = (f.f0_r20 + f.f0_r25);
            f.pc = 33;
            xlat_br_stack_c0[xlat_br_sp_c0] = f;
        }
        else if (f.pc == 33) {
            xlat_br_rvf = f.f0_r26;
            xlat_br_sp_c0 = xlat_br_sp_c0 - 1;
            xlat_br_depth = xlat_br_depth - 1;
            if (xlat_br_sp_c0 < 0) return;
        }
        else { return; }
    }
}
#line 4
float ripple( in float level, in vec2 p ) {
    return xlat_br_f0_ripple(level, p);
}
#line 15
vec4 xlat_br_orig_entry(  ) {
    vec2 p = vec2( gain, (1.0 - gain));
    float v = ripple( 3.0, p);
    #line 19
    return vec4( v, p.x, p.y, 1.0);
}
#line 15
vec4 xlat_main(  ) {
    xlat_br_depth = 0;
    xlat_br_overflow = false;
    return xlat_br_ret(xlat_br_orig_entry());}
void main() {
    vec4 xl_retval;
    xl_retval = xlat_main( );
    gl_FragData[0] = vec4(xl_retval);
}
