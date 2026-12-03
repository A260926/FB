/**
 * Zero-width interactive code widgets (breakpoints, annotation marks, ...).
 *
 * A widget is a live DOM node that carries `data-code-widget` (or whatever
 * selector the caller configures) inside a highlighted code block. Widgets are
 * zero-width markers *of the source positions*:
 *
 *  - their own visible text never participates in lexing;
 *  - their logical position is the UTF-16 length of the body text preceding
 *    them in document order (JavaScript string indices are UTF-16 code units,
 *    which is exactly the coordinate system highlight.js uses);
 *  - the exact same element objects are reinserted after re-highlighting so
 *    event listeners, form state and attributes survive;
 *  - a marker may split an enclosing highlight <span> into two sibling spans
 *    with identical classes, but marker nodes are never cloned.
 */

/**
 * @typedef {Object} CodeWidget
 * @property {HTMLElement} el - the live marker node (identity must be preserved)
 * @property {number} offset - logical UTF-16 offset at the marker position
 */

/**
 * @typedef {Object} TextSegment
 * @property {Text} node - body text node
 * @property {number} start - logical offset where this text node begins
 */

/**
 * Collect the lexical body text and the widget markers of `root`.
 *
 * Walks in document order. Anything inside a matching marker subtree is opaque
 * and skipped entirely (markers are never recursively highlighted).
 *
 * @param {Element} root - the code block element
 * @param {string} selector - CSS selector matching widget nodes
 * @returns {{ body: string, widgets: CodeWidget[], segments: TextSegment[] }}
 */
export function collectCodeWidgets(root, selector) {
  /** @type {CodeWidget[]} */
  const widgets = [];
  /** @type {TextSegment[]} */
  const segments = [];
  let body = '';

  /**
   * @param {Node} node
   */
  const visit = (node) => {
    for (const child of node.childNodes) {
      if (child.nodeType === Node.ELEMENT_NODE && /** @type {Element} */ (child).matches(selector)) {
        // Marker position = UTF-16 length of every body character before it.
        widgets.push({ el: /** @type {HTMLElement} */ (child), offset: body.length });
        // Do not descend: marker content is not source and must not be highlighted.
        continue;
      }
      if (child.nodeType === Node.TEXT_NODE) {
        segments.push({ node: /** @type {Text} */ (child), start: body.length });
        body += child.data;
      } else if (child.nodeType === Node.ELEMENT_NODE) {
        visit(child);
      }
    }
  };

  visit(root);

  // Document order already gives ascending offsets; sort is a stable safety net
  // (Array.prototype.sort is stable in every supported browser/Node).
  widgets.sort((a, b) => a.offset - b.offset);

  return { body, widgets, segments };
}

/**
 * Resolve a logical body offset to a DOM point inside a collected tree.
 *
 * The coordinate convention is: offset `p` is the boundary before body
 * character `p`. A point at the end of a text segment is reported as the end
 * offset of that text node; offsets at segment starts map to the start of the
 * segment that begins there.
 *
 * @param {Element} root
 * @param {number} offset - logical UTF-16 offset in [0, body.length]
 * @param {{ segments: TextSegment[], body: string }} collected
 * @returns {{ node: Node, offset: number }}
 */
export function logicalToDomPoint(root, offset, collected) {
  const { segments } = collected;
  for (const segment of segments) {
    const length = segment.node.data.length;
    const end = segment.start + length;
    if (offset <= end) {
      const local = Math.max(0, Math.min(offset - segment.start, length));
      return { node: segment.node, offset: local };
    }
  }
  // Empty body (or offset past every segment): fall back to the root end.
  return { node: root, offset: root.childNodes.length };
}

/**
 * Map a live Selection/Random-access DOM point back to a logical body offset.
 * Returns `null` for points that cannot be mapped (e.g. inside a marker without
 * a known position).
 *
 * @param {Node} node
 * @param {number} offset
 * @param {TextSegment[]} segments
 * @param {CodeWidget[]} widgets
 * @returns {number | null}
 */
export function domPointToLogical(node, offset, segments, widgets) {
  if (node.nodeType === Node.TEXT_NODE) {
    const segment = segments.find((s) => s.node === node);
    if (segment) {
      return segment.start + Math.max(0, Math.min(offset, /** @type {Text} */ (node).data.length));
    }
    const owner = widgets.find((w) => w.el === node || w.el.contains(node));
    return owner ? owner.offset : null;
  }

  if (node.nodeType === Node.ELEMENT_NODE) {
    const element = /** @type {Element} */ (node);
    const children = element.childNodes;
    if (offset >= children.length) {
      // Point at the end of the element: use the end of its last body segment.
      const inside = segments.filter((s) => element.contains(s.node));
      if (inside.length) {
        const last = inside[inside.length - 1];
        return last.start + last.node.data.length;
      }
      const owner = widgets.find((w) => w.el === element || w.el.contains(element));
      return owner ? owner.offset : null;
    }
    const child = children[offset];
    if (child.nodeType === Node.TEXT_NODE) {
      const segment = segments.find((s) => s.node === child);
      if (segment) return segment.start;
    }
    const segment = segments.find((s) => child.contains(s.node));
    if (segment) return segment.start;
    const owner = widgets.find((w) => w.el === child || w.el.contains(child));
    if (owner) return owner.offset;
  }

  return null;
}

