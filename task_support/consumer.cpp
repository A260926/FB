#include <iostream>
#include <stdexcept>
#include <utility>
#include <functional>
#include "ftxui/component/app.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/event.hpp"
using namespace ftxui;
void Require(bool v,const char* msg){if(!v)throw std::runtime_error(msg);}
Event MouseAt(int x,Mouse::Motion motion){Mouse m;m.button=Mouse::Left;m.motion=motion;m.x=x;m.y=1;return Event::Mouse("",m);}
struct Probe:ComponentBase {
 int mouse=0,keys=0;bool barrier=false,handled=true;CapturedMouse token;
 std::function<void(Event)> after;
 bool OnEvent(Event e)override{
  if(!e.is_mouse()){++keys;return barrier;}
  ++mouse;if(barrier)return e.mouse().x>=5;
  if(e.mouse().motion==Mouse::Pressed)token=CaptureMouse(e);
  if(after)after(e);
  return handled;
 }
};
int main(){
 auto app=App::FixedSize(20,5);auto root=std::make_shared<ComponentBase>();
 auto blocker=std::make_shared<Probe>();blocker->barrier=true;auto a=std::make_shared<Probe>();root->Add(blocker);root->Add(a);
 app.DispatchEvent(root,MouseAt(1,Mouse::Pressed));Require(bool(a->token),"owner obtained capture");
 app.DispatchEvent(root,MouseAt(7,Mouse::Moved));Require(a->mouse==2&&blocker->mouse==1,"exclusive owner route");
 a->handled=false;app.DispatchEvent(root,MouseAt(8,Mouse::Moved));Require(a->mouse==3&&blocker->mouse==1,"false never falls back");
 app.DispatchEvent(root,Event::Character('k'));Require(blocker->keys==1&&a->keys==0,"keyboard root path");
 a->Detach();{auto free=app.CaptureMouse();Require(bool(free),"detach revokes while token alive");}
 auto b=std::make_shared<Probe>();root->Add(b);app.DispatchEvent(root,MouseAt(1,Mouse::Pressed));Require(bool(b->token),"new capture");
 a->token.reset();Require(!app.CaptureMouse(),"old token does not unlock newer owner");
 app.DispatchEvent(root,MouseAt(7,Mouse::Moved));Require(b->mouse==2&&a->mouse==3,"new owner remains exclusive");b->token.reset();
 b->Detach();
 auto branch=std::make_shared<ComponentBase>();auto self=std::make_shared<Probe>();branch->Add(self);root->Add(branch);
 app.DispatchEvent(root,MouseAt(1,Mouse::Pressed));Require(bool(self->token),"self capture");
 auto next=std::make_shared<Probe>();root->Add(next);std::weak_ptr<Probe> weak=self;
 self->after=[&](Event event){
  if(event.mouse().motion!=Mouse::Moved)return;
  auto old=std::move(self->token);branch->Detach();self.reset();branch.reset();
  Require(!weak.expired(),"receiver alive during callback");
  app.DispatchEvent(root,MouseAt(1,Mouse::Pressed));Require(bool(next->token),"nested captures after detach");
  old.reset();Require(!app.CaptureMouse(),"old destructor preserves nested capture");
 };
 app.DispatchEvent(root,MouseAt(9,Mouse::Moved));Require(weak.expired(),"no owner strong-reference leak");
 next->token.reset();
 CapturedMouse late;{
  auto shorter=App::FixedSize(10,3);auto localroot=std::make_shared<ComponentBase>();auto local=std::make_shared<Probe>();localroot->Add(local);
  shorter.DispatchEvent(localroot,MouseAt(1,Mouse::Pressed));Require(bool(local->token),"late capture");late=std::move(local->token);
 }late.reset();
 std::cout<<"CONSUMER_OK owner route false keyboard detach generation lifetime\n";
}
