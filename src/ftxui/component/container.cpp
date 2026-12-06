// Copyright 2020 Arthur Sonzogni. All rights reserved.
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.
#include <algorithm>  // for max, min
#include <cstddef>    // for size_t
#include <cstdint>    // for uintptr_t
#include <cstdlib>    // for abs
#include <memory>  // for make_shared, __shared_ptr_access, allocator, shared_ptr, allocator_traits<>::value_type
#include <unordered_map>  // for unordered_map
#include <utility>  // for move
#include <vector>   // for vector

#include "ftxui/component/component.hpp"  // for Horizontal, Vertical, Tab
#include "ftxui/component/component_base.hpp"  // for Components, Component, ComponentBase
#include "ftxui/component/event.hpp"  // for Event, Event::Tab, Event::TabReverse, Event::ArrowDown, Event::ArrowLeft, Event::ArrowRight, Event::ArrowUp, Event::ArrowDownAlt, Event::ArrowLeftAlt, Event::ArrowRightAlt, Event::ArrowUpAlt, Event::End, Event::Home, Event::PageDown, Event::PageUp
#include "ftxui/component/mouse.hpp"  // for Mouse, Mouse::WheelDown, Mouse::WheelUp
#include "ftxui/dom/elements.hpp"  // for text, Elements, operator|, reflect, Element, hbox, vbox
#include "ftxui/dom/spatial_registry.hpp"  // for SpatialRegistry
#include "ftxui/screen/box.hpp"  // for Box

namespace ftxui {

namespace {
// Marker for components drawing only their active child, like Container::Tab.
// Their inactive branches must not enter spatial navigation, even when they
// are still drawn (the background of a Modal for instance).
class IExclusiveBranch {
 public:
  virtual ~IExclusiveBranch() = default;
  virtual Component ExclusiveActiveChild() = 0;
};
}  // namespace

class ContainerBase : public ComponentBase {
 public:
  ContainerBase(Components children, int* selector)
      : selector_(selector ? selector : &selected_) {
    for (Component& child : children) {
      Add(std::move(child));
    }
  }

  // Component override.
  bool OnEvent(Event event) override {
    if (event.is_mouse()) {
      return OnMouseEvent(event);
    }

    if (!Focused()) {
      return false;
    }

    if (ActiveChild() && ActiveChild()->OnEvent(event)) {
      return true;
    }

    return EventHandler(event);
  }

  Component ActiveChild() override {
    if (children().empty()) {
      return nullptr;
    }

    return children()[static_cast<size_t>(*selector_) % children().size()];
  }

  void SetActiveChild(ComponentBase* child) override {
    for (size_t i = 0; i < children().size(); ++i) {
      if (children()[i].get() == child) {
        *selector_ = static_cast<int>(i);
        return;
      }
    }
  }

 protected:
  // Handlers
  virtual bool EventHandler(Event /*unused*/) { return false; }  // NOLINT

  virtual bool OnMouseEvent(Event event) {
    return ComponentBase::OnEvent(std::move(event));
  }

  int selected_ = 0;
  int* selector_ = nullptr;

  void EnsureFocusableSelection() {
    if (!children().empty() && !ActiveChild()->Focusable()) {
      MoveSelectorWrap(+1);
    }
  }

  void MoveSelector(int dir) {
    for (int i = *selector_ + dir; i >= 0 && i < int(children().size());
         i += dir) {
      if (children()[i]->Focusable()) {
        *selector_ = i;
        return;
      }
    }
  }

  void MoveSelectorWrap(int dir) {
    if (children().empty()) {
      return;
    }
    for (size_t offset = 1; offset < children().size(); ++offset) {
      const size_t i =
          (*selector_ + offset * dir + children().size()) % children().size();
      if (children()[i]->Focusable()) {
        *selector_ = int(i);
        return;
      }
    }
  }
};

class VerticalContainer : public ContainerBase {
 public:
  VerticalContainer(Components children, int* selector)
      : ContainerBase(std::move(children), selector) {
    EnsureFocusableSelection();
  }

