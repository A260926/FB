#include <iostream>
#include <stdexcept>
#include "ftxui/component/component.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/dom/elements.hpp"
#include "ftxui/screen/screen.hpp"
using namespace ftxui;
static int checks=0;
static void check(bool v) { ++checks; if(!v) throw std::runtime_error("baseline assertion"); }
int main() {
  Box ba,bb,bc;
  auto a=Button("A",[]{}); auto b=Button("B",[]{}); auto c=Button("C",[]{});
  auto serial=Container::Vertical({b,a,c});
  auto view=Renderer(serial,[&]{return vbox({a->Render()|reflect(ba),b->Render()|reflect(bb),c->Render()|reflect(bc)});});
  b->TakeFocus();
  auto screen=Screen::Create(Dimension::Fixed(20),Dimension::Fixed(9));
  Render(screen,view->Render());
  check(b->Focused());check(ba.y_min<bb.y_min);check(bb.y_min<bc.y_min);
  const int from=bb.y_min;
  check(view->OnEvent(Event::ArrowDown));check(a->Focused());
  std::cout<<"INDEX_NAV from_y="<<from<<" to_y="<<ba.y_min<<" focused_A="<<a->Focused()<<"\n";
  int consumed=0;
  auto guarded=CatchEvent(b,[&](Event e){if(e==Event::ArrowDown){++consumed;return true;}return false;});
  auto inner=Container::Vertical({guarded,a});auto root=Container::Horizontal({inner,c});
  b->TakeFocus();check(root->ActiveChild()==inner);check(inner->ActiveChild()==guarded);
  check(root->OnEvent(Event::ArrowDown));check(b->Focused());check(consumed==1);
  c->TakeFocus();check(c->Focused());check(root->ActiveChild()==c);
  Box visible,clipped;
  auto tiny=Screen::Create(Dimension::Fixed(8),Dimension::Fixed(1));
  Render(tiny,vbox({text("one")|reflect(visible),text("two")|reflect(clipped)})|yframe);
  check(!visible.IsEmpty());check(clipped.IsEmpty());
  std::cout<<"CLIP visible="<<!visible.IsEmpty()<<" excluded="<<clipped.IsEmpty()<<"\n";
  std::cout<<"FOCUS_CHAIN depth=2 consumed="<<consumed<<" checks="<<checks<<"\n";
  return 0;
}
