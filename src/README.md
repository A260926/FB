This module exports list-related schema elements and commands. The
commands assume lists to be nestable, with the restriction that the
first child of a list item is a plain paragraph.

These are the node specs:

@orderedList
@bulletList
@listItem

@addListNodes

Using this would look something like this:

```javascript
const mySchema = new Schema({
  nodes: addListNodes(baseSchema.spec.nodes, "paragraph block*", "block"),
  marks: baseSchema.spec.marks
})
```

The following functions are [commands](/docs/guide/#commands) and utilities:

@wrapInList
@wrapRangeInList
@splitListItem
@splitListItemKeepMarks
@liftListItem
@sinkListItem
@convertSelectedList

## Converting the selected blocks to a list

`convertSelectedList` turns the paragraphs and list items covered by
the selection into a single list of a given type. A toolbar button
that switches the selected content between bullet and ordered lists
could use it like this:

```javascript
import {convertSelectedList} from "prosemirror-schema-list"

// `view` is an EditorView; the schema uses the list node names from
// `addListNodes`.
function switchListType(view, listTypeName) {
  let listType = view.state.schema.nodes[listTypeName]
  let command = convertSelectedList(listType)
  // Query first to decide whether the button is enabled, then run it.
  if (command(view.state)) command(view.state, tr => view.dispatch(tr))
}

// Wire the buttons up, for example:
// bulletButton.addEventListener("click", () =>
//   switchListType(view, "bullet_list"))
// orderedButton.addEventListener("click", () =>
//   switchListType(view, "ordered_list"))
```

The command follows the usual command convention: calling it without a
`dispatch` argument only reports whether the conversion is possible,
without touching the document. It returns `false` (and dispatches no
transaction) when the selection cannot be represented as one level of
paragraphs and list items, when the schema rejects the result, or when
the document would not actually change.

