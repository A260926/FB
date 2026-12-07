# noUiSlider

noUiSlider is a lightweight JavaScript range slider.

- **Accessible** with `aria` and keyboard support
- GPU animated: no reflows, so fast; even on older devices
- All modern browsers and IE > 9 are supported
- **No dependencies**
- Fully **responsive**
- **Multi-touch support** on Android, iOS and Windows devices
- Tons of [examples](https://refreshless.com/nouislider/examples) and answered [Stack Overflow questions](https://stackoverflow.com/questions/tagged/nouislider)

License
-------
noUiSlider is licensed [MIT](https://choosealicense.com/licenses/mit/).

It can be used **for free** and **without any attribution**, in any personal or commercial project.

[Documentation](https://refreshless.com/nouislider/)
-------
An extensive documentation, including **examples**, **options** and **configuration details**, is available here:

[noUiSlider documentation](https://refreshless.com/nouislider/).

Value groups (`valueGroups`)
----------------------------

Quota-style sliders often need several thresholds whose **value differences
must stay exactly constant**, even when the range is divided into segments
with different steps. The `valueGroups` creation option does this:

```js
noUiSlider.create(slider, {
    start: [10, 70, 180, 280],
    range: {
        min: [0, 1],      // segment 0..60, step 1
        '40%': [60, 5],   // segment 60..160, step 5
        '70%': [160, 20], // segment 160..300, step 20
        max: 300,
    },
    margin: 10,
    valueGroups: [[0, 1, 2]], // handles 0, 1 and 2 move as one rigid group
});
```

Each group lists at least two **consecutive** handle indexes, ascending,
without duplicates; groups must not overlap and are fixed for the lifetime
of the instance. When any member is moved — by dragging, tapping, the
keyboard or the API — the target position of that handle is converted to a
requested value delta and the **whole group translates by one common legal
delta**: every member lands on a legal step of the segment it ends up in,
while the range, `padding` and the `margin`/`limit` towards handles outside
the group are all respected. The chosen delta is the one closest to the
request without exceeding it; if there is none, nothing moves. Solving is
done with exact integer arithmetic and never iterates over the range, so
value spans up to 10^12 are supported.

Group mode adds these rules on top of the regular ones:

- Range breakpoints, `start`, `margin`/`limit`/`padding` and all segment
  steps must be safe integers; every non-max segment needs an explicit
  positive integer step in its `range` entry.
- `start` values must be legal values of the range, and the complete start
  state must satisfy the group constraints.
- The `fixed`, `drag`, `drag-all`, `smooth-steps`, `snap` and
  `unconstrained` behaviours (and the `snap` option) are not accepted.
- Arrow keys move to the next common legal position, PageUp/PageDown
  advance `keyboardPageMultiplier` positions, Home/End go to the farthest
  legal position; RTL and vertical rules are unchanged.
- `setHandle` on a group member uses the same constraint solving (and
  `exactInput` cannot bypass it). `set` may drive a whole group from one
  explicit member value; conflicting deltas within a group throw, and if
  the complete resulting state is not legal the entire call is rejected
  without writing anything.
- All group values, the DOM and ARIA attributes settle before events are
  fired per member, so listeners calling `get()` always observe the
  complete new state. No `slide`/`change`/`set` events are fired when
  nothing moves or an input is rejected. Value differences are exact
  (tolerance 1e-7).
- `updateOptions` validates the complete candidate (new configuration plus
  the values it would set) before applying it: groups cannot be split and
  their value differences cannot change. A failed update keeps the previous
  configuration, values, DOM and events. A successful update ends any
  active drag and discards its listeners and start points, so late
  move/end events cannot change values back or fire `end` twice.
  `destroy` cleans up the same way.

See `task_support/groups-demo.html` for a live example with a group of
three handles spanning different step segments plus an out-of-group
neighbour.

The group constraint solver lives in `src/nouislider.groups.ts` as a
reusable module and is wired into the spectrum, dragging, keyboard, API
and configuration entry points of `src/nouislider.ts`.

Contributing
------------

See [Contributing](CONTRIBUTING.md).

Sponsorship
-----------

noUiSlider is a stable project that still receives a lot of feature requests. A lot of these are interesting, but require a good amount of effort to implement, test and document. Sponsorship of this project will allow me to spend some more of my time on these feature requests.

Please consider sponsoring the project by clicking the "❤ Sponsor" button above. Thanks!

Tooling
-------

Cross-browser testing kindly provided by BrowserStack.

[![Tested with BrowserStack](documentation/assets/browserstack-logo-380x90.png)](http://browserstack.com/)
