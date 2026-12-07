// Task verification suite for bracketed paste in TerminalInputParser and
// bounded undo/redo in Input. Registered with task_support/check.h into the
// normal / interaction / failure groups consumed by task_support/driver.c.
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "task_support/check.h"

#include "ftxui/component/component.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/component_options.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/component/mouse.hpp"
#include "ftxui/component/terminal_input_parser.hpp"

namespace {

using namespace ftxui;

// Feed every byte of |bytes| through a fresh parser and return the events.
std::vector<Event> ParseBytes(const std::string& bytes) {
  std::vector<Event> events;
  TerminalInputParser parser([&](Event event) {
    events.push_back(std::move(event));
  });
  for (char c : bytes) {
    parser.Add(c);
  }
  return events;
}

// A small Input harness with externally owned content/cursor/insert mode and
// a synchronous on_change counter (no App is running in this process).
struct Editor {
  std::string content;
  int cursor = 0;
  bool insert_mode = true;
  int changes = 0;
  Component input;

  Editor(std::string initial, int limit, bool multiline = true,
         bool bind_insert_mode = false)
      : content(std::move(initial)) {
    InputOption option;
    option.content = &content;
    option.cursor_position = &cursor;
    option.history_limit = limit;
    option.multiline = multiline;
    if (bind_insert_mode) {
      option.insert = &insert_mode;
    }
    option.on_change = [this] { ++changes; };
    input = Input(std::move(option));
  }

