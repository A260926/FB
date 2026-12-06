# Branch Plugin

The branch plugin adds optional "branching navigation" to a presentation: from a step the
presenter can jump to one of several named target steps, and later walk back along the actual
visit history, with each visit remembering its own substep scene.

## Declaring branches

On any step, set `data-branches` to a JSON object mapping a display name to a target step id:

```html
<div id="A" class="step"
     data-branches='{"细讲": "B", "略过": "C"}'>
  ...
</div>
```

If the presentation includes the toolbar plugin (`<div id="impress-toolbar"></div>`), the
branch names appear as buttons there, together with a **返回来路** button. The buttons are
ordinary `<button>` elements, so they work with the keyboard (Tab to focus, Enter or Space to
activate). The branch name is used verbatim as the button text.

## JavaScript API

The same functionality is available for custom controls:

```js
var api = impress();
api.init();

api.branch( "细讲" );   // jump to the step id mapped from the name on the current step
api.branchBack();      // return to the previous visit in the branch history
```

Both functions return the target step element on success and `false` otherwise. They return
`false` (without queuing anything) when:

- a transition is still in progress,
- the branch name is not declared on the current step,
- the target step does not exist,
- the target is the current step itself,
- the history is empty when calling `branchBack()`,
- a pre-stepleave plugin aborts the transition.

## How the history works

The history is a stack of **visits**, keyed by access order rather than DOM order.

- A branch choice jumps straight to its target, even if the current step's substeps have not
  all been shown.
- `branchBack()` returns along the actual visits. After `A -> B -> C`, going back lands on B;
  after `A -> C`, going back lands on A.
- The same step can be visited independently more than once. In `A -> B -> A` the two visits
  to A are separate records. Going back from the second A restores B, and going back again
  restores the first A with the substep scene it had when it was left.
- When a visit is left via a branch, its substep scene (which `.substep` elements carry
  `substep-visible` and which one carries `substep-active`, including the same-group display
  rule from `data-substep-order`) is saved in the plugin's own visit record. It is restored
  when that visit is reached again via `branchBack()`. State is never stored on the shared
  step DOM element, so visits of the same step cannot contaminate each other.
- After returning, choosing another branch starts a new segment: the visits that had been
  branched away from and then popped are not kept.

A normal `goto()`, hash navigation, or a `next()`/`prev()` that really moves to another step
ends the current branch segment and clears the history. Showing or hiding substeps within the
same page does not leave the page, so it does not affect the history.

## Events

The plugin triggers the following events on `document`:

| Event | Detail |
| --- | --- |
| `impress:branch:take` | `{ name, from, target }` after a branch jump starts |
| `impress:branch:back` | `{ target, branch }` after a back jump starts |
| `impress:branch:historychange` | `{ reason, stack }`, reason is `take`, `back` or `end` |
| `impress:branch:rejected` | `{ reason, name }` when an API call was refused |

Presentations that do not use `data-branches` are unaffected, and after `tear()` followed by
`init()` no history or toolbar controls survive from the previous run.

## Demo

See [examples/branches](../../examples/branches/index.html) for a clickable presentation
exercising branches, back navigation and substep restoration. An automated walkthrough of the
same scenarios is available via `node tools/run-branch-history.cjs`.
