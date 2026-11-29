/* Fixed compile/runtime consumer, no traversal implementation. */
#include "fixture.h"
#include <type_traits>
struct ProbeFilter {
 FastBVH::FilterDecision decision;
 FastBVH::FilterDecision operator()(const FastBVH::Intersection<double,FixtureBox>&)const{return decision;}
};
int main(){
 using namespace FastBVH;
 std::vector<FixtureBox> p{{BBox<double>({-1,-1,-1},{1,1,1}),7}};
 auto b=DefaultBuilder<double>()(p,FixtureBounds{});Ray<double> r({0,0,5},{.001,.002,-2});
 using Q=DeferredTraverser<double,FixtureBox,FixtureIntersect,ProbeFilter>;
 static_assert(!std::is_copy_constructible<Q>::value,"query must not copy");
 static_assert(std::is_move_constructible<Q>::value,"query must move");
 Q accept(b,FixtureIntersect{},ProbeFilter{FilterDecision::Accept},r,0,10);
 DeferredStats initial=accept.stats();
 if(initial.node_tests || initial.primitive_tests || initial.filter_calls)return 15;
 uint64_t work=0;
 for(int i=0;i<32&&accept.status()==DeferredStatus::Running;++i){accept.advance(1);if(accept.last_work()>1)return 10;work+=accept.last_work();}
 Intersection<double,FixtureBox> h;
 if(accept.status()!=DeferredStatus::Hit||!accept.result(h)||!h.object||h.object->id!=7||h.t!=2)return 11;
 DeferredStats done=accept.stats();
 if(done.primitive_tests!=1 || done.filter_calls!=1 || done.node_tests+done.primitive_tests!=work)return 16;
 accept.advance(7);DeferredStats stable=accept.stats();
 if(accept.last_work()!=0 || stable.node_tests!=done.node_tests || stable.primitive_tests!=done.primitive_tests || stable.filter_calls!=done.filter_calls)return 17;
 Q defer(b,FixtureIntersect{},ProbeFilter{FilterDecision::Defer},r,0,10);
 for(int i=0;i<32&&defer.status()==DeferredStatus::Running;++i)defer.advance(1);
 if(defer.status()!=DeferredStatus::Waiting||defer.pending().size()!=1)return 12;
 DeferredStats waiting=defer.stats();
 if(waiting.primitive_tests!=1 || waiting.filter_calls!=1)return 18;
 auto ticket=defer.pending()[0].ticket;if(!ticket||!defer.resolve(ticket,false))return 13;
 for(int i=0;i<32&&(defer.status()==DeferredStatus::Running||defer.status()==DeferredStatus::Waiting);++i)defer.advance(1);
 if(defer.status()!=DeferredStatus::Miss||defer.result(h)||defer.resolve(ticket,true))return 14;
 DeferredStats settled=defer.stats();
 if(settled.node_tests!=waiting.node_tests || settled.primitive_tests!=waiting.primitive_tests || settled.filter_calls!=waiting.filter_calls)return 19;
 return 0;
}
