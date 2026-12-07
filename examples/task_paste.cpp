// Standalone demo for bracketed paste + bounded undo/redo in Input.
//
// No real terminal is required: a bracketed-paste frame is replayed byte by
// byte through TerminalInputParser, the resulting Event::Paste is fed to an
// Input with history_limit > 0, and the paste is undone and redone.
//
// Build (see task_support/run.sh):
//   c++ -std=c++20 -Iinclude -Isrc -I. examples/task_paste.cpp \
//       .task-build/libftxui-component.a .task-build/libftxui-dom.a \
//       .task-build/libftxui-screen.a -pthread -o task_paste

#include <cassert>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "ftxui/component/component.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/component_options.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/component/terminal_input_parser.hpp"

using namespace ftxui;

namespace {

// Replay |frame| one Add(char) at a time, with idle timeouts sprinkled in,
// exactly like bytes arriving from a terminal reader.
std::vector<Event> Replay(const std::string& frame) {
  std::vector<Event> events;
  TerminalInputParser parser([&](Event event) {
    events.push_back(std::move(event));
  });
  size_t tick = 0;
  for (char c : frame) {
    parser.Add(c);
    if (++tick % 7 == 0) {
      parser.Timeout(100);  // Must not split an open paste payload.
    }
  }
  return events;
}

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "TASK_PASTE_DEMO FAIL: " << message << '\n';
    assert(condition);
  }
}

}  // namespace

int main() {
  // The pasted payload mixes UTF-8, line endings, control bytes and an inner
  // arrow CSI sequence: all of it must survive verbatim as one Paste event.
  const std::string payload =
      "粘贴第一行\nSecond line\tβ\x01\x1b[A";
  const std::string frame = "\x1b[200~" + payload + "\x1b[201~";

  std::vector<Event> events = Replay(frame);
  Check(events.size() == 1, "exactly one event must be emitted");
  Check(events[0].is_paste(), "the event must be a Paste");
  Check(events[0].paste() == payload, "the paste payload must be exact");

  // Set up an Input bound to external content/cursor with a bounded history.
  std::string content = "hello";
  int cursor = static_cast<int>(content.size());  // Cursor at the end.
  int change_count = 0;

  InputOption option;
  option.content = &content;
  option.cursor_position = &cursor;
  option.history_limit = 16;
  option.on_change = [&] { ++change_count; };
  Component input = Input(std::move(option));

  // Paste as one atomic edit.
  Check(input->OnEvent(events[0]), "Paste event must be handled");
  Check(content == "hello" + payload, "paste must insert the full payload");
  Check(cursor == static_cast<int>((std::string("hello") + payload).size()),
        "cursor must move past the inserted bytes");
  Check(change_count == 1, "one paste must fire exactly one on_change");

  // Undo restores the pre-paste text and byte cursor.
  Check(input->OnEvent(Event::CtrlZ), "CtrlZ must be handled by the input");
  Check(content == "hello", "undo must restore the original content");
  Check(cursor == 5, "undo must restore the byte cursor position");
  Check(change_count == 2, "undo must fire one on_change");

  // Redo reapplies the whole paste as the same single edit.
  Check(input->OnEvent(Event::CtrlY), "CtrlY must be handled by the input");
  Check(content == "hello" + payload, "redo must restore the pasted content");
  Check(cursor == static_cast<int>(content.size()),
        "redo must restore the post-paste cursor");
  Check(change_count == 3, "redo must fire one on_change");

  // Bonus: in single-line mode a paste folds CRLF/CR/LF into spaces and is
  // still one undoable step.
  std::string single;
  int single_cursor = 0;
  InputOption single_option;
  single_option.content = &single;
  single_option.cursor_position = &single_cursor;
  single_option.history_limit = 4;
  single_option.multiline = false;
  Component single_input = Input(std::move(single_option));

  Check(single_input->OnEvent(Event::Paste("a\r\nb\rc\nd")),
        "single-line paste must be handled");
  Check(single == "a b c d", "line endings must fold into one space each");
  Check(single_input->OnEvent(Event::CtrlZ), "CtrlZ must undo folded paste");
  Check(single.empty(), "undo must remove the folded paste");
  Check(single_input->OnEvent(Event::CtrlY), "CtrlY must redo folded paste");
  Check(single == "a b c d", "redo must restore the folded paste");

  std::cout << "PASTE_UNDO_DEMO_OK\n";
  return 0;
}
