/**
 * Physical keyboard input attribution.
 *
 * The hotkey entry point is a single `keydown` listener on the Document. Keyboard
 * events that cross open shadow roots are retargeted at shadow boundaries, so
 * `event.target` observed by the document listener is the shadow host (or the
 * first node in the outer tree), not the node that actually received the key.
 * The real input position is therefore recovered from the event's composed
 * propagation path (`event.composedPath()`), whose first entries are the true
 * target and every ancestor across shadow and slot boundaries.
 *
 * Only open shadow roots and a single Document are supported. Closed shadow
 * roots hide their interior from `composedPath()` and are intentionally not
 * handled.
 */

export interface InputContext {
  /** The real editing node: a text control (`textarea`/`select`/text `input`) or the nearest explicit `contenteditable` host. */
  readonly node: HTMLElement
  /** The id of {@link node}, used as the value matched against `data-hotkey-scope`; `''` when the node has no id. */
  readonly scopeId: string
  /** The physical root tree the node belongs to, i.e. `node.getRootNode()` (a `ShadowRoot` or the `Document`). */
  readonly root: Node
}

/**
 * The attribution owner of a key press. Sequences are bound to the real input
 * node and the root tree that owned the prefix when it started; non-input areas
 * all share the single global owner.
 */
export type KeyOwner =
  | {readonly kind: 'global'}
  | {readonly kind: 'input'; readonly node: HTMLElement; readonly root: Node; readonly scopeId: string}

function isElement(value: unknown): value is Element {
  return (
    typeof value === 'object' &&
    value !== null &&
    (value as Node).nodeType === 1 &&
    typeof (value as Element).getAttribute === 'function'
  )
}

/**
 * Matches the text-entry controls protected by the original hotkey rules:
 * `select`, `textarea`, and text-like `input` types (excluding submit/reset/
 * checkbox/radio/file). Unlike the legacy `isFormField` predicate this does not
 * treat `contenteditable` elements as form controls; editing hosts are resolved
 * separately so the nearest explicit `contenteditable` declaration wins.
 */
export function isTextFormControl(element: Element): boolean {
  const name = element.nodeName.toLowerCase()
  if (name === 'select' || name === 'textarea') return true
  if (name === 'input') {
    const type = (element.getAttribute('type') || '').toLowerCase()
    return (
      type !== 'submit' &&
      type !== 'reset' &&
      type !== 'checkbox' &&
      type !== 'radio' &&
      type !== 'file'
    )
  }
  return false
}

function composedPathOf(event: KeyboardEvent): Array<EventTarget | Node> {
  if (typeof event.composedPath === 'function') {
    try {
      const path = event.composedPath()
      if (path.length > 0) return path
    } catch {
      // Fall through to the target chain for environments without a working path.
    }
  }
  const path: Node[] = []
  let node: Node | null = (event.target as Node | null) ?? null
  while (node) {
    path.push(node)
    node = node.parentNode
  }
  return path
}

/**
 * Resolves the real input context of a keydown event by walking its composed
 * path from the true target outwards.
 *
 * - `textarea`, `select` and the text `input` types are the input node directly.
 * - A `contenteditable` attribute on an ancestor makes that element the
 *   editing host; events on descendant spans (including nested elements) are
 *   protected by it and its id is the scope.
 * - The nearest *explicit* `contenteditable="false"` subtree is a non-input
 *   island: it resolves to `null` even when an ancestor editing host is
 *   `contenteditable="true"` and would otherwise cover it. A nearer explicit
 *   `contenteditable="true"` inside such an island wins again.
 *
 * Returns `null` for non-input regions (ordinary buttons, body, islands, …).
 */
export function resolveInputContext(event: KeyboardEvent): InputContext | null {
  const path = composedPathOf(event)
  for (const entry of path) {
    if (!isElement(entry)) continue
    const element = entry as Element

    if (isTextFormControl(element)) {
      return {
        node: element as HTMLElement,
        scopeId: element.id || '',
        root: element.getRootNode()
      }
    }

    const contentEditable = element.getAttribute('contenteditable')
    if (contentEditable !== null) {
      // The first explicit declaration encountered while walking target-first is
      // the nearest one, so `false` marks a non-editable island immediately.
      if (contentEditable.toLowerCase() === 'false') return null
      return {
        node: element as HTMLElement,
        scopeId: element.id || '',
        root: element.getRootNode()
      }
    }
  }
  return null
}

/** Resolves the sequence attribution owner for a keydown event. */
export function resolveKeyOwner(event: KeyboardEvent): KeyOwner {
  const context = resolveInputContext(event)
  if (!context) return {kind: 'global'}
  return {kind: 'input', node: context.node, root: context.root, scopeId: context.scopeId}
}

/**
 * Owners are equal when a prefix may continue across the two key presses: the
 * same non-input global area, or the same real input node in the same physical
 * root tree. Moving the node to another root (for example between shadow roots)
 * changes its root and invalidates the prefix.
 */
export function keyOwnersEqual(a: KeyOwner | null, b: KeyOwner | null): boolean {
  if (a === b) return true
  if (a === null || b === null) return false
  if (a.kind !== b.kind) return false
  if (a.kind === 'global') return true
  return a.node === b.node && a.root === b.root
}
