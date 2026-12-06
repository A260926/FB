An implementation of an undo/redo history for ProseMirror. This
history is _selective_, meaning it does not just roll back to a
previous state but can undo some changes while keeping other, later
changes intact. (This is necessary for collaborative editing, and
comes up in other situations as well.)

@history

@undo

@redo

@undoNoScroll

@redoNoScroll

@undoDepth

@redoDepth

@closeHistory

@isHistoryTransaction

# Branching history

By default the history is linear: once you undo something and then type
new text, the events that were undone can no longer be redone. Pass
`branching: true` to keep those alternative writing paths around as a
tree of history events.

```javascript
import {history} from "prosemirror-history"
const plugin = history({branching: true})
```

With branching enabled, [`undo`](#history.undo) walks back along the
current writing path, exactly as before. But when you type after
undoing, instead of discarding the old redo path, the editor grows a
new branch. The document then has more than one possible future at the
point you undid to.

`redo` still works, and follows the most recently used branch at the
current position. To present the available alternatives in a UI, query
them with [`redoBranches`](#history.redoBranches):

```javascript
import {redoBranches, redoBranch} from "prosemirror-history"

// At a history node with several outgoing alternatives this returns
// one description per alternative, for example:
//   [{id: 7, depth: 1}, {id: 12, depth: 3}]
const branches = redoBranches(state)
```

Each description has a stable `id` (a number) and a `depth`: the number
of events that can be redone in one continuous sequence when taking
that branch, following the default branch at every later node.

Move forward along a specific alternative with the command returned by
[`redoBranch`](#history.redoBranch):

```javascript
// Advance one event along the branch with the given id.
view.dispatch(redoBranch(branches[0].id))
```

The id only refers to a branch that is a direct alternative of the
current history node. If there is no such branch (the id is unknown or
belongs to a different node), the command returns `false` and does not
dispatch a transaction. Like other ProseMirror commands, calling it
without a `dispatch` argument only checks availability and never changes
the default branch or any history state.

Branch ids stay stable across undo/redo round trips, branch queries and
transactions that do not change the document. They are never reused or
renumbered while the corresponding edge is retained; an edge that is
released by the history-depth limit simply stops being returned.

Edits made with `"addToHistory": false` (or rebased remote changes)
apply immediately and are shared by every branch — switching branches
keeps them, while the steps and selection bookmarks of the hidden
branches are moved through the change's position maps rather than
rebuilt from stored documents.

When `branching` is omitted or false the plugin keeps the classic
linear undo/redo behavior, and the branching helpers return empty
results / `false`.

@redoBranches

@redoBranch
