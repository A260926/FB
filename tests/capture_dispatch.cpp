// Copyright 2026 Arthur Sonzogni. All rights reserved.
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.
//
// Tests for App-owned holder routing of mouse capture. Registers cases in the
// "routing", "topology" and "reentrant" groups consumed by task_support/driver.c
// through task_support/check.h. Every case drives a real ftxui::App and real
// ComponentBase trees; the PostEvent/Loop path is exercised by
// case_post_event_loop_replay.
//
// Build (see task_support/run.sh):
//   c++ -std=c++20 -I. -pthread -Iinclude -Isrc \
//      task_support/driver.c tests/capture_dispatch.cpp \
//      .task-build/upstream/libftxui-component.a \
//      .task-build/upstream/libftxui-dom.a \
//      .task-build/upstream/libftxui-screen.a -o target

#include <fcntl.h>  // for open, O_WRONLY
#include <unistd.h> // for dup, dup2, close, STDOUT_FILENO, STDIN_FILENO

#include <cstddef>   // for size_t
#include <cstdio>    // for fflush, stdout
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// task_support/run.sh compiles task_support/driver.c together with this file
// through the C++ driver, so check.h's declarations use ordinary C++ linkage
// and the task_cases table below is defined without an extern "C" block.
#include "task_support/check.h"

#include "ftxui/component/app.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/component/loop.hpp"
#include "ftxui/dom/elements.hpp"

using namespace ftxui;

