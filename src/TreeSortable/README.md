# TreeSortable

TreeSortable is built on top of Draggable and allows you to re-parent nested
tree nodes. A node can only be picked up by its title row and it carries its
complete subtree while dragging. On top of the draggable events it fires a
cancelable `tree:move` event before every actual candidate change.

The drop zone is derived from the title row height, not the subtree outline:

- **top third**: insert before the hovered node
- **bottom third**: insert after the hovered node
- **middle third**: append as the last child of the hovered node

Hovering the middle third of a collapsed node keeps waiting for
`options.expandDelay` (default `400`ms), then expands the branch temporarily.
Branches opened this way collapse again when the drag ends, unless they end up
containing the moved subtree. Use `setExpanded(node, expanded)` for the
panel's own expand button; those toggles are treated as user intent.

The expected markup is a root `ol` where every `li[data-node]` has a direct
`[data-row]` title row and a direct, optionally empty `ol[data-children]`
list. Collapsed nodes carry a `data-collapsed` attribute.

```html
<ol data-root>
  <li data-node>
    <div data-row>Home</div>
    <ol data-children>
      <li data-node><div data-row>Hero</div></li>
    </ol>
  </li>
</ol>
```

### Usage

- NPM:

```js
import {TreeSortable} from '@shopify/draggable';

const treeSortable = new TreeSortable(document.querySelector('[data-root]'), {
  expandDelay: 400,
});

treeSortable.on('tree:move', ({node, parent, before}) => {
  // call event.cancel() to reject the candidate
});
```

### Events

| Event        | Cancelable | Data                                                  |
| ------------ | ---------- | ----------------------------------------------------- |
| `tree:move`  | true       | `node`, receiving `parent` list, `before` reference  |

### Options

| Option        | Type   | Default | Description                                            |
| ------------- | ------ | ------- | ----------------------------------------------------- |
| `expandDelay` | Number | `400`   | Hover time before a collapsed branch opens temporarily |
