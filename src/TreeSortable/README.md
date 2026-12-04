## TreeSortable

TreeSortable is built on top of Draggable and allows re-parenting of nested lists, e.g. the layer
panel of a page builder. It works on a root `ol` whose `li[data-node]` children each own a
`[data-row]` title row and a (possibly empty) direct `ol[data-children]` list. Collapsed nodes
carry a `data-collapsed` attribute.

Dragging only starts from the title row and always carries the whole subtree. While dragging, only
the temporary preview copy is moved around; the original node and all of its descendants keep their
identity, listeners and sibling order once dropped.

Drop positions are derived from the height of the hovered title row (never from a subtree's outer
frame): the top third inserts before the node, the bottom third inserts after it, and the middle
third makes the node the new parent, appended as its last child. Dropping directly into an empty
root list is allowed. A node can never be dropped into itself or its descendants — including
descendants of the temporary preview copy — so cycles cannot be formed.

Resting on the middle zone of a collapsed node for `expandDelay` (default `400`ms) temporarily
expands it so the preview can enter. Leaving the row, moving to the top or bottom zone, leaving the
tree, or a rejected candidate cancels the wait. Branches that were expanded automatically during a
drag are restored on cancel; on drop only the expansions needed to house the new subtree are kept.
Branches toggled through `setExpanded` (e.g. the panel's own expand buttons) are always left as
they are.

`cancel()`, `Escape`, touch cancel and `destroy()` during a drag all return the dragged node to the
list and sibling position it started from.

### Usage

- NPM:

```js
import {TreeSortable} from '@shopify/draggable';
// Or
import TreeSortable from '@shopify/draggable/build/esm/TreeSortable/TreeSortable';

const treeSortable = new TreeSortable(document.querySelector('ol.tree'), {
  expandDelay: 400,
});

treeSortable.on('tree:move', (event) => {
  // reject drops into locked sections
  if (event.parent.parentElement.hasAttribute('data-locked')) {
    event.cancel();
  }
});
```

- Browser (Standalone):

```html
<script src="https://cdn.jsdelivr.net/npm/@shopify/draggable/build/umd/index.min.js"></script>
<script>
  const treeSortable = new Draggable.TreeSortable(document.querySelector('ol.tree'));
</script>
```

A manually operable example lives at [`examples/tree-sortable.html`](../../examples/tree-sortable.html).

### API

Check out [Draggables API](../Draggable#api) for the base API

| Method                                       | Description                                                              |
| -------------------------------------------- | ------------------------------------------------------------------------ |
| `treeSortable.setExpanded(node, expanded)`   | Expands or collapses a node, meant for the panel's own expand buttons    |
| `treeSortable.cancel()`                      | Cancels the current drag and returns the node to its start position      |

### Options

Check out [Draggables options](../Draggable#options) for the base options

| Option              | Description                                             | Default          |
| ------------------- | ------------------------------------------------------- | ---------------- |
| `draggable`         | Selector for tree nodes                                 | `'li[data-node]'` |
| `handle`            | Selector for the drag handle                            | `'[data-row]'`   |
| `expandDelay`       | Milliseconds before a collapsed node temporarily expands | `400`            |

### Events

Check out [Draggables events](../Draggable#events) for base events

| Name                      | Description                                                                                     | Cancelable | Cancelable action          |
| ------------------------- | ----------------------------------------------------------------------------------------------- | ---------- | -------------------------- |
| [`tree:move`][treemove]   | Fired when the drop candidate actually changes, before the DOM is updated. Exposes `node`, `parent` and `before` | true       | Rejects the candidate position |

[treemove]: TreeSortableEvent
