## .triggerCommand()

Triggers an application command on the matched nodes and returns a Promise.

```js
await u('button').triggerCommand('save', detail)
await u('button').triggerCommand('save', detail, defaultAction)
await u('button').triggerCommand({ name: 'save', detail, default: defaultAction })
```

### Behaviour

The propagation path is frozen when `triggerCommand()` is called: the ancestors
from the target up to the outermost registration root, and every matching
handler at that moment. Handlers registered while the command runs only take
part in the next command; handlers unbound in the meantime are skipped.

Handlers run in `capture`, then `target`, then `bubble` order. Each handler is
awaited before the next one starts. A handler can stop later propagation with
`command.stopPropagation()` or `command.stopImmediatePropagation()`, and can
cancel the default action with `command.preventDefault()`.

The `defaultAction` is supplied by the caller. It runs once, only if every
allowed handler completed successfully and none of them prevented it. It
receives the command object and the detail, with `this` set to the first
target.

A thrown error or rejected handler Promise terminates the command and rejects
the returned Promise with the original error; errors are not swallowed. A nested
`triggerCommand()` for the same name has its own independent state.

### Parameters

`detail` (optional): any value passed to the handlers.

`defaultAction` (optional): `function(command, detail)` run once after the
handlers succeed, unless the command was prevented.

### Return

A Promise resolving to the command object (or an array of them when several
nodes were matched).

### Related

[.onCommand()](#oncommand) Registers a command handler
[.offCommand()](#offcommand) Removes a command handler
