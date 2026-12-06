export interface SnabbdomFragment extends DocumentFragment {
  parent: Node | null;
  firstChildNode: ChildNode | null;
  lastChildNode: ChildNode | null;
}

export interface DOMAPI {
  createElement: (
    tagName: any,
    options?: ElementCreationOptions
  ) => HTMLElement;
  createElementNS: (
    namespaceURI: string,
    qualifiedName: string,
    options?: ElementCreationOptions
  ) => Element;
  /**
   * @experimental
   * @todo Make it required when the fragment is considered stable.
   */
  createDocumentFragment?: () => SnabbdomFragment;
  createTextNode: (text: string) => Text;
  createComment: (text: string) => Comment;
  insertBefore: (
    parentNode: Node,
    newNode: Node,
    referenceNode: Node | null
  ) => void;
  removeChild: (node: Node, child: Node) => void;
  appendChild: (node: Node, child: Node) => void;
  parentNode: (node: Node) => Node | null;
  nextSibling: (node: Node) => Node | null;
  tagName: (elm: Element) => string;
  setTextContent: (node: Node, text: string | null) => void;
  getTextContent: (node: Node) => string | null;
  isElement: (node: Node) => node is Element;
  isText: (node: Node) => node is Text;
  isComment: (node: Node) => node is Comment;
  /**
   * @experimental
   * @todo Make it required when the fragment is considered stable.
   */
  isDocumentFragment?: (node: Node) => node is DocumentFragment;
}

/**
 * Stack of documents that new nodes are created in while patching.
 *
 * Each entry belongs to one active `createElm` walk. Reentrant patches
 * invoked from hooks push their own entries and pop them again on their
 * way out, so the outer walk keeps creating its remaining nodes in its
 * own document even if the inner patch touched another document. A
 * thrown inner patch is removed from the stack as well, so no document
 * leaks into the next top-level patch.
 */
const ownerDocumentStack: Document[] = [];

function activeDocument(): Document {
  return ownerDocumentStack[ownerDocumentStack.length - 1] ?? document;
}

/**
 * The document that node creation calls are currently scoped to.
 * Defaults to the global document outside of any patch walk.
 */
export function currentOwnerDocument(): Document {
  return activeDocument();
}

/**
 * Runs `fn` while every node created through the default DOM API belongs
 * to `ownerDocument`. Nested scopes (e.g. an `attachTo` subtree targeting
 * another document) override the outer scope for their own walk. Passing
 * no document keeps the currently active scope so ordinary child walks
 * inherit their parent's document.
 */
export function withOwnerDocument<T>(
  ownerDocument: Document | null | undefined,
  fn: () => T
): T {
  if (ownerDocument === null || ownerDocument === undefined) {
    return fn();
  }
  ownerDocumentStack.push(ownerDocument);
  try {
    return fn();
  } finally {
    ownerDocumentStack.pop();
  }
}

/**
 * Runs `fn` in the document scope enclosing the current one. This is how
 * an `attachTo` vnode builds its placeholder: while the real subtree is
 * being created in the target document's scope, the placeholder must
 * still belong to the logical parent container's document.
 */
export function withEnclosingOwnerDocument<T>(fn: () => T): T {
  const current = ownerDocumentStack.pop();
  try {
    return fn();
  } finally {
    if (current !== undefined) {
      ownerDocumentStack.push(current);
    }
  }
}

function createElement(
  tagName: any,
  options?: ElementCreationOptions
): HTMLElement {
  return activeDocument().createElement(tagName, options);
}

function createElementNS(
  namespaceURI: string,
  qualifiedName: string,
  options?: ElementCreationOptions
): Element {
  return activeDocument().createElementNS(
    namespaceURI,
    qualifiedName,
    options
  );
}

function createDocumentFragment(): SnabbdomFragment {
  return parseFragment(activeDocument().createDocumentFragment());
}

function createTextNode(text: string): Text {
  return activeDocument().createTextNode(text);
}

function createComment(text: string): Comment {
  return activeDocument().createComment(text);
}

function insertBefore(
  parentNode: Node,
  newNode: Node,
  referenceNode: Node | null
): void {
  if (isDocumentFragment(parentNode)) {
    let node: Node | null = parentNode;
    while (node && isDocumentFragment(node)) {
      const fragment = parseFragment(node);
      node = fragment.parent;
    }
    parentNode = node ?? parentNode;
  }
  if (isDocumentFragment(newNode)) {
    newNode = parseFragment(newNode, parentNode);
  }
  if (referenceNode && isDocumentFragment(referenceNode)) {
    referenceNode = parseFragment(referenceNode).firstChildNode;
  }
  parentNode.insertBefore(newNode, referenceNode);
}

function removeChild(node: Node, child: Node): void {
  node.removeChild(child);
}

function appendChild(node: Node, child: Node): void {
  if (isDocumentFragment(child)) {
    child = parseFragment(child, node);
  }
  node.appendChild(child);
}

function parentNode(node: Node): Node | null {
  if (isDocumentFragment(node)) {
    while (node && isDocumentFragment(node)) {
      const fragment = parseFragment(node);
      node = fragment.parent as Node;
    }
    return node ?? null;
  }
  return node.parentNode;
}

function nextSibling(node: Node): Node | null {
  if (isDocumentFragment(node)) {
    const fragment = parseFragment(node);
    const parent = parentNode(fragment);
    if (parent && fragment.lastChildNode) {
      const children = Array.from(parent.childNodes);
      const index = children.indexOf(fragment.lastChildNode);
      return children[index + 1] ?? null;
    }
    return null;
  }
  return node.nextSibling;
}

function tagName(elm: Element): string {
  return elm.tagName;
}

function setTextContent(node: Node, text: string | null): void {
  node.textContent = text;
}

function getTextContent(node: Node): string | null {
  return node.textContent;
}

function isElement(node: Node): node is Element {
  return node.nodeType === 1;
}

function isText(node: Node): node is Text {
  return node.nodeType === 3;
}

function isComment(node: Node): node is Comment {
  return node.nodeType === 8;
}

function isDocumentFragment(node: Node): node is DocumentFragment {
  return node.nodeType === 11;
}

function parseFragment(
  fragmentNode: DocumentFragment,
  parentNode?: Node | null
): SnabbdomFragment {
  const fragment = fragmentNode as SnabbdomFragment;
  fragment.parent ??= parentNode ?? null;
  fragment.firstChildNode ??= fragmentNode.firstChild;
  fragment.lastChildNode ??= fragmentNode.lastChild;
  return fragment;
}

export const htmlDomApi: DOMAPI = {
  createElement,
  createElementNS,
  createTextNode,
  createDocumentFragment,
  createComment,
  insertBefore,
  removeChild,
  appendChild,
  parentNode,
  nextSibling,
  tagName,
  setTextContent,
  getTextContent,
  isElement,
  isText,
  isComment,
  isDocumentFragment
};
