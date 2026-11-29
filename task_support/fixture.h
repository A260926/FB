#pragma once
#include <FastBVH.h>
struct FixtureBox { FastBVH::BBox<double> box; unsigned id; };
struct FixtureBounds { FastBVH::BBox<double> operator()(const FixtureBox&p)const{return p.box;} };
struct FixtureIntersect {
 unsigned *calls=nullptr;
 FastBVH::Intersection<double,FixtureBox> operator()(const FixtureBox&p,const FastBVH::Ray<double>&r)const {
  if(calls)++*calls;
  FastBVH::Intersection<double,FixtureBox> h;double a,b;
  if(p.box.intersect(r,&a,&b)&&a>=0){h.t=a;h.object=&p;h.normal={0,0,1};h.uv[0]=.25;h.uv[1]=.75;}
  return h;
 }
};