  bool Send(Event event) { return input->OnEvent(std::move(event)); }
};

const std::string kPasteStart = "\x1b[200~";
const std::string kPasteEnd = "\x1b[201~";

std::string PasteFrame(const std::string& payload) {
  return kPasteStart + payload + kPasteEnd;
}

// ---------------------------------------------------------------------------
// normal group: parser contract, paste framing, legacy event paths.
// ---------------------------------------------------------------------------

int test_normal_legacy_parser_paths() {
  // Plain printable characters keep working, one event per Add(char).
  {
    auto events = ParseBytes("ab");
    TASK_CHECK(events.size() == 2);
    TASK_CHECK(events[0].is_character());
    TASK_CHECK(events[0].character() == "a");
    TASK_CHECK(events[1].is_character());
    TASK_CHECK(events[1].character() == "b");
  }

  // CSI arrow sequences are still decoded as the same Special events.
  {
    auto up = ParseBytes("\x1b[A");
    TASK_CHECK(up.size() == 1);
    TASK_CHECK(up[0] == Event::ArrowUp);

    auto left = ParseBytes("\x1b[D");
    TASK_CHECK(left.size() == 1);
    TASK_CHECK(left[0] == Event::ArrowLeft);
  }

  // Mouse CSI sequences keep producing Mouse events with coordinates.
  {
    auto events = ParseBytes("\x1b[<0;12;42M");
    TASK_CHECK(events.size() == 1);
    TASK_CHECK(events[0].is_mouse());
    TASK_CHECK(events[0].mouse().button == Mouse::Button::Left);
    TASK_CHECK(events[0].mouse().motion == Mouse::Motion::Pressed);
    TASK_CHECK(events[0].mouse().x == 12);
    TASK_CHECK(events[0].mouse().y == 42);
  }

  // The new Event query surface behaves.
  {
    Event paste = Event::Paste("payload");
    TASK_CHECK(paste.is_paste());
    TASK_CHECK(paste.paste() == "payload");
    TASK_CHECK(!Event::Character('x').is_paste());
    TASK_CHECK(Event::Paste("").is_paste());
    TASK_CHECK(Event::Paste("").paste().empty());
  }
  return 0;
}

int test_normal_paste_byte_by_byte() {
  // The exact frame from the fixed public consumer, driven one Add(char) at
  // a time (the maximally split marker/UTF-8 arrival pattern).
  const std::string payload = "β\nC";  // β is two UTF-8 bytes.
  const std::string raw = PasteFrame(payload);
  TASK_CHECK(raw.size() == 6 + payload.size() + 6);

  std::vector<Event> events;
  TerminalInputParser parser([&](Event event) {
    events.push_back(std::move(event));
  });
  for (char c : raw) {
    parser.Add(c);
  }

  TASK_CHECK(events.size() == 1);
  TASK_CHECK(events[0].is_paste());
  TASK_CHECK(events[0].paste() == payload);
  TASK_CHECK(!events[0].is_character());
  return 0;
}

int test_normal_paste_split_with_timeout_and_utf8() {
  // Markers and a multi-byte UTF-8 payload are split across Add calls; Timeout
  // calls while the payload is open must not flush partial keys.
  const std::string payload = "aβ汉😀";  // 1 + 2 + 3 + 4 = 10 payload bytes.

  std::vector<Event> events;
  TerminalInputParser parser([&](Event event) {
    events.push_back(std::move(event));
  });

  // Feed the start marker one byte per Add (arbitrary split across calls).
  for (char c : kPasteStart) {
    parser.Add(c);
  }
  TASK_CHECK(events.empty());  // Marker itself never emits.

  // Feed the payload byte by byte (UTF-8 lead/continuation bytes are split),
  // idling the parser between every byte: Timeout must not flush the open
  // payload as keys.
  for (char c : payload) {
    parser.Add(c);
    parser.Timeout(1000);
    TASK_CHECK(events.empty());  // Nothing is dispatched before the end.
  }

  // End marker split one byte per Add.
  for (char c : kPasteEnd) {
    parser.Add(c);
  }

  TASK_CHECK(events.size() == 1);
  TASK_CHECK(events[0].is_paste());
  TASK_CHECK(events[0].paste() == payload);

  // The parser is back to normal parsing immediately after the frame.
  parser.Add('q');
  for (char c : std::string("\x1b[B")) {
    parser.Add(c);
  }
  TASK_CHECK(events.size() == 3);
  TASK_CHECK(events[1].is_character());
  TASK_CHECK(events[1].character() == "q");
  TASK_CHECK(events[2] == Event::ArrowDown);
  return 0;
}

int test_normal_paste_preserves_control_and_esc_bytes() {
  // Every control byte and inner ESC sequence is payload, not a shortcut.
  std::string payload;
  payload.push_back('\x00');
  payload.push_back('\x01');  // Ctrl+A
  payload.push_back('\x03');  // Ctrl+C
  payload.push_back('\t');
  payload.push_back('\r');
  payload.push_back('\n');
  payload.push_back('\x7f');  // DEL / Backspace
  payload += "\x1b[A";        // Up arrow inside the paste.
  payload += "\x1b[3~";       // Delete inside the paste.
  payload += "\x1b[<0;1;2M";  // Mouse sequence inside the paste.
  payload += "\x1bOA";        // Application-mode Up inside the paste.
  payload.push_back(static_cast<char>(0xFF));  // Invalid UTF-8 survives.

  auto events = ParseBytes(PasteFrame(payload));
  TASK_CHECK(events.size() == 1);
  TASK_CHECK(events[0].is_paste());
  TASK_CHECK(events[0].paste() == payload);

  // After the paste, a real arrow sequence is interpreted again.
  std::vector<Event> more;
  TerminalInputParser parser([&](Event event) {
    more.push_back(std::move(event));
  });
  for (char c : PasteFrame(payload)) {
    parser.Add(c);
  }
  for (char c : std::string("\x1b[C")) {
    parser.Add(c);
  }
  TASK_CHECK(more.size() == 2);
  TASK_CHECK(more[0].is_paste());
  TASK_CHECK(more[1] == Event::ArrowRight);
  return 0;
}

int test_normal_consecutive_pastes_and_old_events() {
  std::string frame = PasteFrame("one") + PasteFrame("two");
  auto events = ParseBytes(frame + "z\x1b[D");
  TASK_CHECK(events.size() == 4);
  TASK_CHECK(events[0].is_paste());
  TASK_CHECK(events[0].paste() == "one");
  TASK_CHECK(events[1].is_paste());
  TASK_CHECK(events[1].paste() == "two");
  TASK_CHECK(events[2].is_character());
  TASK_CHECK(events[2].character() == "z");
  TASK_CHECK(events[3] == Event::ArrowLeft);
  return 0;
}

int test_normal_input_legacy_path_compat() {
  // history_limit stays 0 by default: the old edit behavior and CtrlZ pass
  // through unhandled.
  Editor editor("abc", 0);
  editor.cursor = 3;  // Start at the end, like the baseline consumer.
  TASK_CHECK(editor.changes == 0);

  TASK_CHECK(editor.Send(Event::Character('d')));
  TASK_CHECK(editor.content == "abcd");
  TASK_CHECK(editor.cursor == 4);
  TASK_CHECK(editor.changes == 1);

  TASK_CHECK(editor.Send(Event::Backspace));
  TASK_CHECK(editor.content == "abc");
  TASK_CHECK(editor.cursor == 3);
  TASK_CHECK(editor.changes == 2);

  // CtrlZ/CtrlY are not claimed by a history-less input.
  TASK_CHECK(!editor.Send(Event::CtrlZ));
  TASK_CHECK(!editor.Send(Event::CtrlY));
  TASK_CHECK(editor.content == "abc");
  TASK_CHECK(editor.changes == 2);

  // A Paste event is still inserted as a plain edit without history.
  TASK_CHECK(editor.Send(Event::Paste("XY")));
  TASK_CHECK(editor.content == "abcXY");
  TASK_CHECK(editor.cursor == 5);
  TASK_CHECK(editor.changes == 3);
  TASK_CHECK(!editor.Send(Event::CtrlZ));  // No undo stack.
  TASK_CHECK(editor.content == "abcXY");
  return 0;
}

int test_normal_input_unicode_cursor() {
  // Byte offsets and glyph-aware editing around multi-byte UTF-8.
  Editor editor("αβ", 3);  // Invalid-ish start? cursor is clamped on first event.
  editor.cursor = 2;        // Between α (bytes 0..1) and β (bytes 2..3).

  TASK_CHECK(editor.Send(Event::Character("汉")));  // 3 UTF-8 bytes.
  TASK_CHECK(editor.content == "α汉β");
  TASK_CHECK(editor.cursor == 5);
  TASK_CHECK(editor.changes == 1);

  // Backspace removes the whole 3-byte glyph, not one byte.
  TASK_CHECK(editor.Send(Event::Backspace));
  TASK_CHECK(editor.content == "αβ");
  TASK_CHECK(editor.cursor == 2);
  TASK_CHECK(editor.changes == 2);

  // ArrowRight walks one glyph (β, 2 bytes).
  TASK_CHECK(editor.Send(Event::ArrowRight));
  TASK_CHECK(editor.cursor == 4);
  TASK_CHECK(editor.changes == 2);  // Navigation does not notify.
  return 0;
}

// ---------------------------------------------------------------------------
// interaction group: Input history, undo/redo, modes and external edits.
// ---------------------------------------------------------------------------

int test_interaction_paste_undo_redo_contract() {
  // Drives the real parser -> Event::Paste -> Input path from the task
  // contract, with history_limit = 2.
  std::string content = "a";
  int cursor = 1;
  int changes = 0;
  InputOption option;
  option.content = &content;
  option.cursor_position = &cursor;
  option.history_limit = 2;
  option.on_change = [&] { ++changes; };
  Component input = Input(std::move(option));

  const std::string raw = "\x1b[200~β\nC\x1b[201~";
  std::vector<Event> events;
  TerminalInputParser parser([&](Event event) {
    events.push_back(std::move(event));
  });
  for (char c : raw) {
    parser.Add(c);
  }
  TASK_CHECK(events.size() == 1);
  TASK_CHECK(events[0].is_paste());
  TASK_CHECK(events[0].paste() == "β\nC");

  TASK_CHECK(input->OnEvent(events[0]));
  TASK_CHECK(content == "aβ\nC");
  TASK_CHECK(cursor == 5);  // 1 (initial) + 2 (β) + 1 (\n) + 1 (C).
  TASK_CHECK(changes == 1);

  TASK_CHECK(input->OnEvent(Event::CtrlZ));  // Handled: App will not suspend.
  TASK_CHECK(content == "a");
  TASK_CHECK(cursor == 1);
  TASK_CHECK(changes == 2);

  TASK_CHECK(input->OnEvent(Event::CtrlY));
  TASK_CHECK(content == "aβ\nC");
  TASK_CHECK(cursor == 5);
  TASK_CHECK(changes == 3);

  // A further undo/redo cycle stays consistent.
  TASK_CHECK(input->OnEvent(Event::CtrlZ));
  TASK_CHECK(content == "a");
  TASK_CHECK(cursor == 1);
  TASK_CHECK(input->OnEvent(Event::CtrlY));
  TASK_CHECK(content == "aβ\nC");
  TASK_CHECK(cursor == 5);
  return 0;
}

int test_interaction_independent_edits_and_backspace() {
  Editor editor("", 8);

  editor.Send(Event::Character('a'));
  editor.Send(Event::Character('b'));
  editor.Send(Event::Character('c'));
  TASK_CHECK(editor.content == "abc");
  TASK_CHECK(editor.cursor == 3);
  TASK_CHECK(editor.changes == 3);

  // One Backspace is its own edit.
  TASK_CHECK(editor.Send(Event::Backspace));
  TASK_CHECK(editor.content == "ab");
  TASK_CHECK(editor.cursor == 2);
  TASK_CHECK(editor.changes == 4);

  TASK_CHECK(editor.Send(Event::CtrlZ));  // Undo the Backspace.
  TASK_CHECK(editor.content == "abc");
  TASK_CHECK(editor.cursor == 3);
  TASK_CHECK(editor.changes == 5);

  TASK_CHECK(editor.Send(Event::CtrlZ));  // Undo 'c'.
  TASK_CHECK(editor.content == "ab");
  TASK_CHECK(editor.cursor == 2);
  TASK_CHECK(editor.changes == 6);

  TASK_CHECK(editor.Send(Event::CtrlY));  // Redo 'c'.
  TASK_CHECK(editor.content == "abc");
  TASK_CHECK(editor.cursor == 3);
  TASK_CHECK(editor.changes == 7);

  TASK_CHECK(editor.Send(Event::CtrlY));  // Redo Backspace.
  TASK_CHECK(editor.content == "ab");
  TASK_CHECK(editor.cursor == 2);
  TASK_CHECK(editor.changes == 8);
  return 0;
}

int test_interaction_history_limit_bounded() {
  Editor editor("", 2);  // At most two undo steps.

  for (char c : {'a', 'b', 'c', 'd'}) {
    editor.Send(Event::Character(c));
  }
  TASK_CHECK(editor.content == "abcd");
  TASK_CHECK(editor.cursor == 4);
  TASK_CHECK(editor.changes == 4);

  TASK_CHECK(editor.Send(Event::CtrlZ));  // Undo d.
  TASK_CHECK(editor.content == "abc");
  TASK_CHECK(editor.cursor == 3);
  TASK_CHECK(editor.changes == 5);

  TASK_CHECK(editor.Send(Event::CtrlZ));  // Undo c: oldest entry ('a') aged out.
  TASK_CHECK(editor.content == "ab");
  TASK_CHECK(editor.cursor == 2);
  TASK_CHECK(editor.changes == 6);

  // No more history: CtrlZ is still consumed but emits no change.
  TASK_CHECK(editor.Send(Event::CtrlZ));
  TASK_CHECK(editor.content == "ab");
  TASK_CHECK(editor.cursor == 2);
  TASK_CHECK(editor.changes == 6);

  TASK_CHECK(editor.Send(Event::CtrlY));  // Redo c.
  TASK_CHECK(editor.content == "abc");
  TASK_CHECK(editor.cursor == 3);
  TASK_CHECK(editor.changes == 7);

  TASK_CHECK(editor.Send(Event::CtrlY));  // Redo d.
  TASK_CHECK(editor.content == "abcd");
  TASK_CHECK(editor.cursor == 4);
  TASK_CHECK(editor.changes == 8);

  TASK_CHECK(editor.Send(Event::CtrlY));  // Redo exhausted: no notification.
  TASK_CHECK(editor.content == "abcd");
  TASK_CHECK(editor.changes == 8);

  // A limit of 1 keeps only the latest edit.
  Editor one("", 1);
  one.Send(Event::Character('a'));
  one.Send(Event::Character('b'));
  TASK_CHECK(one.Send(Event::CtrlZ));
  TASK_CHECK(one.content == "a");
  TASK_CHECK(one.cursor == 1);
  TASK_CHECK(one.Send(Event::CtrlZ));  // The 'a' entry was trimmed.
  TASK_CHECK(one.content == "a");
  return 0;
}

int test_interaction_undo_restores_cursor_and_insert_mode() {
  Editor editor("αβ", 6, /*multiline=*/true, /*bind_insert_mode=*/true);
  editor.cursor = 2;  // Byte boundary between α and β.

  editor.Send(Event::Character("汉"));
  TASK_CHECK(editor.content == "α汉β");
  TASK_CHECK(editor.cursor == 5);
  TASK_CHECK(editor.insert_mode);

  // Toggle to overtype after the edit; this is not a history entry.
  TASK_CHECK(editor.Send(Event::Insert));
  TASK_CHECK(!editor.insert_mode);

  // Undo restores text, byte cursor and the insert mode captured before the
  // edit (insert was still on when '汉' was typed).
  TASK_CHECK(editor.Send(Event::CtrlZ));
  TASK_CHECK(editor.content == "αβ");
  TASK_CHECK(editor.cursor == 2);
  TASK_CHECK(editor.insert_mode);

  // Redo restores the post-edit snapshot (mode was insert at commit time).
  TASK_CHECK(editor.Send(Event::CtrlY));
  TASK_CHECK(editor.content == "α汉β");
  TASK_CHECK(editor.cursor == 5);
  TASK_CHECK(editor.insert_mode);
  return 0;
}

int test_interaction_new_edit_discards_redo() {
  Editor editor("", 10);
  editor.Send(Event::Character('a'));
  editor.Send(Event::Character('b'));
  editor.Send(Event::Character('c'));

  editor.Send(Event::CtrlZ);  // Remove c.
  TASK_CHECK(editor.content == "ab");

  editor.Send(Event::Character('x'));  // New branch.
  TASK_CHECK(editor.content == "abx");

  TASK_CHECK(editor.Send(Event::CtrlY));  // Redo stack was discarded.
  TASK_CHECK(editor.content == "abx");

  TASK_CHECK(editor.Send(Event::CtrlZ));  // Undo x.
  TASK_CHECK(editor.content == "ab");
  TASK_CHECK(editor.cursor == 2);

  TASK_CHECK(editor.Send(Event::CtrlZ));  // Undo b.
  TASK_CHECK(editor.content == "a");
  TASK_CHECK(editor.cursor == 1);
  return 0;
}

int test_interaction_external_replacement_clears_history() {
  // Case A: external replacement is the state when CtrlZ is pressed.
  {
    Editor editor("abc", 5);
    editor.cursor = 3;
    editor.Send(Event::Character('d'));
    editor.Send(Event::Character('e'));
    TASK_CHECK(editor.content == "abcde");
    TASK_CHECK(editor.cursor == 5);
    TASK_CHECK(editor.changes == 2);

    // External code replaces the content and cursor directly.
    editor.content = "REPLACED";
    editor.cursor = 8;
    const int changes_before = editor.changes;

    // The first event must drop the stale history instead of restoring it.
    TASK_CHECK(editor.Send(Event::CtrlZ));
    TASK_CHECK(editor.content == "REPLACED");
    TASK_CHECK(editor.cursor == 8);
    TASK_CHECK(editor.changes == changes_before);  // No undo notification.

    // Subsequent edits are rooted at the external content.
    editor.Send(Event::Character('!'));
    TASK_CHECK(editor.content == "REPLACED!");
    TASK_CHECK(editor.cursor == 9);
    editor.Send(Event::CtrlZ);
    TASK_CHECK(editor.content == "REPLACED");
    TASK_CHECK(editor.cursor == 8);
  }

  // Case B: the first event after external change is navigation; history is
  // still cleared, so a later CtrlZ cannot resurrect the old text.
  {
    Editor editor("x", 5);
    editor.cursor = 1;
    editor.Send(Event::Character('y'));
    TASK_CHECK(editor.content == "xy");
    TASK_CHECK(editor.cursor == 2);

    editor.content = "ZZ";
    editor.cursor = 2;
    TASK_CHECK(editor.Send(Event::ArrowLeft));
    TASK_CHECK(editor.cursor == 1);
    TASK_CHECK(editor.Send(Event::CtrlZ));
    TASK_CHECK(editor.content == "ZZ");
  }
  return 0;
}

int test_interaction_singleline_paste_folds_newlines() {
  Editor editor("", 4, /*multiline=*/false);

  // CRLF, CR and LF all become one space; tabs and other bytes are untouched.
  editor.Send(Event::Paste("l1\r\nl2\rl3\nl4\r\tx"));
  TASK_CHECK(editor.content == "l1 l2 l3 l4 \tx");
  TASK_CHECK(editor.cursor == static_cast<int>(editor.content.size()));
  TASK_CHECK(editor.changes == 1);

  // The folded paste is one undo/redo step.
  editor.Send(Event::CtrlZ);
  TASK_CHECK(editor.content == "");
  TASK_CHECK(editor.cursor == 0);
  editor.Send(Event::CtrlY);
  TASK_CHECK(editor.content == "l1 l2 l3 l4 \tx");

  // A CRLF-only paste collapses to a single space and integrates with the
  // existing prefix at the cursor.
  Editor prefix("P", 4, /*multiline=*/false);
  prefix.cursor = 1;
  prefix.Send(Event::Paste("\r\n"));
  TASK_CHECK(prefix.content == "P ");
  TASK_CHECK(prefix.cursor == 2);
  return 0;
}

int test_interaction_change_notifications_and_rejection() {
  Editor editor("a", 3);
  editor.cursor = 0;

  const int start_changes = editor.changes;
  TASK_CHECK(!editor.Send(Event::Backspace));  // Rejected at start.
  TASK_CHECK(editor.changes == start_changes);

  TASK_CHECK(editor.Send(Event::ArrowRight));  // Navigation: no notification.
  TASK_CHECK(editor.cursor == 1);
  TASK_CHECK(editor.changes == start_changes);

  TASK_CHECK(!editor.Send(Event::Delete));  // Rejected at end.
  TASK_CHECK(editor.changes == start_changes);

  TASK_CHECK(editor.Send(Event::CtrlZ));  // No history: handled, no event.
  TASK_CHECK(editor.changes == start_changes);

  editor.Send(Event::Character('q'));
  TASK_CHECK(editor.content == "aq");
  TASK_CHECK(editor.changes == start_changes + 1);

  editor.Send(Event::CtrlZ);
  TASK_CHECK(editor.content == "a");
  TASK_CHECK(editor.changes == start_changes + 2);

  editor.Send(Event::CtrlY);
  TASK_CHECK(editor.content == "aq");
  TASK_CHECK(editor.changes == start_changes + 3);
  return 0;
}

int test_interaction_navigation_not_recorded() {
  Editor editor("", 5);
  editor.Send(Event::Character('a'));  // "a", cursor 1.

  // Move left across the only glyph.
  TASK_CHECK(editor.Send(Event::ArrowLeft));
  TASK_CHECK(editor.cursor == 0);

  // Typing here inserts at the navigated position; its before-snapshot must
  // capture cursor 0 even though navigation created no history entry.
  editor.Send(Event::Character('b'));
  TASK_CHECK(editor.content == "ba");
  TASK_CHECK(editor.cursor == 1);

  editor.Send(Event::CtrlZ);
  TASK_CHECK(editor.content == "a");
  TASK_CHECK(editor.cursor == 0);

  editor.Send(Event::CtrlZ);
  TASK_CHECK(editor.content == "");
  TASK_CHECK(editor.cursor == 0);

  // Other navigation keys return handled but never add undo steps.
  TASK_CHECK(editor.Send(Event::Character('c')));
  TASK_CHECK(editor.Send(Event::Home));
  TASK_CHECK(editor.cursor == 0);
  TASK_CHECK(editor.Send(Event::End));
  TASK_CHECK(editor.cursor == 1);
  TASK_CHECK(editor.Send(Event::CtrlZ));  // Undo 'c'.
  TASK_CHECK(editor.content == "");
  return 0;
}

int test_interaction_paste_of_ctrl_byte_routes_as_paste() {
  // A Paste whose payload is the Ctrl+Z byte must be inserted as a paste,
  // not intercepted as an undo shortcut (Event equality is input-string only).
  Editor editor("ab", 6);
  editor.cursor = 2;

  TASK_CHECK(editor.Send(Event::Paste(std::string(1, '\x1a'))));
  TASK_CHECK(editor.content == std::string("ab\x1a"));
  TASK_CHECK(editor.cursor == 3);
  TASK_CHECK(editor.changes == 1);

  // The genuine Ctrl+Z event then undoes that paste as one edit.
  TASK_CHECK(editor.Send(Event::CtrlZ));
  TASK_CHECK(editor.content == "ab");
  TASK_CHECK(editor.cursor == 2);
  TASK_CHECK(editor.changes == 2);
  return 0;
}

int test_interaction_delete_edit_and_overtype_paste() {
  // Delete is an independent undo step restoring the deleted glyph/cursor.
  {
    Editor editor("abc", 5);
    editor.cursor = 1;  // Between 'a' and 'b'.
    TASK_CHECK(editor.Send(Event::Delete));
    TASK_CHECK(editor.content == "ac");
    TASK_CHECK(editor.cursor == 1);  // Delete does not move the cursor.
    TASK_CHECK(editor.changes == 1);

    TASK_CHECK(editor.Send(Event::CtrlZ));
    TASK_CHECK(editor.content == "abc");
    TASK_CHECK(editor.cursor == 1);
    TASK_CHECK(editor.changes == 2);
    TASK_CHECK(editor.Send(Event::CtrlY));
    TASK_CHECK(editor.content == "ac");
    TASK_CHECK(editor.cursor == 1);
  }

  // A Paste in overtype mode is still one atomic edit: the glyph under the
  // cursor is replaced (UTF-8 glyph-aware) and the whole payload is inserted.
  {
    Editor editor("abc", 5, /*multiline=*/true, /*bind_insert_mode=*/true);
    editor.cursor = 0;
    editor.insert_mode = false;  // Overtype.

    TASK_CHECK(editor.Send(Event::Paste("XY")));
    TASK_CHECK(editor.content == "XYbc");
    TASK_CHECK(editor.cursor == 2);
    TASK_CHECK(!editor.insert_mode);
    TASK_CHECK(editor.changes == 1);

    TASK_CHECK(editor.Send(Event::CtrlZ));
    TASK_CHECK(editor.content == "abc");
    TASK_CHECK(editor.cursor == 0);
    TASK_CHECK(!editor.insert_mode);  // Mode snapshot restored too.

    TASK_CHECK(editor.Send(Event::CtrlY));
    TASK_CHECK(editor.content == "XYbc");
    TASK_CHECK(editor.cursor == 2);
  }
  return 0;
}

// ---------------------------------------------------------------------------
// failure group: oversized paste containment and recovery.
// ---------------------------------------------------------------------------

int test_failure_oversize_paste_discarded_and_recovers() {
  const size_t kLimit = 65536;
  std::string payload(kLimit + 1, 'x');  // One byte over the limit.
  const std::string frame = PasteFrame(payload);

  std::vector<Event> events;
  TerminalInputParser parser([&](Event event) {
    events.push_back(std::move(event));
  });

  // Feed the entire oversized frame byte by byte (end marker fully split).
  for (char c : frame) {
    parser.Add(c);
  }

  // The whole paste is dropped: no Paste event and no fragments/keys.
  TASK_CHECK(events.empty());

  // Normal parsing resumes immediately after the end marker.
  parser.Add('q');
  TASK_CHECK(events.size() == 1);
  TASK_CHECK(events[0].is_character());
  TASK_CHECK(events[0].character() == "q");

  // A well-formed paste after the overflow is accepted normally.
  for (char c : PasteFrame("ok")) {
    parser.Add(c);
  }
  TASK_CHECK(events.size() == 2);
  TASK_CHECK(events[1].is_paste());
  TASK_CHECK(events[1].paste() == "ok");

  // And CSI navigation still works after recovery.
  for (char c : std::string("\x1b[A")) {
    parser.Add(c);
  }
  TASK_CHECK(events.size() == 3);
  TASK_CHECK(events[2] == Event::ArrowUp);
  return 0;
}

int test_failure_paste_size_boundary() {
  // Exactly 65536 payload bytes is within the limit and accepted as one paste.
  {
    std::string payload(65536, 'y');
    auto events = ParseBytes(PasteFrame(payload));
    TASK_CHECK(events.size() == 1);
    TASK_CHECK(events[0].is_paste());
    TASK_CHECK(events[0].paste().size() == 65536);
    TASK_CHECK(events[0].paste().front() == 'y');
    TASK_CHECK(events[0].paste().back() == 'y');
  }

  // 65537 is rejected wholesale, even when the payload tail is ambiguous
  // with the end marker's leading ESC. Timeouts during collection/skipping
  // must not emit anything.
  {
    std::string payload(65537, 'a');
    payload.back() = '\x1b';
    std::vector<Event> events;
    TerminalInputParser parser([&](Event event) {
      events.push_back(std::move(event));
    });
    for (char c : kPasteStart) {
      parser.Add(c);  // Start marker split across Add calls.
    }
    for (char c : payload + kPasteEnd) {
      parser.Add(c);
      parser.Timeout(100);
    }
    TASK_CHECK(events.empty());

    parser.Add('r');
    TASK_CHECK(events.size() == 1);
    TASK_CHECK(events[0].is_character());
    TASK_CHECK(events[0].character() == "r");
  }
  return 0;
}

int test_failure_oversize_skip_survives_split_end_marker() {
  // Drive an oversized frame with the end marker arriving one byte per Add
  // and idle timeouts interleaved; then confirm a mouse sequence is parsed.
  std::string payload(70000, 'z');
  const std::string frame = PasteFrame(payload);

  std::vector<Event> events;
  TerminalInputParser parser([&](Event event) {
    events.push_back(std::move(event));
  });

  size_t since_timeout = 0;
  for (char c : frame) {
    parser.Add(c);
    if (++since_timeout >= 512) {
      parser.Timeout(1000);
      since_timeout = 0;
    }
  }
  TASK_CHECK(events.empty());

  for (char c : std::string("\x1b[0;7;9M")) {
    parser.Add(c);
  }
  TASK_CHECK(events.size() == 1);
  TASK_CHECK(events[0].is_mouse());
  TASK_CHECK(events[0].mouse().x == 7);
  TASK_CHECK(events[0].mouse().y == 9);
  return 0;
}

}  // namespace

