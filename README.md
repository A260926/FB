# Mousetrap
[![CDNJS](https://img.shields.io/cdnjs/v/mousetrap.svg)](https://cdnjs.com/libraries/mousetrap)

Mousetrap is a simple library for handling keyboard shortcuts in Javascript.

It is licensed under the Apache 2.0 license.

It is around **2kb** minified and gzipped and **4.5kb** minified, has no external dependencies, and has been tested in the following browsers:

- Internet Explorer 6+
- Safari
- Firefox
- Chrome

It has support for `keypress`, `keydown`, and `keyup` events on specific keys, keyboard combinations, or key sequences.

## Getting started

1. Include mousetrap on your page before the closing `</body>` tag

    ```html
    <script src="/path/to/mousetrap.min.js"></script>
    ```

    or install `mousetrap` from `npm` and require it

    ```js
    var Mousetrap = require('mousetrap');
    ```

2. Add some keyboard events to listen for

    ```html
    <script>
        // single keys
        Mousetrap.bind('4', function() { console.log('4'); });
        Mousetrap.bind("?", function() { console.log('show shortcuts!'); });
        Mousetrap.bind('esc', function() { console.log('escape'); }, 'keyup');

        // combinations
        Mousetrap.bind('command+shift+k', function() { console.log('command shift k'); });

        // map multiple combinations to the same callback
        Mousetrap.bind(['command+k', 'ctrl+k'], function() {
            console.log('command k or control k');

            // return false to prevent default browser behavior
            // and stop event from bubbling
            return false;
        });

        // gmail style sequences
        Mousetrap.bind('g i', function() { console.log('go to inbox'); });
        Mousetrap.bind('* a', function() { console.log('select all'); });

        // konami code!
        Mousetrap.bind('up up down down left right left right b a enter', function() {
            console.log('konami code');
        });
    </script>
    ```

## Rebinding shortcuts by stable command id

In addition to the legacy `bind()` / `unbind()` API, each Mousetrap instance
can manage a registry of commands addressed by a stable id. Every command has
an `id`, one single-segment combination (Mousetrap names, aliases and modifier
meanings; exactly one non-modifier key) and an execute callback. Managed
combinations are arranged separately from legacy `bind()` bindings, which keep
working unchanged (including the pause plugin and multi-step sequences).

```js
var m = new Mousetrap(document.getElementById('editor'));

// the whole group is validated atomically: duplicate ids, equivalent
// combinations (e.g. "Ctrl+K" vs "ctrl+k", "option+k" vs "alt+k",
// "*" vs "shift+8") and illegal combinations reject the entire batch
m.registerCommands([
  { id: 'save', combo: 'ctrl+s', label: '保存', callback: function (e, combo) { /* ... */ } },
  { id: 'find', combo: 'ctrl+k', callback: function (e, combo) { /* ... */ } }
]);

m.getBinding('save');          // 'ctrl+s'
m.getCommand('save');          // { id, combo, canonical, label }
m.getCommands();               // all command snapshots
m.getBindingOwner('Ctrl+K');   // 'find' (normalized lookup)

// open a recording session for one command
var session = m.startRebindSession('save', {
  onCandidate: function (candidate) {
    // candidate.combo is the normalized canonical combo;
    // candidate.conflict is { id } of the occupying managed command or null
  },
  onCommit: function (result) { /* fired exactly once after the session ends */ },
  onEnd: function (reason, info) { /* cancel | escape | focus-out | window-blur | reset | committed */ }
});

session.candidate;            // published only after every key of the group is released
session.confirm();             // free candidate -> replace; occupied -> { ok:false, reason:'conflict' }
session.confirm({ swap: true }); // exchange both combos atomically (callbacks stay on their ids)
session.cancel();
```

Recording uses the area's real `keydown`/`keyup` events: OS repeats are
coalesced, modifier-only groups and groups with more than one non-modifier key
produce no candidate, bare `Escape` cancels, IME composition is ignored until
`compositionend` (and `compositionstart` discards the active group), focus
leaving the area / window blur / `reset()` end the session while moving focus
between buttons inside the area does not. While a session is active this
instance's commands and `trigger()` are suppressed; other Mousetrap instances
bound to their own elements keep working, and the previous `paused` state is
restored when the session ends. Candidates carry a registry version token: a
successful external update invalidates an old confirmation (failed
validations do not), and the conflict information is refreshed so the user can
restart the session.

A runnable panel with two independent editors and cancel / swap / pause-restore
flows lives in [`examples/rebinding.html`](examples/rebinding.html). The
interaction checks are in [`task_support/rebinding.test.cjs`](task_support/rebinding.test.cjs):

```sh
./node_modules/.bin/mocha --reporter spec task_support/rebinding.test.cjs
```

## Why Mousetrap?

There are a number of other similar libraries out there so what makes this one different?

- There are no external dependencies, no framework is required
- You are not limited to `keydown` events (You can specify `keypress`, `keydown`, or `keyup` or let Mousetrap choose for you).
- You can bind key events directly to special keys such as `?` or `*` without having to specify `shift+/` or `shift+8` which are not consistent across all keyboards
- It works with international keyboard layouts
- You can bind Gmail like key sequences in addition to regular keys and key combinations
- You can programatically trigger key events with the `trigger()` method
- It works with the numeric keypad on your keyboard
- The code is well documented/commented

## Tests

Unit tests are run with <a href="https://mochajs.org/">mocha</a>.

### Running in browser

[View it online](http://rawgit.com/ccampbell/mousetrap/master/tests/mousetrap.html) to check your browser compatibility. You may also download the repo and open `tests/mousetrap.html` in your browser.

### Running with Node.js

1. Install development dependencies

    ```sh
    cd /path/to/repo
    npm install
    ```

3. Run tests

    ```sh
    npm test
    ```

## Documentation

Full documentation can be found at https://craig.is/killing/mice
