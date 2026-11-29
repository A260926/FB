#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
{
 cat <<'CPP'
#include <cassert>
#include <cmath>
#include <cstdio>
struct vec4 {float x,y,z,w; vec4():x(0),y(0),z(0),w(0){} explicit vec4(float a):x(a),y(a),z(a),w(a){} vec4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){} };
vec4 gl_FragData[1];
#define uniform
#define in
#define main translated_shader_main
CPP
 sed '/^#version /d; /^#line /d' .task-build/baseline.glsl
 cat <<'CPP'
#undef main
int main(){gain=0.5f; translated_shader_main();vec4 c=gl_FragData[0];assert(std::isfinite(c.x)&&std::fabs(c.x-0.75f)<1e-6f);assert(c.y==1.0f&&c.z==0.25f&&c.w==1.0f);std::printf("SHADER_VALUE_OK rgba=%.2f,%.2f,%.2f,%.2f\n",c.x,c.y,c.z,c.w);}
CPP
} > .task-build/baseline_exec.cpp
"${CXX:-c++}" -std=c++11 .task-build/baseline_exec.cpp -o .task-build/baseline_exec
.task-build/baseline_exec
