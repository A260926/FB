// Copyright 2026 Arthur Sonzogni. All rights reserved.
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.
//
// Capture-drag demo for the App holder routing.
//
// Normal run:
//   ./capture_drag
// Shows a draggable vertical divider between two panes and the component that
// currently owns the mouse capture in the status line. Press the cyan divider
// (around column 1) and drag it: even when the cursor moves over the greedy
// sibling pane that would swallow movement events under root-first dispatch,
// the divider keeps receiving the events because the capture was taken by the
// component that received the press. Press `q` or Escape to quit.
//
// Replay (used by task_support/finish-target.sh):
//   ./capture_drag --replay [fixtures/drag-session.txt]
// Reads press/move/release lines, drives the real App through the synchronous
// App::DispatchEvent entry (App terminal-cell coordinates, no terminal hooks,
// no input waiting) and asserts the divider state after the move and the
// release. Prints CAPTURE_DEMO_OK on success.

#include <algorithm>   // for clamp, abs
#include <cstdlib>    // for getenv? (not used directly)
#include <fstream>    // for ifstream
#include <iostream>   // for cout, cerr
#include <sstream>    // for istringstream
#include <stdexcept>  // for runtime_error
#include <string>
#include <vector>

#include "ftxui/component/app.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/component/loop.hpp"
#include "ftxui/dom/elements.hpp"
#include "ftxui/screen/color.hpp"

using namespace ftxui;

namespace {

void Require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

struct DragState {
  // Divider column in the App cell coordinate space used by DispatchEvent.
  int divider_x = 1;
  int min_x = 0;
  int max_x = 28;

  // Name of the current capture holder, shown in the status line and asserted
  // by the replay.
  std::string holder = "(none)";
  bool dragging = false;

  int press_count = 0;
  int move_count = 0;
  int release_count = 0;

  // Offset between the press coordinate and the divider column, so interactive
  // grabs anywhere on the one-cell handle feel natural and coordinate
  // conversion offsets do not shift the result.
  int grab_offset = 0;
};

// A sibling component placed BEFORE the divider in the root's child list. It
// eagerly swallows mouse-move events whose x is inside its "pane" (x >= 5).
// Under the old root-first dispatch such an earlier sibling would break the
// divider's drag as soon as the cursor entered its region. With holder routing
// it never sees events while the divider owns the capture.
class GreedyPane : public ComponentBase {
 public:
  explicit GreedyPane(int swallow_from_x) : swallow_from_x_(swallow_from_x) {}

  int mouse_events = 0;
  int swallowed_moves = 0;

  bool OnEvent(Event event) override {
    if (!event.is_mouse()) {
      return false;  // Let the divider (and root dispatch) handle keys.
    }
    ++mouse_events;
    if (event.mouse().motion == Mouse::Moved &&
        event.mouse().x >= swallow_from_x_) {
      ++swallowed_moves;
      return true;  // Swallow the movement.
    }
    return false;
  }

  Element OnRender() override { return text(""); }

 private:
  int swallow_from_x_;
};

// The draggable divider. Owns a CapturedMouse token for the duration of a drag
// and releases it itself on the release event (no automatic release rule).
class DragDivider : public ComponentBase {
 public:
  explicit DragDivider(DragState* state) : state_(state) {}

  bool IsCaptured() const { return static_cast<bool>(token_); }

  std::function<void()> on_quit;

  bool OnEvent(Event event) override {
    if (!event.is_mouse()) {
      if (event == Event::Character('q') || event == Event::Escape) {
        if (on_quit) {
          on_quit();
        }
        return true;
      }
      return ComponentBase::OnEvent(std::move(event));
    }

    const Mouse& mouse = event.mouse();

    if (mouse.button == Mouse::Left &&
        mouse.motion == Mouse::Pressed &&
        std::abs(mouse.x - state_->divider_x) <= 1) {
      token_ = CaptureMouse(event);
      if (!token_) {
        return false;  // Another capture is active; let the tree handle it.
      }
      state_->dragging = true;
      state_->holder = "drag-divider";
      state_->press_count++;
      state_->grab_offset = mouse.x - state_->divider_x;
      return true;
    }

    if (state_->dragging && IsCaptured()) {
      if (mouse.motion == Mouse::Moved) {
        state_->move_count++;
        const int target =
            std::clamp(mouse.x - state_->grab_offset, state_->min_x,
                       state_->max_x);
        state_->divider_x = target;
        return true;  // The routed event is always handled by the owner.
      }
      if (mouse.motion == Mouse::Released) {
        state_->release_count++;
        state_->dragging = false;
        state_->holder = "(none)";
        token_.reset();  // The owner decides when to release.
        return true;
      }
      return true;
    }

    return false;
  }

  Element OnRender() override {
    const std::string status =
        " holder: " + state_->holder +
        "   divider x=" + std::to_string(state_->divider_x) +
        "   events press/move/release: " +
        std::to_string(state_->press_count) + "/" +
        std::to_string(state_->move_count) + "/" +
        std::to_string(state_->release_count) + "   [q quit]";

    Element title =
        text("Capture drag demo: drag the cyan divider; the holder keeps "
             "routing even over the greedy pane") |
        bold | color(Color::Cyan);

    Element status_line = text(status) | color(Color::Yellow);

    Element left_pane =
        vbox({text(" LEFT PANE"), text("column " +
                                      std::to_string(state_->divider_x))}) |
        color(Color::Green);

    Element right_pane =
        vbox({text(" RIGHT PANE"), text("greedy sibling lives here")}) |
        color(Color::Blue);

    Element handle = separatorHeavy() | color(Color::Cyan) | bold;

    // The left pane occupies columns [0, divider_x-1], so the one-cell handle
    // is rendered exactly at column divider_x, matching the coordinate space
    // of the synchronous DispatchEvent replay.
    Element main_area =
        hbox({
            left_pane | size(WIDTH, EQUAL, std::max(0, state_->divider_x)),
            handle,
            right_pane | xflex,
        }) |
        flex;

    return vbox({
               title,
               status_line,
               separatorLight(),
               main_area,
           }) |
           flex;
  }

