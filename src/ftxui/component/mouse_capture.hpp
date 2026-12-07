// Copyright 2026 Arthur Sonzogni. All rights reserved.
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.
//
// Internal machinery behind App-owned mouse capture routing. This header is
// shared by src/ftxui/component/app.cpp and src/ftxui/component/component.cpp
// and is NOT part of the public FTXUI API.
#ifndef FTXUI_COMPONENT_MOUSE_CAPTURE_HPP
#define FTXUI_COMPONENT_MOUSE_CAPTURE_HPP

#include <cstdint>  // for uint64_t
#include <memory>   // for shared_ptr, make_unique, unique_ptr

#include "ftxui/component/captured_mouse.hpp"  // for CapturedMouseInterface
#include "ftxui/component/component_base.hpp"   // for Component, ComponentBase

namespace ftxui {

// Shared exclusive mouse-capture state. There is exactly one hub per App.
//
// Every outstanding CapturedMouse token keeps a shared_ptr to the hub, so a
// token whose App has already been destroyed stays valid and its destructor
// never touches freed App state.
struct MouseCaptureHub {
  // Whether the single exclusive capture lock is currently held.
  bool occupied = false;

  // Monotonic generation. Bumped on every grant and every forced revocation.
  // A token releases the lock only when its own generation is still current,
  // so a token invalidated by a topology change or a newer owner can never
  // release the newer capture when it is destroyed late.
  std::uint64_t generation = 0;

  // Component receiving routed mouse events. nullptr for an anonymous
  // App::CaptureMouse() token or when no component owns the capture.
  ComponentBase* owner = nullptr;

  // Root the owning dispatch was delivered against. Used to revoke the old
  // capture when a later DispatchEvent/Loop delivery uses a different root.
  ComponentBase* capture_root = nullptr;

  // Try to take the exclusive lock for |new_owner| (nullptr for an anonymous
  // App token). Returns the token generation, or 0 when the lock is held.
  std::uint64_t Grant(ComponentBase* new_owner, ComponentBase* root) {
    if (occupied) {
      return 0;
    }
    occupied = true;
    owner = new_owner;
    capture_root = root;
    return ++generation;
  }

  // Forcibly revoke the current capture (tree topology change, root switch).
  // Tokens already handed out keep their stale generation and become no-ops
  // when destroyed.
  void Revoke() {
    occupied = false;
    owner = nullptr;
    capture_root = nullptr;
    ++generation;
  }

  // Release the lock on behalf of a token carrying |token_generation|.
  void Release(std::uint64_t token_generation) {
    if (generation != token_generation) {
      return;
    }
    occupied = false;
    owner = nullptr;
    capture_root = nullptr;
  }
};

// CapturedMouse implementation backed by a MouseCaptureHub generation.
class MouseCaptureToken final : public CapturedMouseInterface {
 public:
  MouseCaptureToken(std::shared_ptr<MouseCaptureHub> hub,
                    std::uint64_t generation)
      : hub_(std::move(hub)), generation_(generation) {}

  ~MouseCaptureToken() override { hub_->Release(generation_); }

  MouseCaptureToken(const MouseCaptureToken&) = delete;
  MouseCaptureToken(MouseCaptureToken&&) = delete;
  MouseCaptureToken& operator=(const MouseCaptureToken&) = delete;
  MouseCaptureToken& operator=(MouseCaptureToken&&) = delete;

 private:
  std::shared_ptr<MouseCaptureHub> hub_;
  std::uint64_t generation_;
};

// Per-dispatch context carried by the Event copies produced while an App
// delivers an event. It binds a ComponentBase::CaptureMouse(event) call to
// the exact App dispatch and root it was made in.
struct MouseDispatchSession {
  std::shared_ptr<MouseCaptureHub> hub;
  ComponentBase* root = nullptr;
};

// True when |node| is |root| or one of its descendants by following parent
// links.
inline bool IsComponentInTree(const ComponentBase* node,
                              const ComponentBase* root) {
  for (const ComponentBase* current = node; current != nullptr;
       current = current->Parent()) {
    if (current == root) {
      return true;
    }
  }
  return false;
}

// Locate the shared_ptr that owns |target| inside the tree rooted at |node|.
// The returned copy keeps the receiver alive until the ongoing OnEvent returns,
// even if the callback detaches its own branch and drops every other reference.
inline Component FindComponentKeepAlive(const Component& node,
                                         ComponentBase* target) {
  if (!node) {
    return nullptr;
  }
  if (node.get() == target) {
    return node;
  }
  for (size_t i = 0; i < node->ChildCount(); ++i) {
    Component found = FindComponentKeepAlive(node->ChildAt(i), target);
    if (found) {
      return found;
    }
  }
  return nullptr;
}

}  // namespace ftxui

#endif  // FTXUI_COMPONENT_MOUSE_CAPTURE_HPP
