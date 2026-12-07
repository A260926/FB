import { VNode } from "./vnode";

export const HTML_NS = "http://www.w3.org/1999/xhtml";
export const SVG_NS = "http://www.w3.org/2000/svg";
export const MATHML_NS = "http://www.w3.org/1998/Math/MathML";

function asciiLowerCase(value: string): string {
  return value.replace(/[A-Z]/g, (ch) => ch.toLowerCase());
}

/**
 * Returns the tag portion of a snabbdom selector, e.g. `div` for
 * `div#id.class`. This mirrors the selector parsing used when elements are
 * created.
 */
export function selectorTag(sel: string | undefined): string | undefined {
  if (sel === undefined) return undefined;
  const hashIdx = sel.indexOf("#");
  const dotIdx = sel.indexOf(".", hashIdx);
  const hash = hashIdx > 0 ? hashIdx : sel.length;
  const dot = dotIdx > 0 ? dotIdx : sel.length;
  return hashIdx !== -1 || dotIdx !== -1
    ? sel.slice(0, Math.min(hash, dot))
    : sel;
}

export function isHtmlNamespace(ns: string | undefined): boolean {
  return ns === undefined || ns === HTML_NS;
}

/**
 * Vnodes whose `data.ns` was derived from context rather than supplied by the
 * caller. A plain `data.ns` property cannot tell the two apart, and a subtree
 * built bottom-up (e.g. `h("svg")` before it is placed inside `h("math")`)
 * must be re-resolved against its final context. Explicitly supplied
 * namespaces are never recorded here and therefore always win.
 */
const inferredNamespaces = new WeakSet<object>();

/**
 * Applies the namespace implied by the vnode's own tag when it is rendered
 * in a plain HTML context: `svg` starts SVG and `math` starts MathML. Other
 * tags keep the surrounding context.
 */
export function namespaceForTag(
  sel: string | undefined
): string | undefined {
  const tag = selectorTag(sel);
  if (tag === undefined) return undefined;
  const lower = asciiLowerCase(tag);
  if (lower === "svg") return SVG_NS;
  if (lower === "math") return MATHML_NS;
  return undefined;
}

/**
 * `annotation-xml` switches its children back to HTML for the two encodings
 * named by the MathML integration point. The encoding value is compared
 * ASCII case-insensitively.
 */
function isHtmlAnnotation(data: any): boolean {
  const attrs = data.attrs;
  if (attrs === undefined || attrs.encoding === undefined) return false;
  const value = asciiLowerCase(String(attrs.encoding));
  return value === "text/html" || value === "application/xhtml+xml";
}

/**
 * Attach `data.ns` to a vnode and its descendants according to the markup
 * integration rules.
 *
 * An explicitly supplied `data.ns` decides the vnode's own namespace and its
 * descendants inherit the resulting context. Without an explicit namespace,
 * the inherited context wins; a plainly HTML context starts SVG for `svg`
 * roots and MathML for `math` roots. Fragments (`sel` undefined) are
 * transparent and pass the context straight to their children.
 */
export function applyNamespace(
  data: any,
  children: Array<VNode | string> | undefined,
  sel: string | undefined,
  inheritedNs: string | undefined
): void {
  if (data === undefined) return;

  // A fragment (sel === undefined) does not create an element, so it is
  // transparent for namespaces: its children resolve against the same
  // context the fragment itself was placed in.
  if (sel === undefined) {
    if (children === undefined) return;
    for (let i = 0; i < children.length; ++i) {
      const child = children[i];
      if (typeof child === "string") continue;
      if (child === undefined || child === null) continue;
      if (child.sel === undefined) continue;
      if (child.data === undefined) child.data = {};
      applyNamespace(child.data, child.children, child.sel, inheritedNs);
    }
    return;
  }

  let namespace: string | undefined;
  const explicit =
    data.ns !== undefined && !inferredNamespaces.has(data);
  if (explicit) {
    namespace = data.ns;
  } else if (
    inheritedNs !== undefined &&
    !isHtmlNamespace(inheritedNs)
  ) {
    namespace = inheritedNs;
  } else {
    namespace = namespaceForTag(sel);
  }

  if (namespace !== undefined) {
    data.ns = namespace;
    if (!explicit) inferredNamespaces.add(data);
  } else if (inferredNamespaces.has(data)) {
    inferredNamespaces.delete(data);
    delete data.ns;
  }

  const tag = selectorTag(sel);
  let childContext: string | undefined = namespace;
  if (isHtmlNamespace(namespace)) {
    // HTML context, or an explicit XHTML namespace: children are HTML unless
    // they establish a foreign namespace of their own.
    childContext = undefined;
  } else if (namespace === SVG_NS && tag === "foreignObject") {
    // SVG element names are case-sensitive; only the real foreignObject
    // element switches its children back to HTML.
    childContext = undefined;
  } else if (
    namespace === MATHML_NS &&
    tag === "annotation-xml" &&
    isHtmlAnnotation(data)
  ) {
    childContext = undefined;
  }

  if (children === undefined) return;
  for (let i = 0; i < children.length; ++i) {
    const child = children[i];
    if (typeof child === "string") continue;
    if (child === undefined || child === null) continue;
    if (child.sel === undefined) {
      // Fragments never own a namespace; recurse into their children instead
      // of stopping here, or a fragment would hide its parent's context.
      applyNamespace(child.data ?? {}, child.children, child.sel, childContext);
      continue;
    }
    if (child.data === undefined) {
      // Element vnodes built by hand can omit data. They still need a
      // namespace when they live in a foreign subtree.
      child.data = {};
    }
    applyNamespace(child.data, child.children, child.sel, childContext);
  }
}