/**
 * Capture the current selection as a pair of logical body offsets
 * (`anchor` = selection base, `focus` = selection extent), preserving
 * direction via the distinction between the two.
 *
 * @param {Element} root
 * @param {TextSegment[]} segments
 * @param {CodeWidget[]} widgets
 * @param {Document} doc
 * @returns {{ anchor: number, focus: number } | null}
 */
export function captureLogicalSelection(root, segments, widgets, doc) {
  const selection = doc.getSelection ? doc.getSelection() : null;
  if (!selection || selection.rangeCount === 0) return null;
  const { anchorNode, anchorOffset, focusNode, focusOffset } = selection;
  if (!anchorNode || !focusNode) return null;
  if (!root.contains(anchorNode) || !root.contains(focusNode)) return null;

  const anchor = domPointToLogical(anchorNode, anchorOffset, segments, widgets);
  const focus = domPointToLogical(focusNode, focusOffset, segments, widgets);
  if (anchor === null || focus === null) return null;
  return { anchor, focus };
}

/**
 * Restore a selection previously captured with {@link captureLogicalSelection}.
 * Uses `setBaseAndExtent` so backward selections keep their direction.
 *
 * @param {Element} root
 * @param {{ anchor: number, focus: number }} saved
 * @param {string} selector
 * @param {Document} doc
 */
export function restoreLogicalSelection(root, saved, selector, doc) {
  const collected = collectCodeWidgets(root, selector);
  const anchorPoint = logicalToDomPoint(root, saved.anchor, collected);
  const focusPoint = logicalToDomPoint(root, saved.focus, collected);
  const selection = doc.getSelection ? doc.getSelection() : null;
  if (!selection) return;

  try {
    // setBaseAndExtent keeps anchor/base and focus/extent distinct, so a
    // selection made right-to-left is restored with the same direction.
    selection.setBaseAndExtent(anchorPoint.node, anchorPoint.offset, focusPoint.node, focusPoint.offset);
  } catch {
    const range = doc.createRange();
    range.setStart(anchorPoint.node, anchorPoint.offset);
    range.setEnd(focusPoint.node, focusPoint.offset);
    selection.removeAllRanges();
    selection.addRange(range);
  }
}

/**
 * Insert the live marker nodes into a parsed highlighted tree at their logical
 * offsets.
 *
 * Markers sharing an offset (adjacent markers) are inserted as one consecutive
 * group. When a marker falls inside a highlighted text run, the innermost
 * enclosing scope <span> is split into a prefix (the original element) and a
 * suffix clone carrying the same attributes/classes; the marker group sits
 * between them. Marker elements themselves are moved, never cloned.
 *
 * @param {Element} treeRoot - detached container holding `result.value` parsed DOM
 * @param {CodeWidget[]} widgets - markers sorted by offset (document order for ties)
 */
export function insertCodeWidgets(treeRoot, widgets) {
  const markerElements = new Set(widgets.map((w) => w.el));

  /**
   * Find the body text node / local offset for a logical position, ignoring
   * text inside marker subtrees that were already inserted.
   *
   * @param {number} target
   * @returns {{ node: Text | null, offset: number }}
   */
  const resolvePoint = (target) => {
    let position = 0;
    /** @type {Text | null} */
    let found = null;
    let local = 0;

    const walk = (node) => {
      if (found) return;
      for (const child of node.childNodes) {
        if (child.nodeType === Node.ELEMENT_NODE && markerElements.has(/** @type {Element} */ (child))) {
          continue; // marker subtree: no body text
        }
        if (child.nodeType === Node.TEXT_NODE) {
          const data = child.data;
          if (target <= position + data.length) {
            found = /** @type {Text} */ (child);
            local = Math.max(0, target - position);
            return;
          }
          position += data.length;
        } else if (child.nodeType === Node.ELEMENT_NODE) {
          walk(child);
        }
        if (found) return;
      }
    };
    walk(treeRoot);

    return { node: found, offset: local };
  };

  // Group markers by offset while preserving document order within a group.
  /** @type {Map<number, CodeWidget[]>} */
  const groups = new Map();
  for (const widget of widgets) {
    let group = groups.get(widget.offset);
    if (!group) {
      group = [];
      groups.set(widget.offset, group);
    }
    group.push(widget);
  }

  for (const [offset, group] of [...groups.entries()].sort((a, b) => a[0] - b[0])) {
    const { node: textNode, offset: localOffset } = resolvePoint(offset);
    if (!textNode) {
      // No body text at all: markers are simply appended to the root in order.
      for (const marker of group.map((w) => w.el)) {
        treeRoot.appendChild(marker);
      }
      continue;
    }
    insertGroupAtTextPoint(treeRoot, textNode, localOffset, group.map((w) => w.el));
  }
}

