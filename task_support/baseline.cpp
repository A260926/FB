#include <iostream>
#include <stdexcept>
#include "ftxui/component/app.hpp"
#include "ftxui/component/component.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/dom/elements.hpp"
using namespace ftxui;
void Require(bool v,const char* s){if(!v)throw std::runtime_error(s);}
struct Probe:ComponentBase {int count=0;CapturedMouse token;bool OnEvent(Event e)override{++count;token=CaptureMouse(e);return true;}};
int main(){
 auto app=App::FixedSize(20,5);
 auto a=app.CaptureMouse();Require(bool(a),"first lock");Require(!app.CaptureMouse(),"exclusive");a.reset();Require(bool(app.CaptureMouse()),"unlock");
 auto root=std::make_shared<ComponentBase>();auto first=std::make_shared<Probe>();auto second=std::make_shared<Probe>();root->Add(first);root->Add(second);
 Event e=Event::Character('x');root->OnEvent(e);Require(first->count==1&&second->count==0,"child short circuit");
 first->Detach();root->OnEvent(e);Require(first->Parent()==nullptr&&second->count==1,"detach changes dispatch");
 Mouse m;m.button=Mouse::Left;m.motion=Mouse::Pressed;m.x=1;m.y=1;
 e=Event::Mouse("",m);
 // Without an App, the pre-existing component-local token remains usable.
 e.screen_=nullptr;root->OnEvent(e);Require(bool(second->token),"local token");
 auto screen=Screen::Create(Dimension::Fixed(8),Dimension::Fixed(2));Render(screen,text("ready"));Require(screen.at(0,0)=="r","real draw");
 std::cout<<"BASELINE_OK lock_exclusive=1 unlock=1 dispatch=1 detach=1 cells=ready\n";
}
