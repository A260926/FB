#pragma once
// Tiny client objects and finite input trees. No scheduler or reduction algorithm.
#include <rapidcheck/cooperative.h>
#include <stdexcept>
namespace fixture {
namespace co = rc::cooperative;
enum class Mode { split, atomic, independent, broken };
inline co::Plan pairPlan() { return {{101,0,1},{202,1,1}}; }
inline bool samePlan(const co::Plan &a, const co::Plan &b) {
  if (a.size()!=b.size()) return false;
  for (std::size_t i=0;i<a.size();++i)
    if (a[i].id!=b[i].id || a[i].lane!=b[i].lane || a[i].argument!=b[i].argument) return false;
  return true;
}
class Counter : public co::System {
  Mode mode;
  co::Plan plan;
  std::vector<std::size_t> position, phase;
  std::vector<int> saved;
  int value, expected;
  std::size_t laneCount;
public:
  explicit Counter(const co::Plan &p, Mode m)
    : mode(m), plan(p), position(4,0), phase(4,0), saved(4,0),
      value(0), expected(0), laneCount(2) {
    for (const auto &c:plan) {
      if (c.lane>=4) throw std::invalid_argument("lane");
      if (laneCount<c.lane+1) laneCount=c.lane+1;
      expected+=c.argument;
    }
  }
  std::size_t lanes() const override { return laneCount; }
  bool next(std::size_t lane, co::Action &out) override {
    std::size_t at=0;
    const co::Command *found=nullptr;
    for (const auto &c:plan) if(c.lane==lane && at++==position.at(lane)) {found=&c;break;}
    if(!found) return false;
    const auto command=*found;
    const auto part=phase.at(lane);
    out=co::Action();
    out.identity={lane,command.id,part};
    const std::uint64_t resource=mode==Mode::independent ? 10+lane : 1;
    if(mode==Mode::split && part==0) out.reads={resource};
    else {out.reads={resource};out.writes={resource};}
    out.execute=[this,lane,command,part]() {
      if(mode==Mode::broken) throw std::runtime_error("fixture runtime error");
      if(mode==Mode::split && part==0) {saved[lane]=value;phase[lane]=1;}
      else {
        if(mode==Mode::split) value=saved[lane]+command.argument;
        else if(mode==Mode::atomic) value+=command.argument;
        else saved[lane]+=command.argument;
        ++position[lane];phase[lane]=0;
      }
    };
    return true;
  }
  void finish() override {
    if(mode==Mode::independent) {
      int sum=0;for(int n:saved) sum+=n;RC_ASSERT(sum==expected);
    } else RC_ASSERT(value==expected);
  }
};
inline co::Factory factory(Mode m) {
  return [m](const co::Plan &p) {return std::unique_ptr<co::System>(new Counter(p,m));};
}
inline rc::Gen<co::Plan> constant(const co::Plan &p) {
  return rc::Gen<co::Plan>([p](const rc::Random &,int) {return rc::shrinkable::just(p);});
}
inline rc::Gen<co::Plan> shrinking() {
  auto child=rc::shrinkable::just(pairPlan());
  auto root=pairPlan();root.push_back({303,2,0});
  return rc::Gen<co::Plan>([root,child](const rc::Random &,int) {
    return rc::shrinkable::just<co::Plan>(co::Plan(root),rc::seq::just(child));
  });
}
}
