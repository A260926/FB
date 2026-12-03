// Local-iteration only: minimal browser globals so Trix's model and view
// modules load under Node. The graded run uses a real browser
// (task_support/feature.html), where the genuine DOM and DOMPurify run.
const define = (name, value) => {
  try {
    Object.defineProperty(globalThis, name, { value, configurable: true, writable: true })
  } catch {
    globalThis[name] = value
  }
}

define("navigator", { platform: "MacIntel", userAgent: "node-shim" })
define("InputEvent", class InputEvent {})
define("Node", { ELEMENT_NODE: 1, TEXT_NODE: 3, COMMENT_NODE: 8, DOCUMENT_NODE: 9 })
define("NodeFilter", { SHOW_ALL: -1, SHOW_ELEMENT: 1, SHOW_TEXT: 4, SHOW_COMMENT: 128 })
define("DocumentFragment", class DocumentFragment {})
define("HTMLTemplateElement", class HTMLTemplateElement {})
define("HTMLFormElement", class HTMLFormElement {})
define("NamedNodeMap", class NamedNodeMap {})
define("DOMParser", class DOMParser {})

class FakeNode {
  constructor(nodeType) {
    this.nodeType = nodeType
    this.childNodes = []
    this.parentNode = null
  }
  cloneNode() {
    const copy = Object.create(Object.getPrototypeOf(this))
    Object.assign(copy, this)
    copy.childNodes = []
    copy.parentNode = null
    return copy
  }
}

class FakeText extends FakeNode {
  constructor(text) {
    super(3)
    this.data = text
    this.textContent = text
  }
}

class FakeComment extends FakeNode {
  constructor(data) {
    super(8)
    this.data = data
  }
}

class FakeElement extends FakeNode {
  constructor(tagName) {
    super(1)
    this.tagName = (tagName || "div").toUpperCase()
    this.attributes = {}
    this.dataset = {}
    this.style = {}
    this.classList = { add() {}, remove() {} }
    this.textContent = ""
  }
  get ownerDocument() { return globalThis.document }
  setAttribute(k, v) { this.attributes[k] = String(v) }
  getAttribute(k) { return this.attributes[k] }
  hasAttribute(k) { return k in this.attributes }
  removeAttribute(k) { delete this.attributes[k] }
  appendChild(c) {
    c.parentNode = this
    this.childNodes.push(c)
    return c
  }
  removeChild(c) {
    const i = this.childNodes.indexOf(c)
    if (i >= 0) this.childNodes.splice(i, 1)
    c.parentNode = null
    return c
  }
  querySelectorAll() { return [] }
  matches() { return false }
  closest() { return null }
  cloneNode() {
    const c = new FakeElement(this.tagName)
    c.attributes = { ...this.attributes }
    return c
  }
  dispatchEvent() { return true }
  addEventListener() {}
  removeEventListener() {}
  get firstChild() { return this.childNodes[0] || null }
  get firstElementChild() { return this.childNodes.find((n) => n.nodeType === 1) || null }
  get previousSibling() { return null }
  get innerHTML() {
    return this.childNodes.map((n) => {
      if (n.nodeType === 3) return n.data
      if (n.nodeType === 8) return `<!--${n.data}-->`
      const attrs = Object.entries(n.attributes).map(([k, v]) => ` ${k}="${v}"`).join("")
      return `<${n.tagName.toLowerCase()}${attrs}>${n.innerHTML}</${n.tagName.toLowerCase()}>`
    }).join("")
  }
}

class FakeTreeWalker {
  constructor(root, whatToShow) {
    this.nodes = []
    const walk = (node) => {
      for (const child of node.childNodes) {
        const show =
          whatToShow === NodeFilter.SHOW_COMMENT ? child.nodeType === 8 :
          whatToShow === NodeFilter.SHOW_TEXT ? child.nodeType === 3 :
          whatToShow === NodeFilter.SHOW_ELEMENT ? child.nodeType === 1 : true
        if (show) this.nodes.push(child)
        if (child.childNodes) walk(child)
      }
    }
    walk(root)
    this.index = -1
  }
  nextNode() {
    this.currentNode = this.nodes[++this.index] || null
    return this.currentNode
  }
}

class DocumentStub {
  constructor() { this.nodeType = 9 }
  get documentElement() { return this._root || (this._root = new FakeElement("html")) }
  get body() { return this.documentElement }
  get head() { return this.documentElement }
  get activeElement() { return null }
  querySelector() { return null }
  createEvent() { return { initEvent() {} } }
  createElement(tag) { return new FakeElement(tag) }
  createTextNode(text) { return new FakeText(text) }
  createComment(data) { return new FakeComment(data) }
  createDocumentFragment() { return new FakeElement("fragment") }
  createTreeWalker(root, whatToShow) { return new FakeTreeWalker(root, whatToShow) }
  get implementation() { return { createHTMLDocument: () => this } }
}

define("document", new DocumentStub())
class Element {}
Object.assign(Element.prototype, {
  cloneNode() {}, remove() {}, get nextSibling() { return null },
  get childNodes() { return [] }, get parentNode() { return null },
})
define("Element", Element)
define("HTMLElement", class HTMLElement extends Element {})
define("window", globalThis)