  Element OnRender() override {
    EnsureFocusableSelection();
    Elements elements;
    elements.reserve(children().size());
    for (auto& it : children()) {
      elements.push_back(it->Render());
    }
    if (elements.empty()) {
      return text("Empty container") | reflect(box_);
    }
    return vbox(std::move(elements)) | reflect(box_);
  }

  bool EventHandler(Event event) override {
    const int old_selected = *selector_;
    if (event == Event::ArrowUp || event == Event::Character('k')) {
      MoveSelector(-1);
    }
    if (event == Event::ArrowDown || event == Event::Character('j')) {
      MoveSelector(+1);
    }
    if (event == Event::PageUp) {
      for (int i = 0; i < box_.y_max - box_.y_min; ++i) {
        MoveSelector(-1);
      }
    }
    if (event == Event::PageDown) {
      for (int i = 0; i < box_.y_max - box_.y_min; ++i) {
        MoveSelector(1);
      }
    }
    if (event == Event::Home) {
      for (size_t i = 0; i < children().size(); ++i) {
        MoveSelector(-1);
      }
    }
    if (event == Event::End) {
      for (size_t i = 0; i < children().size(); ++i) {
        MoveSelector(1);
      }
    }
    if (event == Event::Tab) {
      MoveSelectorWrap(+1);
    }
    if (event == Event::TabReverse) {
      MoveSelectorWrap(-1);
    }

    *selector_ = std::max(0, std::min(int(children().size()) - 1, *selector_));
    return old_selected != *selector_;
  }

  bool OnMouseEvent(Event event) override {
    if (ContainerBase::OnMouseEvent(event)) {
      return true;
    }

    if (event.mouse().button != Mouse::WheelUp &&
        event.mouse().button != Mouse::WheelDown) {
      return false;
    }

    if (!box_.Contain(event.mouse().x, event.mouse().y)) {
      return false;
    }

    const int old_selected = *selector_;
    if (event.mouse().button == Mouse::WheelUp) {
      MoveSelector(-1);
    }
    if (event.mouse().button == Mouse::WheelDown) {
      MoveSelector(+1);
    }
    *selector_ = std::max(0, std::min(int(children().size()) - 1, *selector_));

    return old_selected != *selector_;
  }

  Box box_;
};

class HorizontalContainer : public ContainerBase {
 public:
  HorizontalContainer(Components children, int* selector)
      : ContainerBase(std::move(children), selector) {
    EnsureFocusableSelection();
  }

  Element OnRender() override {
    EnsureFocusableSelection();
    Elements elements;
    elements.reserve(children().size());
    for (auto& it : children()) {
      elements.push_back(it->Render());
    }
    if (elements.empty()) {
      return text("Empty container");
    }
    return hbox(std::move(elements));
  }

  bool EventHandler(Event event) override {
    const int old_selected = *selector_;
    if (event == Event::ArrowLeft || event == Event::Character('h')) {
      MoveSelector(-1);
    }
    if (event == Event::ArrowRight || event == Event::Character('l')) {
      MoveSelector(+1);
    }
    if (event == Event::Tab) {
      MoveSelectorWrap(+1);
    }
    if (event == Event::TabReverse) {
      MoveSelectorWrap(-1);
    }

    *selector_ = std::max(0, std::min(int(children().size()) - 1, *selector_));
    return old_selected != *selector_;
  }
};

class TabContainer : public ContainerBase, public IExclusiveBranch {
 public:
  using ContainerBase::ContainerBase;

  Element OnRender() override {
    const Component active_child = ActiveChild();
    if (active_child) {
      return active_child->Render();
    }
    return text("Empty container");
  }

  bool Focusable() const override {
    if (children().empty()) {
      return false;
    }
    return children()[size_t(*selector_) % children().size()]->Focusable();
  }

  bool OnMouseEvent(Event event) override {
    return ActiveChild() && ActiveChild()->OnEvent(event);
  }

  Component ExclusiveActiveChild() override { return ActiveChild(); }
};

class StackedContainer : public ContainerBase {
 public:
  explicit StackedContainer(Components children)
      : ContainerBase(std::move(children), nullptr) {}

