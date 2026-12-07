## Keyboard Sensor

_Not enabled by default. Add it through the `sensors` option to opt into keyboard reordering; the default MouseSensor and TouchSensor behavior is unchanged._

Picks up keyboard events on a focused draggable element (or its configured `handle`) and drives the same `drag:start` / `drag:move` / `drag:stop` sensor event pipeline as the pointer sensors. The built-in Draggable/Sortable events (`sortable:start`, cancelable `sortable:sort`, `sortable:sorted` and `sortable:stop` with a `cancelled` flag) are emitted exactly as for mouse and touch drags.

This sensor targets fixed, non-nested lists whose containers are configured up front. Keyboard sessions move the **original node** directly — no clone or mirror is created — so the same focused handle keeps focus for the whole session and business listeners, form values and node identity are preserved.

### Keyboard mapping

| Key | Action |
| --- | --- |
| `Space` (on the draggable or its handle) | Pick up the focused item |
| `Space` (while picked up) | Commit the current preview order |
| `Escape` | Cancel and restore the item to its start container and sibling position |
| `ArrowUp` / `ArrowDown` | Move past the previous / next direct draggable sibling in the same list; stay at the boundary |
| `ArrowLeft` / `ArrowRight` | Move to the previous / next container in the configured `containers` order, keeping the current logical index; when the target is shorter the item is appended, and empty containers are valid targets; stay at the first/last container boundary |

Auto-repeated `keydown` events do not re-pick or commit/cancel. Arrow keys are not prevented while no session is active, and key presses originating inside `input`, `textarea`, `select` or `contenteditable` elements never start a session.

A `sortable:sort` listener may synchronously call `sortable.cancel()` or `sortable.destroy()`; the session is rolled back and released and the terminal `sortable:stop` fires exactly once.

### Usage

```js
import {Sortable, Sensors} from '@shopify/draggable';

const sortable = new Sortable(document.querySelectorAll('ul'), {
  draggable: '.item',
  handle: '.handle',
  sensors: [Sensors.KeyboardSensor],
});
```

### API

**`new KeyboardSensor(containers: HTMLElement[]|NodeList|HTMLElement, options: Object): KeyboardSensor`**  
Creates the sensor for the given containers.

**`keyboardSensor.attach(): void`**  
Attaches the `keydown` listener to the document.

**`keyboardSensor.detach(): void`**  
Removes the listener and releases any active session.

### Options

**`draggable {String}`**  
A CSS selector for the draggable direct children within the configured containers.

**`handle {String}`**  
Optional CSS selector for a handle element. When set, pickup normally starts from inside the handle; focusing the draggable element itself is also accepted.