namespace {

Event MouseAt(int x, int y, Mouse::Motion motion) {
  Mouse mouse;
  mouse.button = Mouse::Left;
  mouse.motion = motion;
  mouse.x = x;
  mouse.y = y;
  return Event::Mouse("", mouse);
}

// Assertion bag usable inside reentrant callbacks (where TASK_CHECK's
// `return 1` would return from the wrong function). Failures are reported
// through the same task_check() counter the driver observes.
struct CaseFailures {
  bool failed = false;
  void Check(bool condition, const char* expression, const char* file,
             int line) {
    if (!task_check(condition ? 1 : 0, expression, file, line)) {
      failed = true;
    }
  }
};

#define ACHECK(bag, condition) \
  (bag).Check(static_cast<bool>(condition), #condition, __FILE__, __LINE__)

// A recording component with configurable swallowing behavior.
struct Recorder : ComponentBase {
  int mouse_events = 0;
  int key_events = 0;
  int press = 0;
  int move = 0;
  int release = 0;
  int last_x = -999;
  int last_y = -999;

  CapturedMouse token;
  bool capture_on_press = true;

  // Return value for mouse events that do not hit the barrier threshold.
  bool handled = true;
  // Return value for non-mouse events.
  bool key_handled = true;

  // When >= 0, mouse events with x >= barrier_x return barrier_result. This
  // models an earlier sibling that eagerly swallows pointer movement entering
  // its rectangle.
  int barrier_x = -1;
  bool barrier_result = true;

  std::function<void(Event)> hook;

  bool OnEvent(Event event) override {
    if (!event.is_mouse()) {
      ++key_events;
      if (hook) {
        hook(event);
      }
      return key_handled;
    }

    ++mouse_events;
    last_x = event.mouse().x;
    last_y = event.mouse().y;

    if (event.mouse().motion == Mouse::Pressed) {
      ++press;
      if (capture_on_press) {
        token = CaptureMouse(event);
      }
    } else if (event.mouse().motion == Mouse::Moved) {
      ++move;
    } else if (event.mouse().motion == Mouse::Released) {
      ++release;
    }

    if (hook) {
      hook(event);
    }

    if (barrier_x >= 0 && event.mouse().x >= barrier_x) {
      return barrier_result;
    }
    return handled;
  }

  Element OnRender() override { return text("recorder"); }
};

// Tries to acquire a token on press and releases it immediately at scope end:
// the established "try the exclusive lock, drop the temporary token" pattern
// used by the built-in Renderer / Hoverable / checkbox components.
struct TempCapturer : ComponentBase {
  int grants = 0;

  bool OnEvent(Event event) override {
    if (event.is_mouse() && event.mouse().motion == Mouse::Pressed) {
      CapturedMouse temporary = CaptureMouse(event);
      if (temporary) {
        ++grants;
      }
      // `temporary` is destroyed here and releases the lock.
    }
    // Never swallow: later siblings must still see the same event.
    return false;
  }

  Element OnRender() override { return text("temp-capturer"); }
};

// Holds a primary token and attempts to re-acquire on every move. The second
// grant must fail even though the requester is the same component.
struct ReCaptureProbe : ComponentBase {
  int moves = 0;
  bool second_grant_succeeded = true;
  CapturedMouse primary;

  bool OnEvent(Event event) override {
    if (!event.is_mouse()) {
      return true;
    }
    if (event.mouse().motion == Mouse::Pressed) {
      primary = CaptureMouse(event);
      return true;
    }
    if (event.mouse().motion == Mouse::Moved) {
      ++moves;
      CapturedMouse again = CaptureMouse(event);
      second_grant_succeeded = static_cast<bool>(again);
      return true;
    }
    return true;
  }

  Element OnRender() override { return text("recapture-probe"); }
};

// Component whose callback can observe and drive reentrant dispatches.
struct ReentrantProbe : ComponentBase {
  int mouse_events = 0;
  CapturedMouse token;
  std::function<void(Event)> hook;

  bool OnEvent(Event event) override {
    if (!event.is_mouse()) {
      return true;
    }
    ++mouse_events;
    if (event.mouse().motion == Mouse::Pressed) {
      token = CaptureMouse(event);
    }
    if (hook) {
      hook(event);
    }
    return true;
  }

  Element OnRender() override { return text("reentrant-probe"); }
};

// Drag rig used by the PostEvent/Loop replay. Coordinates are recorded exactly
// as delivered after the cursor-offset conversion.
struct DragRig : ComponentBase {
  int presses = 0;
  int moves = 0;
  int releases = 0;
  int press_x = 0;
  int divider_x = 1;
  std::vector<std::pair<int, int>> seen;
  CapturedMouse token;

  bool OnEvent(Event event) override {
    if (!event.is_mouse()) {
      return true;
    }
    seen.emplace_back(event.mouse().x, event.mouse().y);

    if (event.mouse().motion == Mouse::Pressed) {
      ++presses;
      press_x = event.mouse().x;
      token = CaptureMouse(event);
    } else if (event.mouse().motion == Mouse::Moved) {
      ++moves;
      // Delta-based drag: independent of the absolute origin offset.
      divider_x = 1 + (event.mouse().x - press_x);
    } else if (event.mouse().motion == Mouse::Released) {
      ++releases;
      // The owner decides when to release; no automatic release rule is added.
      token.reset();
    }
    return true;
  }

  Element OnRender() override { return text("drag-rig"); }
};

}  // namespace

// ---------------------------------------------------------------------------
// routing group
// ---------------------------------------------------------------------------

// A move that travels into an earlier sibling's swallowing rectangle is still
// delivered exclusively to the component that captured on press.
int case_routing_swallowed_sibling() {
  auto app = App::FixedSize(24, 6);
  auto root = std::make_shared<ComponentBase>();

  auto blocker = std::make_shared<Recorder>();
  blocker->capture_on_press = false;
  blocker->handled = false;          // press at x=1 falls through
  blocker->barrier_x = 5;            // eats moves with x >= 5
  blocker->barrier_result = true;

  auto drag = std::make_shared<Recorder>();
  root->Add(blocker);
  root->Add(drag);

  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(drag->token));
  TASK_CHECK(drag->press == 1);
  TASK_CHECK(blocker->press == 1);
  TASK_CHECK(blocker->mouse_events == 1);

  // Move deep inside the blocker's region (x=9 >= 5). Under root-first
  // dispatch the blocker would swallow this and break the drag.
  app.DispatchEvent(root, MouseAt(9, 1, Mouse::Moved));
  TASK_CHECK(drag->move == 1);
  TASK_CHECK(drag->last_x == 9);
  TASK_CHECK(blocker->move == 0);
  TASK_CHECK(blocker->mouse_events == 1);