 private:
  Element OnRender() final {
    Elements elements;
    for (auto& child : children()) {
      elements.push_back(child->Render());
    }
    // Reverse the order of the elements.
    std::reverse(elements.begin(), elements.end());  // NOLINT
    return dbox(std::move(elements));
  }

  bool Focusable() const final {
    for (const auto& child : children()) {
      if (child->Focusable()) {
        return true;
      }
    }
    return false;
  }

  Component ActiveChild() final {
    if (children().empty()) {
      return nullptr;
    }
    return children()[0];
  }

  void SetActiveChild(ComponentBase* child) final {
    if (children().empty()) {
      return;
    }

    // Find `child` and put it at the beginning without change the order of the
    // other children.
    auto it =
        std::find_if(children().begin(), children().end(),  // NOLINT
                     [child](const Component& c) { return c.get() == child; });
    if (it == children().end()) {
      return;
    }
    std::rotate(children().begin(), it, it + 1);
  }

  bool OnEvent(Event event) final {
    for (auto& child : children()) {
      if (child->OnEvent(event)) {
        return true;
      }
    }
    return false;
  }
};

// A navigation domain keeping its child's layout. Focus moves to the
// focusable leaf whose box, recorded during the last render, is geometrically
// in the requested direction. The component tree order is only used to break
// ties, never as a coordinate.
class SpatialContainer : public ComponentBase {
 public:
  explicit SpatialContainer(Component child) { Add(std::move(child)); }

  Element OnRender() override {
    rendered_ = true;
    return ComponentBase::OnRender();
  }

  bool OnEvent(Event event) override {
    if (event.is_mouse()) {
      return ComponentBase::OnEvent(std::move(event));
    }

    const Direction direction = DirectionOf(event);
    if (direction == Direction::None) {
      return ComponentBase::OnEvent(event);
    }

    // Plain arrows are first offered to the child: inputs and inner
    // containers get to consume them. Alt+arrows bypass them so that an
    // index-based inner container cannot swallow the spatial command.
    if (!IsAltArrow(event)) {
      if (ComponentBase::OnEvent(event)) {
        return true;
      }
    }

    if (!Focused()) {
      return false;
    }
    return Navigate(direction);
  }

 private:
  enum class Direction { None, Up, Down, Left, Right };

  static Direction DirectionOf(const Event& event) {
    if (event == Event::ArrowUp || event == Event::ArrowUpAlt) {
      return Direction::Up;
    }
    if (event == Event::ArrowDown || event == Event::ArrowDownAlt) {
      return Direction::Down;
    }
    if (event == Event::ArrowLeft || event == Event::ArrowLeftAlt) {
      return Direction::Left;
    }
    if (event == Event::ArrowRight || event == Event::ArrowRightAlt) {
      return Direction::Right;
    }
    return Direction::None;
  }

  static bool IsAltArrow(const Event& event) {
    return event == Event::ArrowUpAlt || event == Event::ArrowDownAlt ||
           event == Event::ArrowLeftAlt || event == Event::ArrowRightAlt;
  }

  struct Candidate {
    ComponentBase* component;
    Box box;
    size_t order;
  };

  // Recursive preorder walk. Only the deepest focusable components -- the
  // ones without any focusable descendant -- are candidates, and only when
  // they were drawn with a visible box during the last render.
  void CollectCandidates(
      ComponentBase* node,
      const std::unordered_map<uintptr_t, Box>& drawn,
      std::vector<Candidate>& candidates) {
    // Tab-like components only expose their active branch. The other
    // branches (e.g. the background of a Modal) may still be drawn, but they
    // cannot receive navigation.
    if (auto* exclusive = dynamic_cast<IExclusiveBranch*>(node)) {
      const Component active = exclusive->ExclusiveActiveChild();
      if (active) {
        CollectCandidates(active.get(), drawn, candidates);
      }
      return;
    }

    bool has_focusable_child = false;
    for (size_t i = 0; i < node->ChildCount(); ++i) {
      const Component& child = node->ChildAt(i);
      if (child->Focusable()) {
        has_focusable_child = true;
      }
    }

    if (node->Focusable() && !has_focusable_child) {
      const auto it = drawn.find(reinterpret_cast<uintptr_t>(node));
      if (it != drawn.end()) {
        candidates.push_back(
            Candidate{node, it->second, candidates.size()});
      }
    }

    for (size_t i = 0; i < node->ChildCount(); ++i) {
      CollectCandidates(node->ChildAt(i).get(), drawn, candidates);
    }
  }

