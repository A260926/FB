## Details

The compound-split command is a graph-editor operation for ungrouping a compound parent node (`shell`). When `cy.splitCompound(target, options)` is run, the shell's **direct children** are promoted to the shell's own parent (or to the root level when the shell is a top-level compound), and the now-empty shell is deleted.

```js
const record = cy.splitCompound('#team-alpha', {
  mapShellEdge(edge, info){
    // Return the direct child that should take over the shell endpoint.
    return edge.data('splitTo');
  }
});

// The returned record is the undoable structural snapshot:
record.undo();   // restore parent relations, endpoints, order, positions, selection
record.redo();   // re-apply the split
```

### Position stability

A node's stored position in Cytoscape.js is its absolute model position, independent of its compound parent. Reparenting the promoted children therefore leaves every child at exactly the same model (and screen) position --- the graph does not jump. Compound rectangles of promoted compound children are re-derived from their own unchanged descendants.

### Edge mapping is explicit

Edges connected to the shell are **never** attached to an arbitrary child (and never to the first child). The caller supplies `options.mapShellEdge(edge, info)`, which is invoked once per shell-incident edge during planning and must return one of the shell's direct children (a node, an id, or a `{ source, target }` map for a shell self-loop). The `info` argument provides `shell`, `children`, `childIds`, `shellSides` and `side`.

Every mapping, the compound ancestor relations and the self-loop policy are validated **before** any mutation. If validation fails, a `CompoundSplitValidationError` (with an `issues` array) is thrown and the graph is untouched.

Policies:

* `unmappedEdges`: `'reject'` (default) aborts when a shell edge has no mapping; `'delete'` removes the unmapped edges as part of the command (their full JSON is stored in the record for undo).
* `selfLoops`: `'reject'` (default) aborts if a redirect would create a self-loop; `'allow'` keeps it; `'delete'` removes the edge.
* `selectAfter`: `'children'` (default) selects the promoted direct children; `'keep'` preserves the surviving selection; `'none'` clears it.
* `stopLayouts`: `true` (default) stops layouts still active on the core before committing, so late layout frames cannot keep moving the promoted nodes.

### Undo records and conflict-aware restoration

The return value is a plain JSON-safe record (with `undo()` / `redo()` methods attached) capturing: the shell snapshot and its former parent, the ordered direct children with their positions, every redirected edge's old/new endpoints, every deleted edge snapshot, the pre/post selection ids, the global element order, and the layout coordination metadata.

`record.undo()` (or `cy.undoCompoundSplit(record)`) checks every owned object against the post-commit state before restoring it. If another edit reparented, moved, reconnected, removed or re-added one of the command's objects, that object is left as the other edit left it and a conflict entry (`{ code, message, ... }`) is returned in `result.conflicts` (and reported via `options.onConflict`). The rest of the command is still restored. This makes undo safe in an editor where other commands may have run between the split and its undo.

The command emits the `compoundsplit` event on the core (payload `{ record }`), and `compoundsplitundo` / `compoundsplitredo` events for undo/redo.

A complete interactive example with a nested grouping graph is included in the repository at `debug/compound-split.html` (run `npm run watch` and open the debug page, or serve the repo root and open `/debug/compound-split.html` after `npm run build:umd`).

## Examples

Split the single selected compound parent, mapping shell edges through caller data:

```js
cy.$('#team-alpha').select();

const record = cy.splitCompound({
  mapShellEdge(edge){
    // Your editor's mapping table, e.g. edge.data('mappedChildId').
    return edge.data('splitTo');
  }
});
```

Validate a plan without committing:

```js
try {
  const plan = cy.planCompoundSplit('#team-alpha', { mapShellEdge });
  console.log(plan.children.map(c => c.id));
  console.log(plan.edges);
} catch (err) {
  // err.name === 'CompoundSplitValidationError'
  err.issues.forEach(i => console.warn(i.code, i.message));
}
```

Conflict-aware undo with a UI report:

```js
const result = record.undo({
  onConflict(conflict){
    editor.log('Undo conflict: ' + conflict.code + ' - ' + conflict.message);
  }
});

if (result.conflicts.length === 0) {
  editor.log('Split fully undone.');
} else {
  editor.log('Undone with ' + result.conflicts.length + ' conflict(s); concurrent edits were preserved.');
}
```

Split while an animated layout is running (the command stops the active layout):

```js
const layout = cy.layout({ name: 'cose', animate: true }).run();

// ...some time later, while layout frames are still scheduled...
const record = cy.splitCompound('#team-alpha', {
  mapShellEdge,
  stopLayouts: true // default
});

// layout.stopped === true; stale frames cannot write the deleted shell or
// restore the old parent relations.
```