  // Move far outside the original press rectangle as well.
  app.DispatchEvent(root, MouseAt(2, 4, Mouse::Moved));
  TASK_CHECK(drag->move == 2);
  TASK_CHECK(drag->last_y == 4);
  TASK_CHECK(blocker->mouse_events == 1);

  // Component token and App anonymous token share one exclusive lock.
  TASK_CHECK(!app.CaptureMouse());

  app.DispatchEvent(root, MouseAt(9, 1, Mouse::Released));
  TASK_CHECK(drag->release == 1);
  TASK_CHECK(blocker->release == 0);
  TASK_CHECK(blocker->mouse_events == 1);

  // The owner keeps the token until it releases it itself.
  TASK_CHECK(bool(drag->token));
  drag->token.reset();
  auto anonymous = app.CaptureMouse();
  TASK_CHECK(bool(anonymous));
  anonymous.reset();
  return 0;
}

// A captured owner returning false must not fall back to siblings; keyboard
// events still use the ordinary root dispatch.
int case_routing_false_and_keyboard_bypass() {
  auto app = App::FixedSize(20, 5);
  auto root = std::make_shared<ComponentBase>();

  auto keysink = std::make_shared<Recorder>();
  keysink->capture_on_press = false;
  keysink->key_handled = true;       // swallows keyboard events
  keysink->handled = false;          // press at x=1 propagates
  keysink->barrier_x = 5;
  keysink->barrier_result = true;

  auto owner = std::make_shared<Recorder>();
  auto tail = std::make_shared<Recorder>();
  tail->capture_on_press = false;

  root->Add(keysink);
  root->Add(owner);
  root->Add(tail);

  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(owner->token));
  TASK_CHECK(keysink->press == 1);
  TASK_CHECK(tail->mouse_events == 0);

  // From here on the owner reports "not handled". The event must still stop at
  // the owner and must not reach the earlier or later siblings.
  owner->handled = false;
  app.DispatchEvent(root, MouseAt(8, 1, Mouse::Moved));
  TASK_CHECK(owner->move == 1);
  TASK_CHECK(keysink->move == 0);
  TASK_CHECK(tail->mouse_events == 0);

  app.DispatchEvent(root, MouseAt(8, 1, Mouse::Released));
  TASK_CHECK(owner->release == 1);
  TASK_CHECK(keysink->release == 0);
  TASK_CHECK(tail->mouse_events == 0);

  // Keyboard bypasses the capture route and walks the root tree as before.
  app.DispatchEvent(root, Event::Character('k'));
  TASK_CHECK(keysink->key_events == 1);
  TASK_CHECK(owner->key_events == 0);
  TASK_CHECK(tail->key_events == 0);

  app.DispatchEvent(root, Event::ArrowDown);
  TASK_CHECK(keysink->key_events == 2);
  TASK_CHECK(owner->key_events == 0);
  TASK_CHECK(tail->key_events == 0);

  TASK_CHECK(bool(owner->token));
  owner->token.reset();
  return 0;
}

// The try-acquire-and-immediately-release temporary token pattern keeps
// working; re-acquisition while held fails even for the same component; direct
// tree dispatch without an App keeps the local token behavior.
int case_routing_temp_token_recapture_and_local() {
  auto app = App::FixedSize(20, 5);
  auto root = std::make_shared<ComponentBase>();

  auto temp = std::make_shared<TempCapturer>();
  auto probe = std::make_shared<ReCaptureProbe>();
  root->Add(temp);
  root->Add(probe);

  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(temp->grants == 1);
  TASK_CHECK(bool(probe->primary));
  // The temporary token was released within the same dispatch, so the probe
  // legitimately obtained the shared lock afterwards.
  TASK_CHECK(!app.CaptureMouse());

  app.DispatchEvent(root, MouseAt(4, 1, Mouse::Moved));
  TASK_CHECK(probe->moves == 1);
  TASK_CHECK(!probe->second_grant_succeeded);

  // Release, then the next press follows the normal root path and can capture.
  probe->primary.reset();
  auto anonymous = app.CaptureMouse();
  TASK_CHECK(bool(anonymous));
  TASK_CHECK(!app.CaptureMouse());
  anonymous.reset();

  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(temp->grants == 2);
  TASK_CHECK(bool(probe->primary));

  // Without an App and without a dispatch session, ComponentBase keeps its
  // historical component-local token (a non-null dummy lock).
  auto bare_root = std::make_shared<ComponentBase>();
  auto bare = std::make_shared<Recorder>();
  bare_root->Add(bare);
  Event local_event = MouseAt(1, 1, Mouse::Pressed);
  TASK_CHECK(local_event.screen_ == nullptr);
  bare_root->OnEvent(local_event);
  TASK_CHECK(bare->press == 1);
  TASK_CHECK(bool(bare->token));

  return 0;
}