/**
 * Insert a consecutive group of marker elements at a text position, splitting
 * the immediately enclosing scope span when necessary.
 *
 * @param {Element} root
 * @param {Text} textNode
 * @param {number} k - character offset inside `textNode`
 * @param {HTMLElement[]} markers - live marker elements in display order
 */
function insertGroupAtTextPoint(root, textNode, k, markers) {
  // Establish a concrete boundary between a prefix and suffix text node.
  /** @type {Node} */
  let suffixFirstChild;
  if (k === 0) {
    // Boundary before the whole text node.
    suffixFirstChild = textNode;
  } else if (k >= textNode.data.length) {
    // Boundary after the whole text node.
    suffixFirstChild = textNode.nextSibling;
  } else {
    // Split: textNode keeps the prefix; the returned node is the suffix and is
    // inserted directly after textNode by splitText.
    textNode.splitText(k);
    suffixFirstChild = textNode.nextSibling;
  }

  const parent = textNode.parentNode;
  if (!parent) return;

  // Unscoped text at the root of the parsed tree: insert straight at boundary.
  if (parent === root) {
    for (const marker of markers) {
      root.insertBefore(marker, /** @type {Node | null} */ (suffixFirstChild));
    }
    return;
  }

  // The text sits inside a scope element (usually <span class="hljs-...">).
  const scope = /** @type {Element} */ (parent);
  const grandparent = scope.parentNode;
  if (!grandparent) return;

  if (suffixFirstChild === null) {
    // Boundary is at the very end of the scope: markers go after the scope.
    const reference = scope.nextSibling;
    for (const marker of markers) {
      grandparent.insertBefore(marker, reference);
    }
    return;
  }

  // Split the scope: clone its attributes/classes for the suffix side and move
  // the boundary node plus every following sibling into the clone.
  const suffixScope = scope.cloneNode(false);
  /** @type {Node | null} */
  let moving = /** @type {Node} */ (suffixFirstChild);
  while (moving) {
    const next = moving.nextSibling;
    suffixScope.appendChild(moving);
    moving = next;
  }

  grandparent.insertBefore(suffixScope, scope.nextSibling);

  // If the prefix scope became empty (the boundary was at its first child),
  // drop the empty wrapper so the markers sit directly at the split level.
  if (scope.childNodes.length === 0) {
    for (const marker of markers) {
      grandparent.insertBefore(marker, suffixScope);
    }
    grandparent.removeChild(scope);
  } else {
    for (const marker of markers) {
      grandparent.insertBefore(marker, suffixScope);
    }
  }
}

/**
 * Convenience helper for tests/tooling: return the logical offsets of the
 * current selection endpoints inside `root`.
 *
 * @param {Element} root
 * @param {string} selector
 * @param {Document} doc
 * @returns {{ anchor: number, focus: number, backward: boolean } | null}
 */
export function selectionLogicalEndpoints(root, selector, doc) {
  const collected = collectCodeWidgets(root, selector);
  const captured = captureLogicalSelection(root, collected.segments, collected.widgets, doc);
  if (!captured) return null;
  return { ...captured, backward: captured.anchor > captured.focus };
}

/**
 * Convenience helper for tests/tooling: set a selection from logical offsets.
 *
 * @param {Element} root
 * @param {number} start
 * @param {number} end
 * @param {string} selector
 * @param {Document} doc
 * @param {boolean} [backward] - make the selection run right-to-left
 */
export function setLogicalSelection(root, start, end, selector, doc, backward = false) {
  const collected = collectCodeWidgets(root, selector);
  const startPoint = logicalToDomPoint(root, start, collected);
  const endPoint = logicalToDomPoint(root, end, collected);
  const selection = doc.getSelection();
  if (!selection) return;
  const anchor = backward ? endPoint : startPoint;
  const focus = backward ? startPoint : endPoint;
  selection.setBaseAndExtent(anchor.node, anchor.offset, focus.node, focus.offset);
}
