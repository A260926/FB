#include <cassert>
#include <iostream>
#include <string>
#include <vector>
#include "ftxui/component/component.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/component_options.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/component/terminal_input_parser.hpp"
int main(){using namespace ftxui;std::vector<Event> events;TerminalInputParser parser([&](Event e){events.push_back(e);});std::string raw="\x1b[200~β\nC\x1b[201~";for(char c:raw)parser.Add(c);assert(events.size()==1);assert(events[0].is_paste());assert(events[0].paste()=="β\nC");std::string content="a";int cursor=1;InputOption opt;opt.content=&content;opt.cursor_position=&cursor;opt.history_limit=2;auto input=Input(opt);input->OnEvent(events[0]);assert(content=="aβ\nC");input->OnEvent(Event::CtrlZ);assert(content=="a");input->OnEvent(Event::CtrlY);assert(content=="aβ\nC");std::cout<<"PUBLIC_CONSUMER case_476ae0f1 OK\n";}
