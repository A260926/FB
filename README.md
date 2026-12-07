# Terminal capture workspace

Original FTXUI C++ source subset, pinned MIT license. C++20, CMake, native
threads and the system C++ standard library are the only adopted
runtime/build dependencies. No GoogleTest is used and nothing is downloaded.

## Checks

- `bash task_support/run.sh baseline` — existing App capture exclusion
  (`App::CaptureMouse()` mutex token), root-first component dispatch,
  `Detach` updating dispatch and real `Screen` text drawing.
- `bash task_support/run.sh target` — additionally:
  - builds and runs `tests/capture_dispatch.cpp` together with
    `task_support/driver.c`, registering asserted cases in the
    `routing`, `topology` and `reentrant` groups via
    `task_support/check.h` (`task_cases`);
  - builds and runs the fixed API consumer `task_support/consumer.cpp`
    (expected line `CONSUMER_OK owner route false keyboard detach generation
    lifetime`);
  - builds and runs `examples/capture_drag.cpp --replay` against
    `fixtures/drag-session.txt` (expected line `CAPTURE_DEMO_OK`).

The test binary is compiled directly against the production static libraries
(`libftxui-component.a`, `libftxui-dom.a`, `libftxui-screen.a`); production
event dispatch is not replaced or mocked.

## Mouse capture holder routing (`App::DispatchEvent`)

### New synchronous entry point

```cpp
void App::DispatchEvent(Component root, Event event);
```

`DispatchEvent` delivers one event synchronously on the calling thread to the
given component tree. It is the entry point for embedded clients that drive
FTXUI from their own event loop:

- It installs no terminal hooks and does not wait for input.
- Mouse coordinates are already expressed in the App's terminal-cell
  coordinate space (the same space the `App` `Screen` is drawn in); no cursor
  offset conversion is applied.
- Reentrant calls from inside a component's `OnEvent` are allowed and are
  dispatched immediately. The component tree is only touched on the calling
  thread; no cross-thread tree access is required.

`App::PostEvent` and the `Loop`/`RunOnce` path process mouse events through the
same shared routing (`App::RouteEvent`). The terminal input path applies the
existing cursor-origin offset subtraction exactly once, before routing;
`DispatchEvent` never applies it, so coordinates are never converted twice.

### Routing semantics

`ComponentBase::CaptureMouse(event)` used to only gate a second token while
events still started at the component root. It is now wired into the App's
component-holder routing:

1. A component may obtain a component-bound capture only from a mouse event
   carried by the current App dispatch (`Event` carries an internal dispatch
   session) and only while it still belongs to that dispatch's `root`.
2. The capture shares the App's single exclusive lock with the anonymous
   token returned by `App::CaptureMouse()`; the anonymous token keeps its
   existing mutex behavior but designates no receiver.
3. Once a component holds a capture, every later mouse event delivered through
   that App is sent **only** to that component's own `OnEvent`. The root,
   ancestors and siblings are not traversed, and the cursor position does not
   matter — the event is routed even when the pointer is outside the original
   rectangle or inside a sibling that would have swallowed the event under
   root-first dispatch.
4. If the captured component returns `false`, or releases its token inside the
   callback, the same event is not re-dispatched to other components and does
   not fall through to text selection.
5. Re-acquisition while the lock is held fails, including for the same
   component. After the owner releases the token, the next event follows the
   ordinary root path to find a receiver.
6. Keyboard and all other non-mouse events keep the original root-first
   dispatch unchanged.

The historical pattern of trying `CaptureMouse(event)` and immediately
dropping the temporary token (used by the built-in Renderer/Hoverable/checkbox
components) keeps working: the grant is released when the temporary token is
destroyed, within the same dispatch, so later siblings can still acquire.

Direct calls on a component tree without an App (an event with no App/dispatch
session) preserve the old behavior: `CaptureMouse` returns the
component-local dummy token.

### Capture lifetime and tree topology

Capture ownership is generation-based and follows the component tree:

- Each App owns a `MouseCaptureHub` (internal, `src/ftxui/component/
  mouse_capture.hpp`) with a monotonic generation. Every token holds a
  `shared_ptr` to the hub and its grant generation. A token's destructor
  releases the lock only if its generation is still current.
- `ComponentBase::Detach()` revokes any capture whose owner lies in the
  detached subtree **before** links are changed. `DetachAllChildren()` detaches
  each child through `Detach()`, and `Add()` re-hangs a child after calling
  `Detach()`, so all three topology operations invalidate the capture
  immediately — including detachment of an ancestor. A subtree kept alive by
  `shared_ptr` and later re-attached never resurrects the old capture: its
  token's generation is stale and its late destruction is a no-op.
- A delivery against a different `root` first revokes the previous capture.
- The App never stores a strong reference to the captured component (the hub
  keeps a raw owner pointer used only for tree validation). The routing call
  temporarily holds a `shared_ptr` to the receiver for the duration of its
  `OnEvent`, so a callback that detaches and destroys its own branch keeps
  the current receiver alive until the call returns; the router does not
  touch the pointer afterwards.
- If the App is destroyed before an externally saved token is released, the
  token keeps the hub alive via `shared_ptr`; its destructor never reaches
  freed App state.
- The owner decides when to release, typically on the release event. No
  automatic release-on-button-up rule is added.

## Example

`examples/capture_drag.cpp` is a small split-layout drag demo with a cyan
divider and a status line showing the current holder and divider column.

- Interactive: `.task-build/demo` (or build with the C++20 command used by
  `task_support/finish-target.sh`). Press the divider near column 1 and drag;
  the earlier "greedy pane" sibling swallows moves at `x >= 5` under ordinary
  dispatch but cannot interrupt the captured drag. `q`/Escape quits.
- Replay: `.task-build/demo --replay` reads `fixtures/drag-session.txt`
  (`press 1 1`, `move 7 1`, `release 7 1`), drives the real App via
  `DispatchEvent`, asserts the divider reaches `x=7`, the holder stays
  `drag-divider` through the move and is cleared after release, and prints
  `CAPTURE_DEMO_OK`.

## Layout of the change

- `include/ftxui/component/app.hpp` — public `App::DispatchEvent` and the
  private shared `RouteEvent` routing core.
- `include/ftxui/component/event.hpp` — internal per-dispatch session carrier
  on `Event` (friend access for `App`/`ComponentBase`).
- `include/ftxui/component/component_base.hpp` — private topology revocation
  hook declaration.
- `src/ftxui/component/mouse_capture.hpp` — hub, generation token, dispatch
  session and tree helpers (internal header).
- `src/ftxui/component/app.cpp` — hub ownership, generation-backed
  `App::CaptureMouse`, holder routing, `DispatchEvent`, and the single cursor
  conversion in the PostEvent/Loop task path.
- `src/ftxui/component/component.cpp` — session-backed component capture,
  subtree revocation in `Detach`, and the App-less local token path.
- `cmake/ftxui_set_options.cmake` — core libraries compile as C++20.