  bool Navigate(Direction direction) {
    // The first render of this navigation domain has not completed yet: keep
    // the focus unchanged. Without a render there is no usable geometry.
    if (!rendered_) {
      return false;
    }

    const std::vector<SpatialRegistry::Entry>& entries =
        SpatialRegistry::GetLast();

    // Geometry of the components actually drawn, clipped to the visible
    // stencil. Fully clipped components have an empty box and are dropped.
    std::unordered_map<uintptr_t, Box> drawn;
    drawn.reserve(entries.size());
    for (const SpatialRegistry::Entry& entry : entries) {
      if (!entry.box.IsEmpty()) {
        drawn[entry.component] = entry.box;
      }
    }

    std::vector<Candidate> candidates;
    CollectCandidates(this, drawn, candidates);
    if (candidates.empty()) {
      return false;
    }

    // The current focus is the leaf at the end of the ActiveChild chain.
    ComponentBase* focused = this;
    while (Component active = focused->ActiveChild()) {
      focused = active.get();
    }
    const auto current_it =
        std::find_if(candidates.begin(), candidates.end(),
                     [&](const Candidate& c) {
                       return c.component == focused;
                     });
    if (current_it == candidates.end()) {
      return false;
    }
    const Box current = current_it->box;

    const bool horizontal = direction == Direction::Left ||
                            direction == Direction::Right;
    const bool forward = direction == Direction::Right ||
                         direction == Direction::Down;

    const Candidate* best = nullptr;
    int best_edge_gap = 0;
    int best_cross_distance = 0;
    for (const Candidate& candidate : candidates) {
      if (candidate.component == focused) {
        continue;
      }
      const Box target = candidate.box;

      // Projections on the axis perpendicular to the movement must intersect.
      if (horizontal) {
        if (std::max(current.y_min, target.y_min) >
            std::min(current.y_max, target.y_max)) {
          continue;
        }
      } else {
        if (std::max(current.x_min, target.x_min) >
            std::min(current.x_max, target.x_max)) {
          continue;
        }
      }

      // Strict half-plane from the current center, expressed as a
      // non-negative gap between the facing edges along the movement axis.
      int edge_gap;
      int cross_distance;
      if (horizontal) {
        edge_gap = forward ? target.x_min - current.x_max
                           : current.x_min - target.x_max;
        if (edge_gap < 0) {
          continue;
        }
        // Doubled center distance, so no fractional coordinates.
        cross_distance = std::abs(
            (target.y_min + target.y_max) - (current.y_min + current.y_max));
      } else {
        edge_gap = forward ? target.y_min - current.y_max
                           : current.y_min - target.y_max;
        if (edge_gap < 0) {
          continue;
        }
        cross_distance = std::abs(
            (target.x_min + target.x_max) - (current.x_min + current.x_max));
      }

      // Ordering: edge gap, then perpendicular center distance, then tree
      // preorder. The reverse move follows the same symmetric rules.
      if (!best || edge_gap < best_edge_gap ||
          (edge_gap == best_edge_gap &&
           (cross_distance < best_cross_distance ||
            (cross_distance == best_cross_distance &&
             candidate.order < best->order)))) {
        best = &candidate;
        best_edge_gap = edge_gap;
        best_cross_distance = cross_distance;
      }
    }

    if (!best) {
      return false;
    }

    // Reconfigure every ancestor, including nested panels, to the new focus.
    best->component->TakeFocus();
    return true;
  }

