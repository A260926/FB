Branches Plugin
===============

The branches plugin lets a presenter declare optional "branch" destinations on a step and walk
back along the **actual visit order**, while preserving the substep state of every visit.

Declaring branches
------------------

Add a `data-branches` attribute whose value is a JSON object mapping a human readable name to a
target step id:

```html
<div id="A" class="step"
     data-branches='{ "In detail": "B", "Skip": "C" }'>
```

If the page contains the shared toolbar (`<div id="impress-toolbar"></div>`, see the
[toolbar plugin](../toolbar/README.md)), the plugin renders:

* one button per declared branch, labelled with the branch name (real `<button>` elements, so
  they work with the keyboard as well as the mouse),
* a persistent **Back** button that returns along the visit history.

The buttons are disabled while a transition is in progress.

JavaScript API
--------------

The same operations are available on the impress API, for building custom controls:

```javascript
var api = impress();

// Jump to the target registered under "In detail" on the current step.
// Returns the target step element, or false if nothing happened.
api.branch( "In detail" );

// Return to the most recent visit, restoring its substep state.
// Returns the target step element, or false when there is nothing to go back to.
api.branchBack();
```

Both methods return `false` (and change nothing) when:

* a transition is currently running,
* the named branch does not exist, its target step does not exist, or it is the current step,
* the back history is empty,
* a pre-stepleave plugin aborts the transition.

How the history works
---------------------

A branch navigation jumps **directly** to its target; you do not have to finish the substeps of
the current step first. Every time a branch leaves a step, that visit is pushed onto a history
stack together with a snapshot of its substep state (which `.substep` elements carry
`substep-visible` and which group carries `substep-active`).

`branchBack()` pops the most recent visit and returns to it, restoring the saved state. Because
the state is stored in plain per-visit arrays rather than on the shared step element, visiting
the same step twice keeps two independent states:

```
A (reveal group 1) -> B -> A (fresh, nothing revealed)
```

Going back from the second `A` returns to `B`, and going back again returns to the *first* `A`
with its first group restored.

After returning all the way, choosing another branch starts a new trail; the trail you just
backed out of is abandoned.

The history is ended (cleared) by ordinary `goto()`, hash navigation, and a `next()`/`prev()`
that really crosses to another step. Revealing or hiding substeps within the same step does not
end it.

Only a branch transition that actually commits is recorded. If a pre-stepleave plugin rejects
the transition, or the request is invalid or made mid-transition, neither the history nor any
substep state is changed.

Substeps and `data-substep-order`
---------------------------------

The saved snapshots preserve the grouping rules of the
[substep plugin](../substep/README.md): all previously shown groups stay
`substep-visible`, while only the most recently shown group is `substep-active`. On a brand new
visit (not a back navigation) all substeps start hidden, even when revisiting a step element
that was expanded during an earlier visit.

Teardown
--------

All listeners are registered through the garbage collection library and the toolbar widgets are
removed on `tear()`, so a later `init()` starts with an empty history and exactly one set of
controls.

Author
------

Released under the MIT license.
