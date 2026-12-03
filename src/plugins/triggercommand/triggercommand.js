// Trigger an application command on the matched nodes. The propagation path
// (from each target up to the outermost registration root) is frozen as soon
// as `.triggerCommand()` is called, and every matching handler is awaited in
// turn using capture, target and bubble phases.
//
//   .triggerCommand('save', detail)
//   .triggerCommand('save', detail, async () => { /* default action */ })
//   .triggerCommand('save', detail, { default: async () => {} })
//   .triggerCommand({ name: 'save', detail: ..., default: async () => {} })
//
// It returns a Promise. A handler throwing or returning a rejected Promise
// rejects that Promise with the original error; errors are never swallowed.
u.prototype.triggerCommand = function (name, detail, defaultAction) {
  var commandName = name;
  var defaultFn = defaultAction;

  if (typeof name === 'object' && name !== null) {
    // Accept a command descriptor: { name: 'save', detail, default }
    commandName = name.name || name.type || name.command;
    if ('detail' in name) detail = name.detail;
    defaultFn = name['default'] || name.defaultAction;
  } else if (typeof defaultAction === 'object' && defaultAction !== null) {
    defaultFn = defaultAction['default'] || defaultAction.defaultAction;
  }

  if (typeof commandName !== 'string' || !commandName) {
    throw new TypeError('triggerCommand() requires a command name');
  }

  // Snapshot the targets before any handler can change the matched set.
  var targets = this.nodes.slice();

  var matchesSelector = function (node, selector) {
    var matches = node.matches || node.msMatchesSelector || node.webkitMatchesSelector;
    return !!matches && matches.call(node, selector);
  };

  // Shared by every target of this call: `.preventDefault()` on any of them
  // cancels the one caller-supplied default action for the whole command.
  var prevented = false;

  var buildPlan = function (target) {
    // Freeze the ancestor chain from the target upwards. This is the frozen
    // propagation path: DOM changes made by a handler cannot add or remove
    // anything for the command that is already running.
    var chain = [];
    var cursor = target;
    while (cursor) {
      chain.push(cursor);
      cursor = cursor.parentNode;
    }

    var groups = [];
    var rootIndex = 0;
    for (var i = 0; i < chain.length; i++) {
      var node = chain[i];
      var refs = node._c && node._c[commandName];
      if (!refs || !refs.length) continue;

      var entries = [];
      for (var r = 0; r < refs.length; r++) {
        var ref = refs[r];
        if (!ref.active) continue;

        var matched = node;
        if (ref.selector != null) {
          // Delegation: the closest element between the target and the
          // registration root that matches the selector becomes `this` and
          // `command.currentTarget`; the registration root stays separate.
          matched = null;
          for (var j = 0; j <= i; j++) {
            if (matchesSelector(chain[j], ref.selector)) {
              matched = chain[j];
              break;
            }
          }
          if (!matched) continue;
        }

        entries.push({ ref: ref, matched: matched });
      }

      if (entries.length) {
        groups.push({ index: i, entries: entries });
        if (i > rootIndex) rootIndex = i;
      }
    }

    var groupAt = function (index) {
      for (var g = 0; g < groups.length; g++) {
        if (groups[g].index === index) return groups[g];
      }
      return null;
    };

    var steps = [];
    var visit = 0;
    var pushGroup = function (group, phase, eventPhase, capture, visitIndex) {
      if (!group) return null;
      var pushed = false;
      for (var e = 0; e < group.entries.length; e++) {
        var entry = group.entries[e];
        if (!!entry.ref.capture !== capture) continue;
        steps.push({
          ref: entry.ref,
          matched: entry.matched,
          nodeIndex: group.index,
          phase: phase,
          eventPhase: eventPhase,
          visit: visitIndex
        });
        pushed = true;
      }
      return pushed;
    };
    var nextVisit = function () { return visit++; };

    // Capture phase: outermost ancestor down to the target's parent.
    for (i = rootIndex; i >= 1; i--) {
      var captureGroup = groupAt(i);
      if (captureGroup) pushGroup(captureGroup, 'capture', 1, true, nextVisit());
    }

    // Target phase: target capture handlers first, then target bubble ones.
    // Both visits at the target share one visit so that stopping propagation
    // there still lets the other target handler run, like a native event target.
    var targetGroup = groupAt(0);
    if (targetGroup) {
      var targetVisit = nextVisit();
      pushGroup(targetGroup, 'target', 2, true, targetVisit);
      pushGroup(targetGroup, 'target', 2, false, targetVisit);
    }

    // Bubble phase: the target's parent back up to the registration root.
    for (i = 1; i <= rootIndex; i++) {
      var bubbleGroup = groupAt(i);
      if (bubbleGroup) pushGroup(bubbleGroup, 'bubble', 3, false, nextVisit());
    }

    return {
      target: target,
      path: chain.slice(0, rootIndex + 1),
      steps: steps,
      propagationRoot: chain[rootIndex] || target
    };
  };

  var runPlan = function (plan) {
    return new Promise(function (resolve, reject) {
      var command = {
        type: commandName,
        name: commandName,
        detail: detail,
        target: plan.target,
        currentTarget: plan.target,
        root: plan.propagationRoot,
        registrationRoot: plan.propagationRoot,
        delegationRoot: plan.propagationRoot,
        propagationRoot: plan.propagationRoot,
        selector: null,
        phase: 'target',
        eventPhase: 2,
        path: plan.path,
        defaultPrevented: false,
        propagationStopped: false,
        immediatePropagationStopped: false,
        result: undefined,
        preventDefault: function () {
          prevented = true;
          command.defaultPrevented = true;
        },
        stopPropagation: function () {
          command.propagationStopped = true;
        },
        stopImmediatePropagation: function () {
          command.propagationStopped = true;
          command.immediatePropagationStopped = true;
        },
        isDefaultPrevented: function () {
          return prevented;
        },
        isPropagationStopped: function () {
          return command.propagationStopped;
        }
      };

      var index = 0;
      var stoppedVisit = null;
      var lastVisit = null;

      var invoke = function (step) {
        var result;
        lastVisit = step.visit;
        try {
          result = step.ref.callback.call(step.matched, command, command.detail);
        } catch (error) {
          reject(error);
          return;
        }
        // Await the current handler before running the next one.
        Promise.resolve(result).then(next, reject);
      };

      var next = function () {
        while (index < plan.steps.length) {
          var step = plan.steps[index++];

          if (command.immediatePropagationStopped) {
            index = plan.steps.length;
            break;
          }

          if (command.propagationStopped) {
            // stopPropagation() lets the remaining handlers of the phase
            // visit that is currently running finish, then stops every later
            // node or phase.
            if (stoppedVisit === null) stoppedVisit = lastVisit;
            if (step.visit !== stoppedVisit) {
              index = plan.steps.length;
              break;
            }
          }

          // Handlers unregistered while the command was propagating are
          // skipped when their turn comes.
          if (!step.ref.active) continue;

          command.currentTarget = step.matched;
          command.root = step.ref.root;
          command.registrationRoot = step.ref.root;
          command.delegationRoot = step.ref.root;
          command.selector = step.ref.selector;
          command.phase = step.phase;
          command.eventPhase = step.eventPhase;

          return invoke(step);
        }
        resolve(command);
      };

      next();
    });
  };

  if (!targets.length) {
    return Promise.resolve();
  }

  var plans = targets.map(buildPlan);
  return new Promise(function (resolve, reject) {
    var completed = [];
    var index = 0;

    var finish = function () {
      var primary = completed[0];
      // The caller-supplied default action runs exactly once, only after every
      // permitted handler of every target completed and none prevented it.
      if (prevented || typeof defaultFn !== 'function') {
        resolve(completed.length === 1 ? primary : completed);
        return;
      }
      Promise.resolve()
        .then(function () {
          return defaultFn.call(primary ? primary.target : undefined, primary, detail);
        })
        .then(function (result) {
          if (primary) primary.result = result;
          resolve(completed.length === 1 ? primary : completed);
        }, reject);
    };

    var nextTarget = function () {
      if (index >= plans.length) {
        finish();
        return;
      }
      var plan = plans[index++];
      runPlan(plan).then(function (command) {
        completed.push(command);
        nextTarget();
      }, reject);
    };
    nextTarget();
  });
};
