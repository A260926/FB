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

The descriptor binding feature ships with a dependency-free test suite based on
the built-in Node.js test runner and a manually controlled clock, so no real
timers are involved:

```sh
npm test
```

The focused feature tests live in `task_support/feature.test.cjs`;
`task_support/baseline.cjs` guards the legacy string binding behavior.

## Descriptor bindings: physical key (`code`) vs. produced character (`key`)

The legacy `bind()` strings are layout ambiguous: they are matched through
legacy `keyCode` handling. `bindDescriptor()` adds an explicit interface where
every normal key is interpreted either as the physical key position
(`KeyboardEvent.code`, `keyMode: 'code'`) or as the character produced under
the current layout (`KeyboardEvent.key`, `keyMode: 'key'`). Modifiers are
always declared explicitly. The legacy string bindings, `keypress` handling
and the plugin interfaces keep working unchanged; the two engines keep
separate state and timers.

```js
var mousetrap = new Mousetrap(document, { prefixTimeout: 800 });

// physical key position: fires on the KeyK key no matter which character
// the active layout produces (e.g. "k" on US, "л" on Russian)
mousetrap.bindDescriptor({ keyMode: 'code', key: 'KeyK' }, function(e) {
    console.log('physical KeyK, event.key =', e.key);
});

// produced character: fires whenever an event carries key === "k"
mousetrap.bindDescriptor({ keyMode: 'key', key: 'k' }, function(e) {
    console.log('character "k" from', e.code);
});

// modifiers are declared explicitly and must match exactly
mousetrap.bindDescriptor(
    { keyMode: 'code', key: 'KeyK', modifiers: ['ctrl'] },
    function() { console.log('ctrl + physical KeyK'); }
);

// multi-segment sequences, each segment may carry its own modifiers
mousetrap.bindDescriptor({
    keyMode: 'code',
    sequence: [
        { key: 'KeyG' },
        { key: 'KeyI', modifiers: ['shift'] }
    ]
}, function() { console.log('g then shift+i'); });
```

### Prefix conflicts

When a segment is both a complete short binding and a prefix of a longer
sequence, the short callback is deferred. Completing the long sequence within
the wait period fires only the long callback; when the period elapses the
short callback fires. A mismatched next key first settles the deferred short
binding, then that mismatching key is consumed exactly once as the start of a
new sequence (it is never dropped and never executed twice). One DOM event
completes at most one descriptor binding; among candidates the one with the
most matched segments wins, and on equal length the later registration wins.

The wait period defaults to 1000ms and can be configured per instance
(`new Mousetrap(el, { prefixTimeout })`) or per binding
(`prefixTimeout` in the descriptor).

### Repeat, IME, blur and layout changes

- Auto-repeat (`event.repeat`) never advances descriptor sequences or refires
  single-key descriptor bindings; legacy binding repeat behavior is unchanged.
- Between `compositionstart` and `compositionend` no descriptor command
  fires. Starting a composition immediately clears pending prefixes and
  deferred short callbacks; `compositionend` restores handling while keeping
  the bindings.
- `blur` clears pending sequence state but keeps the bindings.
- Browsers cannot be relied upon to detect layout switches, so call
  `mousetrap.notifyLayoutChange(token)` explicitly. Old prefixes and scheduled
  timer callbacks become invalid at once. `code` bindings still match the same
  physical key afterwards; `key` bindings are judged from the characters of
  subsequent events.

### Injectable clock

Pass a clock object with `setTimeout`, `clearTimeout` (and optionally `now`)
to the constructor, or replace it later with `setClock(clock)`. Timers
scheduled against a previous clock (or before a layout change) are
invalidated and become no-ops if they arrive late. This keeps tests fully
deterministic without real waiting; see `task_support/feature.test.cjs` for a
manual clock implementation and `examples/descriptor-bindings.html` for a
browser demo including IME notes.

## Documentation

Full documentation of the legacy interface can be found at https://craig.is/killing/mice
