#include "replxx.hxx"
#include "history.hxx"
#include "conversion.hxx"
#include <cassert>
#include <sstream>
#include <iostream>
static unsigned checks=0;
#define REQUIRE(x) do { ++checks; assert(x); } while(0)
int main(){
 using namespace replxx;
 UnicodeString u("A中😀B");REQUIRE(u.length()==4);u.insert(2,U'X');REQUIRE(u.length()==5);Utf8String out;out.assign(u);REQUIRE(std::string(out.get())=="A中X😀B");
 History h;h.add(UnicodeString("echo old"),"2025-01-01 01:01:01.001");h.add(UnicodeString("draft"),"2025-01-01 01:01:02.001");h.jump(false,false);REQUIRE(h.current()==UnicodeString("draft"));REQUIRE(h.move(true));REQUIRE(h.current()==UnicodeString("echo old"));h.set_current_scratch(UnicodeString("echo edited"));REQUIRE(h.move(false));REQUIRE(h.current()==UnicodeString("draft"));REQUIRE(h.move(true));REQUIRE(h.current()==UnicodeString("echo edited"));
 h.reset_scratches();REQUIRE(h.current()==UnicodeString("echo old"));std::ostringstream saved;h.save(saved);REQUIRE(saved.str().find("echo old")!=std::string::npos);REQUIRE(saved.str().find("echo edited")==std::string::npos);
 Replxx rx;rx.set_state(Replxx::State("中ab",2));auto state=rx.get_state();REQUIRE(std::string(state.text())=="中ab");REQUIRE(state.cursor_position()==2);rx.invoke(Replxx::ACTION::MOVE_CURSOR_LEFT,0);REQUIRE(rx.get_state().cursor_position()==1);
 std::cout<<"BASELINE unicode_length=5 scratch_roundtrips=2 persisted_original=1 cursor=1 checks="<<checks<<"\n";
}