// ---------------------------------------------------------------------------
// topology group
// ---------------------------------------------------------------------------

// Detaching the holder revokes the capture immediately even while its token is
// still alive; a late destruction of the old token cannot release a newer
// owner; DetachAllChildren invalidates as well.
int case_topology_detach_generation() {
  auto app = App::FixedSize(20, 5);
  auto root = std::make_shared<ComponentBase>();

  auto owner = std::make_shared<Recorder>();
  root->Add(owner);
  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(owner->token));

  owner->Detach();
  TASK_CHECK(owner->Parent() == nullptr);

  // The exclusive lock is available to an anonymous App token despite the old
  // component token still being held by `owner`.
  {
    auto free = app.CaptureMouse();
    TASK_CHECK(bool(free));
  }

  auto next = std::make_shared<Recorder>();
  root->Add(next);
  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(next->token));

  // Late release of the stale token must not unlock the newer capture.
  owner->token.reset();
  TASK_CHECK(!app.CaptureMouse());

  app.DispatchEvent(root, MouseAt(7, 1, Mouse::Moved));
  TASK_CHECK(next->move == 1);
  TASK_CHECK(next->last_x == 7);
  TASK_CHECK(owner->mouse_events == 1);  // only the original press

  // DetachAllChildren removes the current holder and revokes its capture.
  root->DetachAllChildren();
  TASK_CHECK(next->Parent() == nullptr);
  {
    auto free = app.CaptureMouse();
    TASK_CHECK(bool(free));
  }
  next->token.reset();
  return 0;
}

// Detaching an ancestor invalidates the descendant owner; keeping the subtree
// alive and re-hanging it cannot resurrect the old capture; a fresh press can
// capture again.
int case_topology_ancestor_detach_and_readd() {
  auto app = App::FixedSize(24, 6);
  auto root = std::make_shared<ComponentBase>();
  auto branch = std::make_shared<ComponentBase>();
  auto holder = std::make_shared<Recorder>();
  root->Add(branch);
  branch->Add(holder);

  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(holder->token));

  branch->Detach();  // ancestor detachment
  TASK_CHECK(branch->Parent() == nullptr);
  TASK_CHECK(holder->Parent() == branch.get());
  {
    auto anonymous = app.CaptureMouse();
    TASK_CHECK(bool(anonymous));
  }

  // Re-hang the same subtree.
  root->Add(branch);
  TASK_CHECK(branch->Parent() == root.get());

  // The old capture is dead: the move travels the ordinary root tree path and
  // reaches the holder through branch.
  app.DispatchEvent(root, MouseAt(6, 1, Mouse::Moved));
  TASK_CHECK(holder->move == 1);

  // A sibling added afterwards.
  auto sibling = std::make_shared<Recorder>();
  sibling->capture_on_press = false;
  root->Add(sibling);

  // A fresh press captures again (replacing the stale token).
  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(holder->token));
  TASK_CHECK(holder->press == 2);

  // Subsequent moves are exclusively routed to the holder again.
  app.DispatchEvent(root, MouseAt(8, 1, Mouse::Moved));
  TASK_CHECK(holder->move == 2);
  TASK_CHECK(sibling->mouse_events == 0);

  holder->token.reset();
  return 0;
}

