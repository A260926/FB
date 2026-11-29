#include "cooperative_fixture.h"
#include <iostream>
#define REQUIRE(expr) do { if (!(expr)) { \
  std::cerr<<"CONTRACT_FAIL line="<<__LINE__<<" "<<#expr<<"\n";return 1;} } while(0)
int main() {
  namespace co=rc::cooperative;
  const co::Limits generous={64,1000000};
  const rc::Random random(91234);
  auto pair=fixture::pairPlan();
  auto lost=co::check(fixture::constant(pair),random,7,fixture::factory(fixture::Mode::split),generous);
  REQUIRE(lost.status==co::Status::failure);
  REQUIRE(fixture::samePlan(lost.witness.plan,pair));
  REQUIRE(lost.witness.random==random && lost.witness.size==7);
  REQUIRE(lost.witness.shrinkPath.empty());
  REQUIRE(lost.witness.schedule.size()==4 && lost.witness.failurePosition==4);
  REQUIRE(lost.actions>0 && lost.actions<=generous.maxActions);
  auto replay=co::replay(fixture::factory(fixture::Mode::split),lost.witness,generous);
  REQUIRE(replay.status==co::ReplayStatus::matched && replay.actions==4);
  auto tampered=lost.witness;tampered.schedule[0].command=99999;
  REQUIRE(co::replay(fixture::factory(fixture::Mode::split),tampered,generous).status==co::ReplayStatus::mismatch);
  tampered=lost.witness;tampered.schedule.pop_back();
  REQUIRE(co::replay(fixture::factory(fixture::Mode::split),tampered,generous).status==co::ReplayStatus::mismatch);
  tampered=lost.witness;tampered.schedule.push_back(lost.witness.schedule[0]);
  REQUIRE(co::replay(fixture::factory(fixture::Mode::split),tampered,generous).status==co::ReplayStatus::mismatch);
  tampered=lost.witness;tampered.failurePosition=0;
  REQUIRE(co::replay(fixture::factory(fixture::Mode::split),tampered,generous).status==co::ReplayStatus::mismatch);
  REQUIRE(co::replay(fixture::factory(fixture::Mode::atomic),lost.witness,generous).status==co::ReplayStatus::mismatch);
  std::cout<<"FIXED lost_update_and_replay COMPLETE\n";
  auto atomic=co::check(fixture::constant(pair),random,7,fixture::factory(fixture::Mode::atomic),generous);
  REQUIRE(atomic.status==co::Status::pass && atomic.completedExecutions==2 && atomic.actions>=4);
  auto independent=co::check(fixture::constant(pair),random,7,fixture::factory(fixture::Mode::independent),generous);
  REQUIRE(independent.status==co::Status::pass && independent.completedExecutions==1 && independent.actions>=2);
  auto zero=co::check(fixture::constant(pair),random,7,fixture::factory(fixture::Mode::split),{64,0});
  REQUIRE(zero.status==co::Status::incomplete && zero.actions==0);
  auto prefix=co::check(fixture::constant(pair),random,7,fixture::factory(fixture::Mode::split),{1,100});
  REQUIRE(prefix.status==co::Status::incomplete && !prefix.witness.schedule.empty());
  auto limited=co::replay(fixture::factory(fixture::Mode::split),lost.witness,{64,1});
  REQUIRE(limited.status==co::ReplayStatus::incomplete && limited.actions==1);
  auto error=co::check(fixture::constant(pair),random,7,fixture::factory(fixture::Mode::broken),generous);
  REQUIRE(error.status==co::Status::error);
  std::cout<<"FIXED normal_reduction_budget_error COMPLETE\n";
  auto shrunk=co::check(fixture::shrinking(),random,7,fixture::factory(fixture::Mode::split),generous);
  REQUIRE(shrunk.status==co::Status::failure && fixture::samePlan(shrunk.witness.plan,pair));
  REQUIRE(shrunk.witness.shrinkPath==std::vector<std::size_t>{0});
  REQUIRE(co::replay(fixture::factory(fixture::Mode::split),shrunk.witness,generous).status==co::ReplayStatus::matched);
  std::cout<<"FIXED native_shrink COMPLETE\nFIXED_CONSUMER_COMPLETE\n";
}
