// Remove application command handlers from the matched nodes
//
//   .offCommand('save')
//   .offCommand('save', handler)
//   .offCommand('save', 'selector')
//   .offCommand('save', 'selector', handler)
u.prototype.offCommand = function (commands, cb, cb2) {
  var selector = null;
  var handler;
  var removeAll = (cb == null && cb2 == null);

  if (typeof cb === 'string') {
    selector = cb;
    handler = cb2;
    // .offCommand('save', 'selector') removes every handler delegated with
    // that selector from the matched registration roots.
    if (cb2 == null) {
      return this.eacharg(commands, function (node, command) {
        var refs = node._c ? node._c[command] : null;
        if (!refs) return;
        var remaining = [];
        refs.forEach(function (ref) {
          if (ref.selector === selector) ref.active = false;
          else remaining.push(ref);
        });
        if (remaining.length) node._c[command] = remaining;
        else delete node._c[command];
      });
    }
  } else {
    handler = cb;
  }

  return this.eacharg(commands, function (node, command) {
    var refs = node._c ? node._c[command] : null;
    if (!refs) return;

    var remaining = [];
    refs.forEach(function (ref) {
      if (removeAll || (ref.callback === handler && ref.selector === selector)) {
        // Mark it inactive as well as removing it from the list: a snapshot
        // taken by an in-flight triggerCommand() will skip it.
        ref.active = false;
      } else {
        remaining.push(ref);
      }
    });

    if (remaining.length) {
      node._c[command] = remaining;
    } else {
      delete node._c[command];
    }
  });
};