// Add() re-parenting detaches the child first and revokes the capture; a
// dispatch against a different root also clears the previous capture.
int case_topology_add_reparent_and_root_switch() {
  auto app = App::FixedSize(24, 6);

  auto root1 = std::make_shared<ComponentBase>();
  auto root2 = std::make_shared<ComponentBase>();
  auto child = std::make_shared<Recorder>();
  root1->Add(child);

  app.DispatchEvent(root1, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(child->token));
  TASK_CHECK(child->mouse_events == 1);

  // Re-hang via Add: ComponentBase::Add calls child->Detach() first.
  root2->Add(child);
  TASK_CHECK(child->Parent() == root2.get());
  TASK_CHECK(root1->ChildCount() == 0);
  {
    auto anonymous = app.CaptureMouse();
    TASK_CHECK(bool(anonymous));
  }

  // Events delivered to the old root no longer reach the re-parented child.
  app.DispatchEvent(root1, MouseAt(5, 1, Mouse::Moved));
  TASK_CHECK(child->move == 0);
  TASK_CHECK(child->mouse_events == 1);

  // A different root in the next delivery revokes the old root's capture even
  // without a topology hook.
  auto root3 = std::make_shared<ComponentBase>();
  auto old_owner = std::make_shared<Recorder>();
  auto new_owner = std::make_shared<Recorder>();
  root3->Add(old_owner);
  auto root4 = std::make_shared<ComponentBase>();
  root4->Add(new_owner);

  app.DispatchEvent(root3, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(old_owner->token));
  TASK_CHECK(!app.CaptureMouse());

  app.DispatchEvent(root4, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(new_owner->token));
  TASK_CHECK(!app.CaptureMouse());

  // The stale token of the previous owner must not unlock the new capture.
  old_owner->token.reset();
  TASK_CHECK(!app.CaptureMouse());

  new_owner->token.reset();
  return 0;
}

// Two Apps keep independent exclusive locks and routing; a token saved beyond
// its App's lifetime is safe to destroy.
int case_topology_two_apps_and_late_token() {
  auto app_a = App::FixedSize(16, 4);
  auto app_b = App::FixedSize(16, 4);
  auto root_a = std::make_shared<ComponentBase>();
  auto root_b = std::make_shared<ComponentBase>();
  auto pa = std::make_shared<Recorder>();
  auto pb = std::make_shared<Recorder>();
  root_a->Add(pa);
  root_b->Add(pb);

  app_a.DispatchEvent(root_a, MouseAt(1, 1, Mouse::Pressed));
  app_b.DispatchEvent(root_b, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(pa->token));
  TASK_CHECK(bool(pb->token));
  TASK_CHECK(!app_a.CaptureMouse());
  TASK_CHECK(!app_b.CaptureMouse());

  app_a.DispatchEvent(root_a, MouseAt(6, 1, Mouse::Moved));
  app_b.DispatchEvent(root_b, MouseAt(3, 1, Mouse::Moved));
  TASK_CHECK(pa->move == 1);
  TASK_CHECK(pa->last_x == 6);
  TASK_CHECK(pb->move == 1);
  TASK_CHECK(pb->last_x == 3);
  TASK_CHECK(pa->mouse_events == 2);
  TASK_CHECK(pb->mouse_events == 2);

  // App A traffic never touches App B's component and vice versa.
  app_a.DispatchEvent(root_a, MouseAt(2, 1, Mouse::Released));
  app_b.DispatchEvent(root_b, MouseAt(4, 1, Mouse::Released));
  TASK_CHECK(pa->release == 1);
  TASK_CHECK(pb->release == 1);

  // App destroyed first, externally saved component token released later.
  CapturedMouse late_token;
  {
    auto short_app = App::FixedSize(10, 3);
    auto short_root = std::make_shared<ComponentBase>();
    auto short_owner = std::make_shared<Recorder>();
    short_root->Add(short_owner);
    short_app.DispatchEvent(short_root, MouseAt(1, 1, Mouse::Pressed));
    TASK_CHECK(bool(short_owner->token));
    late_token = std::move(short_owner->token);
  }
  // The App and its tree are gone here; destroying the token must be safe and
  // must not touch freed App state.
  late_token.reset();
  TASK_CHECK(true);

  pa->token.reset();
  pb->token.reset();
  return 0;
}