// Registration table consumed by task_support/driver.c.
const struct task_case task_cases[] = {
    // normal
    {"normal", "legacy_parser_paths", test_normal_legacy_parser_paths},
    {"normal", "paste_byte_by_byte", test_normal_paste_byte_by_byte},
    {"normal", "paste_split_timeout_utf8",
     test_normal_paste_split_with_timeout_and_utf8},
    {"normal", "paste_control_esc_preserved",
     test_normal_paste_preserves_control_and_esc_bytes},
    {"normal", "consecutive_pastes_and_old_events",
     test_normal_consecutive_pastes_and_old_events},
    {"normal", "input_legacy_path_compat", test_normal_input_legacy_path_compat},
    {"normal", "input_unicode_cursor", test_normal_input_unicode_cursor},

    // interaction
    {"interaction", "paste_undo_redo_contract",
     test_interaction_paste_undo_redo_contract},
    {"interaction", "independent_edits_and_backspace",
     test_interaction_independent_edits_and_backspace},
    {"interaction", "history_limit_bounded", test_interaction_history_limit_bounded},
    {"interaction", "undo_restores_cursor_and_insert",
     test_interaction_undo_restores_cursor_and_insert_mode},
    {"interaction", "new_edit_discards_redo",
     test_interaction_new_edit_discards_redo},
    {"interaction", "external_replacement_clears_history",
     test_interaction_external_replacement_clears_history},
    {"interaction", "singleline_paste_folds_newlines",
     test_interaction_singleline_paste_folds_newlines},
    {"interaction", "change_notifications_and_rejection",
     test_interaction_change_notifications_and_rejection},
    {"interaction", "navigation_not_recorded",
     test_interaction_navigation_not_recorded},
    {"interaction", "paste_of_ctrl_byte_routes_as_paste",
     test_interaction_paste_of_ctrl_byte_routes_as_paste},
    {"interaction", "delete_edit_and_overtype_paste",
     test_interaction_delete_edit_and_overtype_paste},

    // failure
    {"failure", "oversize_paste_discarded_recovers",
     test_failure_oversize_paste_discarded_and_recovers},
    {"failure", "paste_size_boundary", test_failure_paste_size_boundary},
    {"failure", "oversize_skip_split_end_marker",
     test_failure_oversize_skip_survives_split_end_marker},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