 private:
  DragState* state_;
  CapturedMouse token_;
};

// Root component holding the greedy sibling and the divider as siblings. Its
// rendering is the divider's UI; event dispatch uses the default root walk,
// which the App holder route replaces for captured mouse events.
class DemoRoot : public ComponentBase {
 public:
  DemoRoot() {
    greedy = std::make_shared<GreedyPane>(/*swallow_from_x=*/5);
    drag = std::make_shared<DragDivider>(&state);
    Add(greedy);
    Add(drag);
  }

  DragState state;
  std::shared_ptr<GreedyPane> greedy;
  std::shared_ptr<DragDivider> drag;

  Element OnRender() override { return drag->Render(); }
};

struct SessionStep {
  std::string kind;
  int x = 0;
  int y = 0;
};

std::vector<SessionStep> ReadSession(const std::string& path) {
  std::ifstream input(path);
  Require(input.good(), "cannot open fixture: " + path);

  std::vector<SessionStep> steps;
  std::string line;
  while (std::getline(input, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    std::istringstream stream(line);
    SessionStep step;
    if (!(stream >> step.kind >> step.x >> step.y)) {
      continue;  // Skip malformed/blank lines.
    }
    steps.push_back(step);
  }
  Require(!steps.empty(), "fixture contains no session steps: " + path);
  return steps;
}

Mouse MakeMouse(const SessionStep& step) {
  Mouse mouse;
  mouse.button = Mouse::Left;
  mouse.x = step.x;
  mouse.y = step.y;
  if (step.kind == "press") {
    mouse.motion = Mouse::Pressed;
  } else if (step.kind == "move") {
    mouse.motion = Mouse::Moved;
  } else if (step.kind == "release") {
    mouse.motion = Mouse::Released;
  } else {
    throw std::runtime_error("unknown fixture action: " + step.kind);
  }
  return mouse;
}

int RunReplay(const std::string& fixture_path) {
  const std::vector<SessionStep> steps = ReadSession(fixture_path);

  auto app = App::FixedSize(30, 10);
  auto root = std::make_shared<DemoRoot>();

  bool saw_move = false;
  bool saw_release = false;

  for (const SessionStep& step : steps) {
    const Mouse mouse = MakeMouse(step);
    app.DispatchEvent(root, Event::Mouse("", mouse));

    if (step.kind == "press") {
      Require(root->drag->IsCaptured(), "press must obtain the capture token");
      Require(root->state.holder == "drag-divider",
              "holder must be drag-divider after press");
      Require(root->state.press_count == 1, "exactly one press counted");
      Require(root->greedy->mouse_events == 1,
              "earlier sibling evaluated the press once");
    } else if (step.kind == "move") {
      saw_move = true;
      // The fixture moves from column 1 (the handle) to column 7, inside the
      // greedy pane's swallowing region (x >= 5).
      Require(step.x == 7, "fixture move target must be x=7");
      Require(root->state.divider_x == 7,
              "divider must follow the captured move to x=7, got x=" +
                  std::to_string(root->state.divider_x));
      Require(root->state.holder == "drag-divider",
              "holder must remain drag-divider while dragging");
      Require(root->state.move_count == 1, "exactly one move counted");
      Require(root->drag->IsCaptured(), "capture must stay held during move");
      // The earlier swallowing sibling must not have seen the move.
      Require(root->greedy->mouse_events == 1,
              "greedy sibling must not receive the routed move");
      Require(root->greedy->swallowed_moves == 0,
              "greedy sibling must not swallow any routed move");
    } else if (step.kind == "release") {
      saw_release = true;
      Require(root->state.divider_x == 7,
              "divider must keep the moved position after release");
      Require(root->state.holder == "(none)",
              "holder must be cleared when the owner releases");
      Require(root->state.release_count == 1, "exactly one release counted");
      Require(!root->drag->IsCaptured(), "token must be released on release");
      Require(root->greedy->mouse_events == 1,
              "greedy sibling still only saw the press");
    }
  }

  Require(saw_move && saw_release, "fixture must contain move and release");
  std::cout << "CAPTURE_DEMO_OK" << '\n';
  return 0;
}

int RunInteractive() {
  auto app = App::FixedSize(30, 10);
  auto root = std::make_shared<DemoRoot>();
  root->drag->on_quit = [&app] { app.Exit(); };
  app.Loop(root);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc >= 2 && std::string(argv[1]) == "--replay") {
      std::string path = argc >= 3 ? argv[2] : "fixtures/drag-session.txt";
      std::ifstream probe(path);
      if (!probe.good() && argc < 3) {
        // Allow running the binary from the build directory.
        if (std::ifstream("../fixtures/drag-session.txt").good()) {
          path = "../fixtures/drag-session.txt";
        }
      }
      return RunReplay(path);
    }
    return RunInteractive();
  } catch (const std::exception& error) {
    std::cerr << "capture_drag replay failed: " << error.what() << '\n';
    return 1;
  }
}
