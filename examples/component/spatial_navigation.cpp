// Copyright 2026 Arthur Sonzogni. All rights reserved.
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// This example demonstrates Container::Spatial(): the inputs and buttons are
// placed in irregular panels whose screen positions do not match their order
// in the component tree.
//
// - Plain arrow keys keep their usual meaning: an input edits its own text,
//   and an index-based container moves between its own children.
// - Alt+arrow keys always move the focus spatially, toward the focusable
//   control geometrically in that direction, regardless of tree order.
#include <memory>  // for allocator, shared_ptr
#include <string>  // for string

#include "ftxui/component/app.hpp"             // for App
#include "ftxui/component/captured_mouse.hpp"  // for ftxui
#include "ftxui/component/component.hpp"  // for Button, Container, Input, Renderer
#include "ftxui/component/component_base.hpp"  // for Component
#include "ftxui/component/event.hpp"  // for Event
#include "ftxui/dom/elements.hpp"  // for border, filler, hbox, text, vbox, Element
#include "ftxui/util/ref.hpp"      // for Ref

using namespace ftxui;

int main() {
  auto screen = App::FitComponent();

  std::string name;
  std::string city;
  int apply_count = 0;
  int cancel_count = 0;

  auto input_name = Input(&name, "name");
  auto input_city = Input(&city, "city");
  auto button_apply = Button("Apply", [&] { ++apply_count; });
  auto button_cancel = Button("Cancel", [&] { ++cancel_count; });
  auto button_help = Button("Help", [] {});

  // The tree groups the controls by kind, while the rendering scatters them
  // into two irregular panels: screen position and tree order differ.
  auto tree = Container::Vertical(
      {input_name, input_city, button_apply, button_cancel, button_help});

  auto layout = Renderer(tree, [&] {
    auto help_line =
        hbox({text("Arrows: edit / index nav    Alt+Arrows: spatial nav"),
              filler()});

    auto left_panel = vbox({
        text("Profile"),
        separator(),
        input_name->Render(),
        filler(),
        button_cancel->Render(),
    });

    auto right_panel = vbox({
        text("Location"),
        separator(),
        input_city->Render(),
        button_help->Render(),
        filler(),
        button_apply->Render(),
    });

    return vbox({
               help_line,
               separator(),
               hbox({
                   left_panel | border,
                   filler(),
                   right_panel | border,
               }),
               text("Apply presses: " + std::to_string(apply_count) +
                    "    Cancel presses: " + std::to_string(cancel_count)),
           }) |
           border;
  });

  // Keep the irregular layout, but navigate by screen position.
  auto component = Container::Spatial(layout) |
                   CatchEvent([&](Event event) {
                     if (event == Event::Character('q')) {
                       screen.ExitLoopClosure()();
                       return true;
                     }
                     return false;
                   });

  screen.Loop(component);
  return 0;
}
