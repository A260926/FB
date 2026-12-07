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
@convertSelectedList
@splitListItem
@splitListItemKeepMarks
@liftListItem
@sinkListItem

## Switching the list style of a selection

[`convertSelectedList`](#schema-list.convertSelectedList) creates a
command that turns the whole selected layer into one list of the given
type. It understands selections that span consecutive paragraphs and
lists of either type inside one container, as well as consecutive items
of a single list. Selecting any text inside a list item converts the
whole item, keeping nested lists, later paragraphs, inline nodes and
marks; plain paragraphs each become a new item. Unselected parts of
partially converted lists keep their type, attributes and numbering,
and compatible same-type neighbors at the edges are merged when their
attributes match and ordered numbering connects.

A toolbar can wire the two list styles to buttons like this:

```javascript
import {EditorState, Plugin} from "prosemirror-state"
import {EditorView} from "prosemirror-view"
import {convertSelectedList} from "prosemirror-schema-list"

// Build the commands once, passing the node types from your schema.
const convertToBullet = convertSelectedList(mySchema.nodes.bullet_list)
const convertToOrdered = convertSelectedList(mySchema.nodes.ordered_list)

const bulletButton = document.querySelector("#bullet-list")
const orderedButton = document.querySelector("#ordered-list")

function syncToolbar(view) {
  // Calling a command without a dispatch function only queries it.
  bulletButton.disabled = !convertToBullet(view.state)
  orderedButton.disabled = !convertToOrdered(view.state)
}

const view = new EditorView(document.querySelector("#editor"), {
  state: EditorState.create({
    doc,
    schema: mySchema,
    plugins: [new Plugin({view: editorView => ({update: () => syncToolbar(editorView)})})]
  })
})

bulletButton.addEventListener("click", () => {
  if (convertToBullet(view.state, tr => view.dispatch(tr))) view.focus()
})
orderedButton.addEventListener("click", () => {
  if (convertToOrdered(view.state, tr => view.dispatch(tr))) view.focus()
})

syncToolbar(view)
```

The command is a standard [Command](#commands): with a dispatch function
it applies exactly one transaction and returns `true` on success; without
one it only reports whether the conversion is possible. It returns
`false` (and dispatches nothing) when the selection crosses containers
or parent items, contains blocks other than paragraphs and lists, is not
representable in the schema, or would leave the document unchanged.
