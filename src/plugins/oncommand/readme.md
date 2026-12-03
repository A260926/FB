## .onCommand()

Registers a handler for an application command. Commands are a separate channel
from browser events: they carry a name and a `detail` value and never affect
native `click`, `submit`, etc.

```js
.onCommand('save', handler)
.onCommand('save load', handler)
.onCommand('save', 'selector', handler)
.onCommand('save', handler, { capture: true })
.onCommand('save', 'selector', handler, { capture: true })
```

### Parameters

`save`, `load`: one or more command names (space/comma separated).

`selector` (optional): enables delegation. The handler is attached to the
matching registration root, but it only runs when the command travels through a
descendant that matches the selector. `this` and `e.currentTarget` become that
matched descendant.

`handler(command, detail)`: called for every matching command. It may return a
Promise; the next handler waits for it. `command` exposes:

- `name` / `type`: the command name
- `detail`: the value passed to `triggerCommand()`
- `target`: the node the command was triggered on
- `currentTarget`: the delegated element (or the registration node)
- `registrationRoot`: the node the handler was registered on
- `phase`: `'capture'`, `'target'` or `'bubble'`
- `preventDefault()`: cancels the caller-supplied default action
- `stopPropagation()` / `stopImmediatePropagation()`: stops later propagation

`{ capture: true }` registers the handler for the capture phase; the default is
the bubble (or target) phase.

### Return

Umbrella instance

### Related

[.offCommand()](#offcommand) Removes a command handler
[.triggerCommand()](#triggercommand) Triggers a command and awaits its handlers
