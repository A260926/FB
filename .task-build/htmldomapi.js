"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.htmlDomApi = void 0;
exports.currentOwnerDocument = currentOwnerDocument;
exports.withOwnerDocument = withOwnerDocument;
exports.withEnclosingOwnerDocument = withEnclosingOwnerDocument;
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
const ownerDocumentStack = [];
function activeDocument() {
    return ownerDocumentStack[ownerDocumentStack.length - 1] ?? document;
}
/**
 * The document that node creation calls are currently scoped to.
 * Defaults to the global document outside of any patch walk.
 */
function currentOwnerDocument() {
    return activeDocument();
}
/**
 * Runs `fn` while every node created through the default DOM API belongs
 * to `ownerDocument`. Nested scopes (e.g. an `attachTo` subtree targeting
 * another document) override the outer scope for their own walk. Passing
 * no document keeps the currently active scope so ordinary child walks
 * inherit their parent's document.
 */
function withOwnerDocument(ownerDocument, fn) {
    if (ownerDocument === null || ownerDocument === undefined) {
        return fn();
    }
    ownerDocumentStack.push(ownerDocument);
    try {
        return fn();
    }
    finally {
        ownerDocumentStack.pop();
    }
}
/**
 * Runs `fn` in the document scope enclosing the current one. This is how
 * an `attachTo` vnode builds its placeholder: while the real subtree is
 * being created in the target document's scope, the placeholder must
 * still belong to the logical parent container's document.
 */
function withEnclosingOwnerDocument(fn) {
    const current = ownerDocumentStack.pop();
    try {
        return fn();
    }
    finally {
        if (current !== undefined) {
            ownerDocumentStack.push(current);
        }
    }
}
function createElement(tagName, options) {
    return activeDocument().createElement(tagName, options);
}
function createElementNS(namespaceURI, qualifiedName, options) {
    return activeDocument().createElementNS(namespaceURI, qualifiedName, options);
}
function createDocumentFragment() {
    return parseFragment(activeDocument().createDocumentFragment());
}
function createTextNode(text) {
    return activeDocument().createTextNode(text);
}
function createComment(text) {
    return activeDocument().createComment(text);
}
function insertBefore(parentNode, newNode, referenceNode) {
    if (isDocumentFragment(parentNode)) {
        let node = parentNode;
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
function removeChild(node, child) {
    node.removeChild(child);
}
function appendChild(node, child) {
    if (isDocumentFragment(child)) {
        child = parseFragment(child, node);
    }
    node.appendChild(child);
}
function parentNode(node) {
    if (isDocumentFragment(node)) {
        while (node && isDocumentFragment(node)) {
            const fragment = parseFragment(node);
            node = fragment.parent;
        }
        return node ?? null;
    }
    return node.parentNode;
}
function nextSibling(node) {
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
function tagName(elm) {
    return elm.tagName;
}
function setTextContent(node, text) {
    node.textContent = text;
}
function getTextContent(node) {
    return node.textContent;
}
function isElement(node) {
    return node.nodeType === 1;
}
function isText(node) {
    return node.nodeType === 3;
}
function isComment(node) {
    return node.nodeType === 8;
}
function isDocumentFragment(node) {
    return node.nodeType === 11;
}
function parseFragment(fragmentNode, parentNode) {
    const fragment = fragmentNode;
    fragment.parent ?? (fragment.parent = parentNode ?? null);
    fragment.firstChildNode ?? (fragment.firstChildNode = fragmentNode.firstChild);
    fragment.lastChildNode ?? (fragment.lastChildNode = fragmentNode.lastChild);
    return fragment;
}
exports.htmlDomApi = {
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
