// Register a handler for an application command. Commands are separate from
// browser events and are triggered with `.triggerCommand()`.
//
//   .onCommand('save', handler)
//   .onCommand('save', 'selector', handler)
//   .onCommand('save', handler, { capture: true })
//   .onCommand('save', 'selector', handler, { capture: true })
u.prototype.onCommand = function (commands, cb, cb2, cb3) {
  var selector = null;
  var handler = cb;
  var options = cb2;
  if (typeof cb === 'string') {
    selector = cb;
    handler = cb2;
    options = cb3;
  }

  if (typeof handler !== 'function') {
    throw new TypeError('onCommand() requires a handler function');
  }

  var capture = options === true || (typeof options === 'object' && options !== null && options.capture === true);

  return this.eacharg(commands, function (node, command) {
    // Store it so we can dereference it with `.offCommand()` later on. This
    // record is the registration identity: node, selector and callback.
    node._c = node._c || {};
    node._c[command] = node._c[command] || [];
    node._c[command].push({
      callback: handler,
      selector: selector,
      capture: capture,
      root: node,
      active: true
    });
  });
};