// ---------------------------------------------------------------------------
// reentrant group
// ---------------------------------------------------------------------------

// A callback detaches its own branch and drops its references, re-enters
// DispatchEvent so another component captures, and later destroys the old
// token. The receiver stays alive for the whole OnEvent via the routing
// keep-alive and is released afterwards; the old token cannot unlock the new
// capture.
int case_reentrant_self_delete() {
  CaseFailures bag;

  auto app = App::FixedSize(20, 5);
  auto root = std::make_shared<ComponentBase>();
  auto branch = std::make_shared<ComponentBase>();
  auto self = std::make_shared<ReentrantProbe>();
  branch->Add(self);
  root->Add(branch);

  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(self->token));

  auto next = std::make_shared<Recorder>();
  next->capture_on_press = true;
  root->Add(next);

  std::weak_ptr<ReentrantProbe> weak_self = self;

  self->hook = [&](Event event) {
    if (event.mouse().motion != Mouse::Moved) {
      return;
    }

    auto old_token = std::move(self->token);
    branch->Detach();          // topology invalidates the capture eagerly
    self.reset();              // drop the test's strong reference
    branch.reset();            // drop the branch; its teardown detaches self

    // The routing layer keeps the current receiver alive until OnEvent returns.
    ACHECK(bag, !weak_self.expired());

    // Reentrant synchronous delivery against the same root finds a new owner.
    app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
    ACHECK(bag, bool(next->token));

    // Late destruction of the old (stale-generation) token preserves the new
    // capture.
    old_token.reset();
    ACHECK(bag, !app.CaptureMouse());
  };

  app.DispatchEvent(root, MouseAt(9, 1, Mouse::Moved));

  TASK_CHECK(!bag.failed);
  TASK_CHECK(weak_self.expired());  // no strong-reference leak by the App
  TASK_CHECK(next->press == 1);
  TASK_CHECK(next->move == 0);      // the outer move never reached `next`
  TASK_CHECK(next->mouse_events == 1);

  next->token.reset();
  return bag.failed ? 1 : 0;
}

// Releasing the token inside the callback and re-entering against another root
// lets a different component capture; the current event is not re-dispatched.
int case_reentrant_release_and_nested_root() {
  CaseFailures bag;

  auto app = App::FixedSize(20, 5);
  auto root = std::make_shared<ComponentBase>();
  auto root2 = std::make_shared<ComponentBase>();
  auto owner = std::make_shared<ReentrantProbe>();
  auto other = std::make_shared<Recorder>();
  other->capture_on_press = true;
  root->Add(owner);
  root2->Add(other);

  app.DispatchEvent(root, MouseAt(1, 1, Mouse::Pressed));
  TASK_CHECK(bool(owner->token));

  owner->hook = [&](Event event) {
    if (event.mouse().motion != Mouse::Moved) {
      return;
    }
    owner->token.reset();  // owner releases inside its own callback

    // Reentrant dispatch on a different root; the released lock is free.
    app.DispatchEvent(root2, MouseAt(3, 1, Mouse::Pressed));
    ACHECK(bag, bool(other->token));
  };

  app.DispatchEvent(root, MouseAt(5, 1, Mouse::Moved));

  TASK_CHECK(!bag.failed);
  TASK_CHECK(owner->mouse_events == 2);  // press + move, both only to owner
  TASK_CHECK(other->press == 1);
  TASK_CHECK(other->mouse_events == 1);  // only the nested press
  TASK_CHECK(!bool(owner->token));        // released in the callback

  other->token.reset();
  return bag.failed ? 1 : 0;
}

