## .offCommand()

Removes an application command handler from the matched nodes.

```js
.offCommand('save')
.offCommand('save', handler)
.offCommand('save', 'selector')
.offCommand('save', 'selector', handler)
```

Removal uses the registration identity: the registration node, the function and
the delegation selector must all match. A handler removed while a command is
propagating is skipped when its turn comes.

### Return

Umbrella instance

### Related

[.onCommand()](#oncommand) Registers a command handler
[.triggerCommand()](#triggercommand) Triggers a command and awaits its handlers
