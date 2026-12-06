# Dual-document popover

This example renders one Snabbdom tree whose nodes are born in two
different `Document` objects, the way an admin page might keep its
popover layer inside a separate document (an iframe or an embedded
view). A single `patch` function drives both documents — there is no
global `document` swapping and no manual environment switch between
patches.

## Document selection rules

1. **Ordinary root.** The patch root inherits the document of the real
   element it replaces (`oldVnode.elm.ownerDocument`). Every normal
   child — HTML element, namespaced SVG element, text node and comment —
   is created through that document's `createElement`,
   `createElementNS`, `createTextNode` or `createComment`.
2. **`attachTo(target, vnode)`.** The real subtree is created in
   `target.ownerDocument`. The placeholder span that keeps the vnode's
   logical position is still created in the enclosing parent container's
   document, so the logical tree stays homogeneous.
3. **Nested `attachTo`.** Each external node overrides the active
   document with its own fixed target for its own subtree. In this
   example the overlay panel lives in the overlay document, while a
   nested `attachTo` points back at a container in the app document, so
   that inner subtree is created in the app document again. Its
   placeholder remains in the overlay document.
4. **Later patches.** Nodes added on an incremental patch follow the
   real insertion parent's document, so new SVG, text and comment nodes
   appended inside an already mounted overlay panel are created in the
   overlay document. Existing nodes are reused; the panel element is not
   rebuilt.
5. **Reentrant patches.** Hooks that synchronously call `patch` on
   another root push their own document scope and restore the outer one
   on return (including when the inner patch throws), so the outer walk
   keeps creating in its own document.

Open `index.html` in a browser, then use the button to run an
incremental patch. The log reports the owning document of the panel,
both placeholders, the nested subtree and the nodes added later.