  bool rendered_ = false;
};

namespace Container {

/// @brief A list of components, drawn one by one vertically and navigated
/// vertically using up/down arrow key or 'j'/'k' keys.
/// @param children the list of components.
/// @ingroup component
/// @see ContainerBase
///
/// ### Example
///
/// ```cpp
/// auto container = Container::Vertical({
///   children_1,
///   children_2,
///   children_3,
///   children_4,
/// });
/// ```
Component Vertical(Components children) {
  return Vertical(std::move(children), nullptr);
}

/// @brief A list of components, drawn one by one vertically and navigated
/// vertically using up/down arrow key or 'j'/'k' keys.
/// This is useful for implementing a Menu for instance.
/// @param children the list of components.
/// @param selector A reference to the index of the selected children.
/// @ingroup component
/// @see ContainerBase
///
/// ### Example
///
/// ```cpp
/// int selected_children = 2;
/// auto container = Container::Vertical({
///   children_1,
///   children_2,
///   children_3,
///   children_4,
/// }, &selected_children);
/// ```
Component Vertical(Components children, int* selector) {
  return std::make_shared<VerticalContainer>(std::move(children), selector);
}

/// @brief A list of components, drawn one by one horizontally and navigated
/// horizontally using left/right arrow key or 'h'/'l' keys.
/// @param children the list of components.
/// @ingroup component
/// @see ContainerBase
///
/// ### Example
///
/// ```cpp
/// auto container = Container::Horizontal({
///   children_1,
///   children_2,
///   children_3,
///   children_4,
/// });
/// ```
Component Horizontal(Components children) {
  return Horizontal(std::move(children), nullptr);
}

/// @brief A list of components, drawn one by one horizontally and navigated
/// horizontally using left/right arrow key or 'h'/'l' keys.
/// @param children the list of components.
/// @param selector A reference to the index of the selected children.
/// @ingroup component
/// @see ContainerBase
///
/// ### Example
///
/// ```cpp
/// int selected_children = 2;
/// auto container = Container::Horizontal({
///   children_1,
///   children_2,
///   children_3,
///   children_4,
/// }, selected_children);
/// ```
Component Horizontal(Components children, int* selector) {
  return std::make_shared<HorizontalContainer>(std::move(children), selector);
}

/// @brief A list of components, where only one is drawn and interacted with at
/// a time. The |selector| gives the index of the selected component. This is
/// useful to implement tabs.
/// @param children The list of components.
/// @param selector The index of the drawn children.
/// @ingroup component
/// @see ContainerBase
///
/// ### Example
///
/// ```cpp
/// int tab_drawn = 0;
/// auto container = Container::Tab({
///   children_1,
///   children_2,
///   children_3,
///   children_4,
/// }, &tab_drawn);
/// ```
Component Tab(Components children, int* selector) {
  return std::make_shared<TabContainer>(std::move(children), selector);
}

/// @brief A list of components to be stacked on top of each other.
/// Events are propagated to the first component, then the second if not
/// handled, etc.
/// The components are drawn in the reverse order they are given.
/// When a component take focus, it is put at the front, without changing the
/// relative order of the other elements.
///
/// This should be used with the `Window` component.
///
/// @param children The list of components.
/// @ingroup component
/// @see Window
///
/// ### Example
///
/// ```cpp
/// auto container = Container::Stacked({
///   children_1,
///   children_2,
///   children_3,
///   children_4,
/// });
/// ```
Component Stacked(Components children) {
  return std::make_shared<StackedContainer>(std::move(children));
}

/// @brief Keep |child|'s layout while navigating its focusable components by
/// screen position instead of tree order.
///
/// The geometry used for navigation is the one recorded by the most recent
/// Render(screen, component->Render()) call: no control or rectangle needs to
/// be registered manually, and navigation never triggers an extra render.
///
/// Plain arrow keys are first offered to |child|; spatial navigation happens
/// only when they are not consumed. Alt+arrow keys always perform spatial
/// navigation directly.
///
/// @param child The component defining the layout and the navigation domain.
/// @ingroup component
///
/// ### Example
///
/// ```cpp
/// auto component = Container::Spatial(irregular_layout);
/// ```
Component Spatial(Component child) {
  return std::make_shared<SpatialContainer>(std::move(child));
}

}  // namespace Container

}  // namespace ftxui
