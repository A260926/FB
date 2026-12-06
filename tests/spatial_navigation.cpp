// Copyright 2026 Arthur Sonzogni. All rights reserved.
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.
//
// Tests for Container::Spatial(): focus moves according to the screen geometry
// recorded by the last render, while the child's layout is preserved.
#include <algorithm>
#include <cstdlib>
#include <string>

#include "check.h"  // for TASK_CHECK, task_case, task_cases

#include "ftxui/component/component.hpp"
#include "ftxui/component/component_base.hpp"
#include "ftxui/component/component_options.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/component/mouse.hpp"
#include "ftxui/dom/elements.hpp"
#include "ftxui/dom/node.hpp"
#include "ftxui/screen/screen.hpp"

using namespace ftxui;

namespace {

constexpr int kWidth = 30;
constexpr int kHeight = 14;

Screen MakeScreen() {
  return Screen::Create(Dimension::Fixed(kWidth),
                        Dimension::Fixed(kHeight));
}

void Draw(Screen& screen, const Component& root) {
  Render(screen, root->Render());
}

// ---------------------------------------------------------------------------
// geometry
// ---------------------------------------------------------------------------

// Tree order and screen position are opposite: navigation follows geometry.
int geometry_reverse_order() {
  auto screen = MakeScreen();
  auto top = Button("TOP", [] {});
  auto mid = Button("MID", [] {});
  auto bottom = Button("BOT", [] {});
  Box btop, bmid, bbottom;

  // Component tree order: bottom, mid, top. Screen order: top, mid, bottom.
  auto layout = Renderer(Container::Vertical({bottom, mid, top}), [&] {
    return vbox({
        top->Render() | reflect(btop),
        mid->Render() | reflect(bmid),
        bottom->Render() | reflect(bbottom),
    });
  });
  auto root = Container::Spatial(layout);
  Draw(screen, root);

  TASK_CHECK(btop.y_min < bmid.y_min);
  TASK_CHECK(bmid.y_min < bbottom.y_min);

  top->TakeFocus();
  TASK_CHECK(top->Focused());
  TASK_CHECK(root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(mid->Focused());
  TASK_CHECK(root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(bottom->Focused());

  // Reverse move is symmetric.
  TASK_CHECK(root->OnEvent(Event::ArrowUpAlt));
  TASK_CHECK(mid->Focused());
  TASK_CHECK(root->OnEvent(Event::ArrowUpAlt));
  TASK_CHECK(top->Focused());
  return 0;
}

// Horizontal moves use the x axis, and the perpendicular projection must
// intersect for a candidate to be considered.
int geometry_horizontal_and_projection() {
  auto screen = MakeScreen();
  auto left = Button("LEFT", [] {});
  auto right = Button("RIGHT", [] {});
  auto below = Button("BELOW", [] {});
  Box bl, br, bb;

  auto layout = Renderer(
      Container::Horizontal({left, right, below}), [&] {
        return vbox({
            hbox({left->Render() | reflect(bl), filler(),
                  right->Render() | reflect(br)}),
            vbox({filler(), below->Render() | reflect(bb)}),
        });
      });
  auto root = Container::Spatial(layout);
  Draw(screen, root);

  TASK_CHECK(br.x_min > bl.x_max);
  TASK_CHECK(bb.y_min > bl.y_max);

  left->TakeFocus();
  TASK_CHECK(root->OnEvent(Event::ArrowRightAlt));
  TASK_CHECK(right->Focused());
  TASK_CHECK(root->OnEvent(Event::ArrowLeftAlt));
  TASK_CHECK(left->Focused());

  // "below" does not share the row of "left": a right move cannot reach it.
  TASK_CHECK(root->OnEvent(Event::ArrowRightAlt));
  TASK_CHECK(right->Focused());
  return 0;
}

// Tie breaks: edge gap, then perpendicular center distance, then preorder.
int geometry_tie_breaks() {
  // Cross-axis center distance breaks a tie on the edge gap.
  {
    auto screen = MakeScreen();
    auto t_left = Button("LL", [] {});
    auto t_right = Button("RR", [] {});
    auto source = Button("SOURCE", [] {});
    Box bl, br, bs;

    // Both targets sit on the same row above the source (equal edge gap) and
    // overlap the source x-projection, but the right one is closer to the
    // source center.
    auto root = Container::Spatial(Renderer(
        Container::Horizontal({t_left, t_right, source}), [&] {
          return vbox({
              hbox({t_left->Render() | size(WIDTH, EQUAL, 6) | reflect(bl),
                    filler() | size(WIDTH, EQUAL, 6),
                    t_right->Render() | size(WIDTH, EQUAL, 6) | reflect(br),
                    filler()}),
              hbox({source->Render() | size(WIDTH, EQUAL, 20) | reflect(bs),
                    filler()}),
          });
        }));
    Draw(screen, root);

    TASK_CHECK(std::max(bl.x_min, bs.x_min) <= std::min(bl.x_max, bs.x_max));
    TASK_CHECK(std::max(br.x_min, bs.x_min) <= std::min(br.x_max, bs.x_max));
    TASK_CHECK(bl.y_min == br.y_min);
    TASK_CHECK(std::abs((br.x_min + br.x_max) - (bs.x_min + bs.x_max)) <
               std::abs((bl.x_min + bl.x_max) - (bs.x_min + bs.x_max)));

    source->TakeFocus();
    TASK_CHECK(root->OnEvent(Event::ArrowUpAlt));
    TASK_CHECK(t_right->Focused());  // Closer center wins over equal gap.
  }

  // Exact symmetric tie: preorder decides.
  {
    auto screen = MakeScreen();
    auto left = Button("LEFT", [] {});
    auto right = Button("RIGHT", [] {});
    auto source = Button("SRC", [] {});
    Box bl, br, bs;

    // Symmetric fixed widths: both targets share the edge gap and have equal
    // perpendicular center distances relative to the centered source.
    auto root = Container::Spatial(Renderer(
        Container::Horizontal({left, right, source}), [&] {
          return vbox({
              hbox({
                  filler() | size(WIDTH, EQUAL, 6),
                  left->Render() | size(WIDTH, EQUAL, 8) | reflect(bl),
                  filler() | size(WIDTH, EQUAL, 2),
                  right->Render() | size(WIDTH, EQUAL, 8) | reflect(br),
                  filler() | size(WIDTH, EQUAL, 6),
              }),
              hbox({
                  filler() | size(WIDTH, EQUAL, 10),
                  source->Render() | size(WIDTH, EQUAL, 10) | reflect(bs),
                  filler() | size(WIDTH, EQUAL, 10),
              }),
          });
        }));
    Draw(screen, root);

    TASK_CHECK(std::abs((bl.x_min + bl.x_max) - (bs.x_min + bs.x_max)) ==
               std::abs((br.x_min + br.x_max) - (bs.x_min + bs.x_max)));

    source->TakeFocus();
    TASK_CHECK(root->OnEvent(Event::ArrowUpAlt));
    TASK_CHECK(left->Focused());  // Earlier in tree preorder.
  }
  return 0;
}

// No candidate in the requested half-plane: the focus is kept and the event
// is reported as unhandled.
int geometry_no_candidate_keeps_focus() {
  auto screen = MakeScreen();
  auto only = Button("ONLY", [] {});
  auto root = Container::Spatial(Renderer(Container::Vertical({only}), [&] {
    return only->Render();
  }));
  Draw(screen, root);

  only->TakeFocus();
  TASK_CHECK(!root->OnEvent(Event::ArrowUpAlt));
  TASK_CHECK(only->Focused());
  TASK_CHECK(!root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(only->Focused());
  TASK_CHECK(!root->OnEvent(Event::ArrowLeftAlt));
  TASK_CHECK(only->Focused());
  return 0;
}

// ---------------------------------------------------------------------------
// eligibility
// ---------------------------------------------------------------------------

// A hidden Maybe component is drawn with an empty box and cannot be reached.
int eligibility_maybe_hidden() {
  auto screen = MakeScreen();
  bool show = false;
  auto hidden = Maybe(Button("HIDDEN", [] {}), &show);
  auto visible = Button("VISIBLE", [] {});

  auto root = Container::Spatial(
      Renderer(Container::Vertical({hidden, visible}), [&] {
        return vbox({hidden->Render(), visible->Render()});
      }));
  Draw(screen, root);

  visible->TakeFocus();
  TASK_CHECK(!root->OnEvent(Event::ArrowUpAlt));
  TASK_CHECK(visible->Focused());

  show = true;
  Draw(screen, root);
  TASK_CHECK(root->OnEvent(Event::ArrowUpAlt));
  TASK_CHECK(hidden->Focused());
  return 0;
}

// Only the selected Tab branch is navigable.
int eligibility_tab_branch() {
  auto screen = MakeScreen();
  int tab = 0;
  auto page_one = Button("PAGE1", [] {});
  auto page_two = Button("PAGE2", [] {});
  auto tabs = Container::Tab({page_one, page_two}, &tab);
  auto root = Container::Spatial(Renderer(tabs, [&] { return tabs->Render(); }));
  Draw(screen, root);

  page_one->TakeFocus();
  TASK_CHECK(page_one->Focused());
  TASK_CHECK(!root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(page_one->Focused());

  tab = 1;
  Draw(screen, root);
  page_two->TakeFocus();
  TASK_CHECK(page_two->Focused());
  TASK_CHECK(!root->OnEvent(Event::ArrowDownAlt));
  return 0;
}

// A Modal keeps drawing its background, but the background cannot receive
// navigation while the modal is active.
int eligibility_modal_background() {
  auto screen = MakeScreen();
  Box background_box;
  auto background_button = Button("BACKGROUND", [] {});
  auto background = Renderer(background_button, [&] {
    return background_button->Render() | reflect(background_box);
  });
  auto ok = Button("OK", [] {});
  bool show_modal = true;
  auto root = Container::Spatial(
      Modal(background, ok, &show_modal));
  Draw(screen, root);

  // The background button is still drawn with a visible box...
  TASK_CHECK(!background_box.IsEmpty());
  // ... yet spatial navigation cannot leave the modal branch.
  ok->TakeFocus();
  TASK_CHECK(ok->Focused());
  TASK_CHECK(!root->OnEvent(Event::ArrowUpAlt));
  TASK_CHECK(ok->Focused());
  TASK_CHECK(!root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(ok->Focused());

  // Closing the modal exposes the background again.
  show_modal = false;
  Draw(screen, root);
  background_button->TakeFocus();
  TASK_CHECK(background_button->Focused());
  return 0;
}

// A component fully clipped by a frame has an empty visible box and is not a
// candidate.
int eligibility_frame_clipping() {
  auto screen = Screen::Create(Dimension::Fixed(10), Dimension::Fixed(2));
  auto visible = Button("VIS", [] {});
  auto clipped = Button("CLIP", [] {});
  Box bvisible, bclipped;

  auto root = Container::Spatial(
      Renderer(Container::Vertical({visible, clipped}), [&] {
        return vbox({visible->Render() | reflect(bvisible),
                     clipped->Render() | reflect(bclipped)}) |
               yframe;
      }));
  visible->TakeFocus();
  Draw(screen, root);

  TASK_CHECK(!bvisible.IsEmpty());
  TASK_CHECK(bclipped.IsEmpty());
  TASK_CHECK(!root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(visible->Focused());
  return 0;
}

// ---------------------------------------------------------------------------
// events
// ---------------------------------------------------------------------------

// Plain arrows are first offered to the child; an input consumes its cursor
// keys, while Alt+arrow always triggers spatial navigation.
int events_input_consumes_plain_arrows() {
  auto screen = MakeScreen();
  std::string content = "ab";
  int cursor = 0;
  InputOption option;
  option.content = &content;
  option.cursor_position = &cursor;
  auto input = Input(option);
  auto go = Button("GO", [] {});

  auto root = Container::Spatial(
      Renderer(Container::Vertical({input, go}), [&] {
        return vbox({input->Render(), go->Render()});
      }));
  Draw(screen, root);

  input->TakeFocus();
  TASK_CHECK(input->Focused());
  TASK_CHECK(cursor == 0);
  TASK_CHECK(root->OnEvent(Event::ArrowRight));
  TASK_CHECK(cursor == 1);          // The input moved its cursor.
  TASK_CHECK(input->Focused());     // Focus did not leave the input.

  TASK_CHECK(root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(go->Focused());
  return 0;
}

// An index-based inner container consumes the plain arrow on its own axis;
// the same spatial move is still available through the Alt modifier.
int events_alt_bypasses_inner_container() {
  auto screen = MakeScreen();
  auto first = Button("FIRST", [] {});
  auto second = Button("SECOND", [] {});
  Box bfirst, bsecond;

  auto inner = Container::Vertical({first, second});
  auto root = Container::Spatial(Renderer(inner, [&] {
    return vbox({first->Render() | reflect(bfirst),
                 second->Render() | reflect(bsecond)});
  }));
  Draw(screen, root);

  first->TakeFocus();
  TASK_CHECK(root->OnEvent(Event::ArrowDown));  // Index navigation.
  TASK_CHECK(second->Focused());

  second->TakeFocus();
  TASK_CHECK(root->OnEvent(Event::ArrowUpAlt));  // Direct spatial navigation.
  TASK_CHECK(first->Focused());
  return 0;
}

// A plain arrow the inner container does not handle falls through to spatial
// navigation.
int events_plain_arrow_fallthrough() {
  auto screen = MakeScreen();
  auto top = Button("TOP", [] {});
  auto bottom = Button("BOTTOM", [] {});

  // A Horizontal container ignores vertical arrows.
  auto inner = Container::Horizontal({top, bottom});
  auto root = Container::Spatial(Renderer(inner, [&] {
    return vbox({top->Render(), bottom->Render()});
  }));
  Draw(screen, root);

  top->TakeFocus();
  TASK_CHECK(root->OnEvent(Event::ArrowDown));
  TASK_CHECK(bottom->Focused());
  return 0;
}

// Crossing a nested panel updates the whole ActiveChild chain, and Enter
// reaches the newly focused button.
int events_nested_panels_and_enter() {
  auto screen = MakeScreen();
  int clicks = 0;
  auto p1 = Button("P1", [] {});
  auto p2 = Button("P2", [] {});
  auto q1 = Button("Q1", [&] { ++clicks; });
  auto q2 = Button("Q2", [] {});
  auto left_panel = Container::Vertical({p1, p2});
  auto right_panel = Container::Vertical({q1, q2});

  auto root = Container::Spatial(
      Renderer(Container::Horizontal({left_panel, right_panel}), [&] {
        return hbox({
            vbox({p1->Render(), p2->Render()}),
            filler(),
            vbox({q1->Render(), q2->Render()}),
        });
      }));
  Draw(screen, root);

  p1->TakeFocus();
  TASK_CHECK(root->OnEvent(Event::ArrowRightAlt));
  TASK_CHECK(q1->Focused());

  // The ActiveChild chain now points through the right-hand panel.
  Component node = root;
  bool chain_reaches_q1 = false;
  while (Component active = node->ActiveChild()) {
    node = active;
    chain_reaches_q1 = chain_reaches_q1 || active.get() == q1.get();
  }
  TASK_CHECK(chain_reaches_q1);
  TASK_CHECK(node.get() == q1.get());

  TASK_CHECK(root->OnEvent(Event::Return));
  TASK_CHECK(clicks == 1);
  return 0;
}

// Mouse and Tab keep their existing behavior inside the spatial domain.
int events_mouse_and_tab_preserved() {
  auto screen = MakeScreen();
  auto a = Button("A", [] {});
  auto b = Button("B", [] {});
  Box ba;
  auto root = Container::Spatial(
      Renderer(Container::Horizontal({a, b}), [&] {
        return hbox({a->Render() | reflect(ba), b->Render()});
      }));
  Draw(screen, root);

  a->TakeFocus();
  TASK_CHECK(root->OnEvent(Event::Tab));
  TASK_CHECK(b->Focused());
  TASK_CHECK(root->OnEvent(Event::TabReverse));
  TASK_CHECK(a->Focused());

  Mouse mouse;
  mouse.button = Mouse::Left;
  mouse.motion = Mouse::Pressed;
  mouse.x = ba.x_min;
  mouse.y = ba.y_min;
  TASK_CHECK(root->OnEvent(Event::Mouse("", mouse)));
  TASK_CHECK(a->Focused());
  return 0;
}

// ---------------------------------------------------------------------------
// lifecycle
// ---------------------------------------------------------------------------

// Before the first completed render there is no geometry: navigation is a
// no-op.
int lifecycle_before_first_render() {
  auto a = Button("A", [] {});
  auto b = Button("B", [] {});
  auto root = Container::Spatial(Container::Vertical({a, b}));

  a->TakeFocus();
  TASK_CHECK(!root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(a->Focused());
  TASK_CHECK(!root->OnEvent(Event::ArrowRightAlt));
  TASK_CHECK(a->Focused());
  return 0;
}

// A redraw that changes the layout updates the rectangles used by navigation.
int lifecycle_redraw_uses_new_geometry() {
  auto screen = MakeScreen();
  auto a = Button("A", [] {});
  auto b = Button("B", [] {});
  Box ba, bb;
  bool swapped = false;

  auto root = Container::Spatial(
      Renderer(Container::Vertical({a, b}), [&] {
        if (!swapped) {
          return vbox({a->Render() | reflect(ba), b->Render() | reflect(bb)});
        }
        return vbox({b->Render() | reflect(bb), a->Render() | reflect(ba)});
      }));
  Draw(screen, root);
  TASK_CHECK(ba.y_min < bb.y_min);

  a->TakeFocus();
  TASK_CHECK(root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(b->Focused());

  swapped = true;
  Draw(screen, root);
  TASK_CHECK(bb.y_min < ba.y_min);

  a->TakeFocus();
  // After the swap, "a" is below "b": moving up reaches b.
  TASK_CHECK(root->OnEvent(Event::ArrowUpAlt));
  TASK_CHECK(b->Focused());
  return 0;
}

// A screen resize updates the rectangles.
int lifecycle_resize_uses_new_geometry() {
  auto a = Button("A", [] {});
  auto b = Button("B", [] {});
  Box ba, bb;
  auto root = Container::Spatial(
      Renderer(Container::Vertical({a, b}), [&] {
        return vbox({a->Render() | reflect(ba), b->Render() | reflect(bb)});
      }));

  auto small = Screen::Create(Dimension::Fixed(8), Dimension::Fixed(14));
  Draw(small, root);
  const int first_width = ba.x_max - ba.x_min;

  auto wide = Screen::Create(Dimension::Fixed(40), Dimension::Fixed(14));
  Draw(wide, root);
  const int resized_width = ba.x_max - ba.x_min;
  TASK_CHECK(resized_width > first_width);

  a->TakeFocus();
  TASK_CHECK(root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(b->Focused());
  return 0;
}

// A detached component cannot be navigated to, even if a shared_ptr to it is
// still alive.
int lifecycle_removed_component() {
  auto screen = MakeScreen();
  auto a = Button("A", [] {});
  auto b = Button("B", [] {});
  auto panel = Container::Vertical({a, b});
  auto root =
      Container::Spatial(Renderer(panel, [&] { return panel->Render(); }));
  Draw(screen, root);

  a->TakeFocus();
  b->Detach();  // The local shared_ptr keeps b alive, but it is no longer in
                // the tree.
  TASK_CHECK(b->Parent() == nullptr);
  TASK_CHECK(!root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(a->Focused());
  return 0;
}

// A component added after the last render has no geometry until the next
// render.
int lifecycle_new_component_not_drawn() {
  auto screen = MakeScreen();
  auto a = Button("A", [] {});
  auto panel = Container::Vertical({a});
  auto root =
      Container::Spatial(Renderer(panel, [&] { return panel->Render(); }));
  Draw(screen, root);

  auto b = Button("B", [] {});
  panel->Add(b);  // Added, but not drawn yet.
  a->TakeFocus();
  TASK_CHECK(!root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(a->Focused());

  Draw(screen, root);  // The panel now draws b, giving it a geometry.
  TASK_CHECK(root->OnEvent(Event::ArrowDownAlt));
  TASK_CHECK(b->Focused());
  return 0;
}

}  // namespace

const struct task_case task_cases[] = {
    // geometry
    {"geometry", "reverse_order", geometry_reverse_order},
    {"geometry", "horizontal_and_projection",
     geometry_horizontal_and_projection},
    {"geometry", "tie_breaks", geometry_tie_breaks},
    {"geometry", "no_candidate_keeps_focus",
     geometry_no_candidate_keeps_focus},
    // eligibility
    {"eligibility", "maybe_hidden", eligibility_maybe_hidden},
    {"eligibility", "tab_branch", eligibility_tab_branch},
    {"eligibility", "modal_background", eligibility_modal_background},
    {"eligibility", "frame_clipping", eligibility_frame_clipping},
    // events
    {"events", "input_consumes_plain_arrows",
     events_input_consumes_plain_arrows},
    {"events", "alt_bypasses_inner_container",
     events_alt_bypasses_inner_container},
    {"events", "plain_arrow_fallthrough", events_plain_arrow_fallthrough},
    {"events", "nested_panels_and_enter", events_nested_panels_and_enter},
    {"events", "mouse_and_tab_preserved", events_mouse_and_tab_preserved},
    // lifecycle
    {"lifecycle", "before_first_render", lifecycle_before_first_render},
    {"lifecycle", "redraw_uses_new_geometry",
     lifecycle_redraw_uses_new_geometry},
    {"lifecycle", "resize_uses_new_geometry",
     lifecycle_resize_uses_new_geometry},
    {"lifecycle", "removed_component", lifecycle_removed_component},
    {"lifecycle", "new_component_not_drawn", lifecycle_new_component_not_drawn},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
