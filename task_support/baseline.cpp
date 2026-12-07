#include <cassert>
#include <iostream>
#include <string>
#include "ftxui/component/component.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/component_options.hpp"
#include "ftxui/component/event.hpp"
int main(){using namespace ftxui;std::string content="abc";int cursor=3;InputOption option;option.content=&content;option.cursor_position=&cursor;auto input=Input(option);assert(input->OnEvent(Event::Character("d")));assert(content=="abcd"&&cursor==4);assert(input->OnEvent(Event::Backspace));assert(content=="abc"&&cursor==3);std::cout<<"BASELINE case_476ae0f1 OK\n";}
