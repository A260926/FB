#pragma once
// Minimal host types for executing the generated baseline's GLSL subset.
#include <cmath>
#include <cstdint>
template<class T> struct V2 {T x{},y{};V2()=default;explicit V2(T v):x(v),y(v){} V2(T a,T b):x(a),y(b){} };
template<class T> struct V3 {T x{},y{},z{};V3()=default;explicit V3(T v):x(v),y(v),z(v){} V3(T a,T b,T c):x(a),y(b),z(c){} };
template<class T> struct V4 {T x{},y{},z{},w{};V4()=default;explicit V4(T v):x(v),y(v),z(v),w(v){} V4(T a,T b,T c,T d):x(a),y(b),z(c),w(d){} V4(V2<T>a,T c,T d):x(a.x),y(a.y),z(c),w(d){} };
using vec2=V2<float>;using vec3=V3<float>;using vec4=V4<float>;
using ivec2=V2<int>;using ivec3=V3<int>;using ivec4=V4<int>;
using uint=unsigned int;using uvec2=V2<uint>;using uvec3=V3<uint>;using uvec4=V4<uint>;
using bvec2=V2<bool>;using bvec3=V3<bool>;using bvec4=V4<bool>;
template<int N> struct HostMatrix {float v[N][N]{};float*operator[](int i){return v[i];}const float*operator[](int i)const{return v[i];}};
using mat3=HostMatrix<3>;using mat4=HostMatrix<4>;