// Full production path: events posted with PostEvent are processed by a real
// Loop::RunOnce, go through the same holder routing after exactly one cursor
// offset conversion, and drive the drag rig to its final state.
int case_post_event_loop_replay() {
  auto app = App::FixedSize(30, 8);
  auto root = std::make_shared<ComponentBase>();

  auto blocker = std::make_shared<Recorder>();
  blocker->capture_on_press = false;
  blocker->key_handled = false;
  blocker->handled = false;        // press at delivered x=1 propagates
  blocker->barrier_x = 5;          // would swallow a delivered move at x>=5
  blocker->barrier_result = true;

  auto rig = std::make_shared<DragRig>();
  root->Add(blocker);
  root->Add(rig);

  // Pin the cursor-origin offset so the HandleTask conversion is deterministic.
  app.PostEvent(Event::CursorPosition("", 3, 4));

  // Terminal-style coordinates: desired delivered coordinates are
  // press (1,1), move (7,1), release (7,1); subtract the (3,4) offset once.
  app.PostEvent(MouseAt(4, 5, Mouse::Pressed));
  app.PostEvent(MouseAt(10, 5, Mouse::Moved));
  app.PostEvent(MouseAt(10, 5, Mouse::Released));

  // The Loop installs terminal hooks and draws; redirect its chatter to
  // /dev/null so the driver's report stays free of escape/NUL bytes. The test
  // assertions below run after the original stdout fd is restored. Flush the
  // driver's already-printed report first: macOS stdio keeps stdout buffered
  // when it is a file/pipe, and changing fd 1 underneath it must not lose the
  // earlier CASE/GROUP lines.
  fflush(stdout);
  const int saved_stdout = dup(STDOUT_FILENO);
  const int saved_stdin = dup(STDIN_FILENO);
  int null_out = open("/dev/null", O_WRONLY);
  int null_in = open("/dev/null", O_RDONLY);
  TASK_CHECK(saved_stdout >= 0);
  TASK_CHECK(saved_stdin >= 0);
  TASK_CHECK(null_out >= 0);
  TASK_CHECK(null_in >= 0);
  if (null_out >= 0) {
    dup2(null_out, STDOUT_FILENO);
  }
  if (null_in >= 0) {
    dup2(null_in, STDIN_FILENO);
  }

  {
    Loop loop(&app, root);
    loop.RunOnce();
  }

  if (null_out >= 0) {
    dup2(saved_stdout, STDOUT_FILENO);
  }
  if (null_in >= 0) {
    dup2(saved_stdin, STDIN_FILENO);
  }
  if (null_out >= 0) {
    close(null_out);
  }
  if (null_in >= 0) {
    close(null_in);
  }
  close(saved_stdout);
  close(saved_stdin);

  TASK_CHECK(rig->presses == 1);
  TASK_CHECK(rig->moves == 1);
  TASK_CHECK(rig->releases == 1);
  TASK_CHECK(rig->seen.size() == 3);
  TASK_CHECK(rig->seen[0] == std::make_pair(1, 1));
  TASK_CHECK(rig->seen[1] == std::make_pair(7, 1));
  TASK_CHECK(rig->seen[2] == std::make_pair(7, 1));
  TASK_CHECK(rig->divider_x == 7);
  TASK_CHECK(!bool(rig->token));  // released on the release event

  // The earlier sibling evaluated only the press; the move never reached it.
  TASK_CHECK(blocker->mouse_events == 1);
  TASK_CHECK(blocker->press == 1);
  TASK_CHECK(blocker->move == 0);
  TASK_CHECK(blocker->release == 0);

  return 0;
}

// ---------------------------------------------------------------------------
// task_cases registration (consumed by task_support/driver.c)
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    {"routing", "swallowed_sibling", case_routing_swallowed_sibling},
    {"routing", "false_and_keyboard_bypass",
     case_routing_false_and_keyboard_bypass},
    {"routing", "temp_token_recapture_and_local",
     case_routing_temp_token_recapture_and_local},
    {"topology", "detach_generation", case_topology_detach_generation},
    {"topology", "ancestor_detach_readd",
     case_topology_ancestor_detach_and_readd},
    {"topology", "add_reparent_root_switch",
     case_topology_add_reparent_and_root_switch},
    {"topology", "two_apps_and_late_token",
     case_topology_two_apps_and_late_token},
    {"reentrant", "self_delete_nested", case_reentrant_self_delete},
    {"reentrant", "release_and_nested_root",
     case_reentrant_release_and_nested_root},
    {"reentrant", "post_event_loop_replay", case_post_event_loop_replay},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
