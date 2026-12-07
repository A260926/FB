This module implements the state object of a ProseMirror editor, along
with the representation of the selection and the plugin abstraction.

### Editor State

ProseMirror keeps all editor state (the things, basically, that would
be required to create an editor just like the current one) in a single
[object](#state.EditorState). That object is updated (creating a new
state) by applying [transactions](#state.Transaction) to it.

@EditorState
@EditorStateConfig
@Transaction
@Command

### Selection

A ProseMirror selection can be one of several types. This module
defines types for classical [text selections](#state.TextSelection)
(of which cursors are a special case) and [_node_
selections](#state.NodeSelection), where a specific document node is
selected. It is possible to extend the editor with custom selection
types.

@Selection
@TextSelection
@MultiTextSelection
@NodeSelection
@AllSelection

@SelectionRange
@SelectionBookmark

### Multiple cursors with per-cursor marks

[`MultiTextSelection`](#state.MultiTextSelection) represents several
collapsed text cursors in one editor state. Create one with
`MultiTextSelection.create(doc, positions, primary)`, where `positions`
is an array of distinct integer positions inside inline content and
`primary` is an index into that array. The instance exposes
`positions` sorted ascending, empty `ranges` aligned with those
positions, and the reordered `primary` index; `anchor` and `head` point
at the primary cursor. It is registered under the JSON id
`"multiText"` (JSON shape `{type: "multiText", positions, primary}`)
and provides a mappable bookmark.

The pending input format of each cursor is kept in
[`EditorState.cursorMarks`](#state.EditorState.cursorMarks) and
[`Transaction.cursorMarks`](#state.Transaction.cursorMarks), a
read-only array aligned with the sorted positions. Each entry is a
`Mark` array (an empty array means the cursor explicitly uses no
marks) or `null` (inherit the marks at that cursor). The legacy
`storedMarks` field is the projection of the primary slot.
`Transaction.setCursorMarks(values)` replaces all slots;
`setStoredMarks`/`ensureMarks` broadcast one format to every cursor,
while `addStoredMark`/`removeStoredMark` edit each cursor's own
explicit or inherited marks independently. Coordinate-less
`insertText`, `replaceSelectionWith` and closed inline
`replaceSelection` broadcasts insert at every cursor, after which each
cursor sits at its insertion end and the primary stays the same. When
document steps map or merge cursors, the mark slots follow the
surviving cursor; a merge group keeps the original primary slot when
it is part of the group, otherwise the slot with the smallest ascending
index. If the primary cursor has no text landing, the selection falls
back to an ordinary `Selection` near its mapped position and
`cursorMarks` becomes `null`.

### Plugin System

To make it easy to package and enable extra editor functionality,
ProseMirror has a plugin system.

@PluginSpec
@StateField
@PluginView
@Plugin
@PluginKey
