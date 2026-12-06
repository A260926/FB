// Copyright 2026 Arthur Sonzogni. All rights reserved.
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.
#ifndef FTXUI_DOM_SPATIAL_REGISTRY_HPP
#define FTXUI_DOM_SPATIAL_REGISTRY_HPP

#include <cstddef>  // for size_t
#include <cstdint>  // for uintptr_t
#include <utility>  // for move
#include <vector>   // for vector

#include "ftxui/dom/node.hpp"      // for Node
#include "ftxui/screen/box.hpp"    // for Box
#include "ftxui/screen/screen.hpp" // for Screen

namespace ftxui {

// Tracks the components actually drawn during a single Render(screen, node)
// call, together with the visible (stencil-clipped) part of their bounding box.
//
// While a render is in progress, SpatialNode elements produced by
// ComponentBase::Render() register the component they wrap as their element
// tree is drawn. Components whose subtree is never drawn (hidden Maybe,
// unselected Tab, inactive Modal branch) never register, and boxes are clipped
// against the screen stencil, so components fully clipped by a frame are
// excluded as well.
class SpatialRegistry {
 public:
  struct Entry {
    uintptr_t component = 0;
    Box box;
  };

  SpatialRegistry() = default;
  SpatialRegistry(const SpatialRegistry&) = delete;
  SpatialRegistry& operator=(const SpatialRegistry&) = delete;

  void Register(uintptr_t component, Box box) {
    entries_.push_back(Entry{component, box});
  }

  const std::vector<Entry>& entries() const { return entries_; }

  // Registry of the Render() call currently in progress on this thread.
  static SpatialRegistry*& Active() {
    static thread_local SpatialRegistry* active = nullptr;
    return active;
  }

  // Entries recorded by the most recent complete Render() call on this thread.
  // Spatial navigation reads these between two renders, so it never has to
  // trigger a render of its own.
  static void SetLast(std::vector<Entry> entries) {
    LastEntries() = std::move(entries);
  }
  static const std::vector<Entry>& GetLast() { return LastEntries(); }

  // DOM element used internally to record a drawn component. It is installed
  // by ComponentBase::Render() and never appears in the public API.
  class Tracker : public Node {
   public:
    Tracker(Element child, uintptr_t component)
        : Node({std::move(child)}), component_(component) {}

    void SetBox(Box box) override {
      Node::SetBox(box);
      children_[0]->SetBox(box);
    }

    void Render(Screen& screen) override {
      if (SpatialRegistry* registry = SpatialRegistry::Active()) {
        registry->Register(component_,
                           Box::Intersection(box_, screen.stencil));
      }
      Node::Render(screen);
    }

   private:
    uintptr_t component_;
  };

 private:
  static std::vector<Entry>& LastEntries() {
    static thread_local std::vector<Entry> last;
    return last;
  }

  std::vector<Entry> entries_;
};

}  // namespace ftxui

#endif /* end of include guard: FTXUI_DOM_SPATIAL_REGISTRY_HPP */
