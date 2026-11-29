#include <rapidcheck.h>
#include <rapidcheck/state.h>
#include <cassert>
#include <iostream>
#include "detail/Testing.h"
struct Inc : rc::state::Command<int,int> {
  void apply(int &n) const override {++n;}
  void run(const int &,int &n) const override {++n;}
};
struct Listener : rc::detail::TestListener {
  size_t accepted=0,tried=0;
  void onTestCaseFinished(const rc::detail::CaseDescription &) override {}
  void onShrinkTried(const rc::detail::CaseDescription &,bool a) override {++tried;if(a)++accepted;}
  void onTestFinished(const rc::detail::TestMetadata &,const rc::detail::TestResult &) override {}
};
int main() {
  auto g=rc::state::gen::commands(0,rc::state::gen::execOneOfWithArgs<Inc>());
  auto tree=g(rc::Random(4242),12); auto commands=tree.value(); int sut=0;
  rc::state::runAll(commands,0,sut);
  assert(sut==static_cast<int>(commands.size()));assert(!commands.empty());
  assert(rc::state::isValidSequence(commands,0));
  auto children=tree.shrinks();size_t checked=0;
  while(auto c=children.next()) {assert(rc::state::isValidSequence(c->value(),0));++checked;}
  assert(checked>0);
  std::cout<<"SERIAL commands="<<commands.size()<<" value="<<sut<<" valid_shrinks="<<checked<<"\n";
  auto property=rc::detail::toProperty([] {
    const int n=*rc::gen::inRange(0,100); RC_ASSERT(n<3);
  });
  rc::detail::TestParams params;params.seed=12345;params.maxSuccess=100;params.maxSize=100;
  Listener listener;rc::detail::TestMetadata metadata;
  auto result=rc::detail::testProperty(property,metadata,params,listener);
  assert(result.is<rc::detail::FailureResult>());
  const auto &failure=result.get<rc::detail::FailureResult>();
  assert(!failure.counterExample.empty());assert(failure.counterExample.front().second=="3");
  assert(listener.accepted>0);assert(listener.tried>=listener.accepted);
  auto replay=rc::detail::reproduceProperty(property,failure.reproduce);
  assert(replay.is<rc::detail::FailureResult>());
  assert(replay.get<rc::detail::FailureResult>().counterExample==failure.counterExample);
  std::cout<<"SHRINK final=3 accepted="<<listener.accepted<<" replay=3\n";
}
