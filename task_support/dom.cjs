'use strict';
// Deterministic DOM subset for author baseline; no browser layout emulation.
class Element {
  constructor(tag = 'div', nodeType = 1) {
    this.nodeType = nodeType; this.tagName = tag.toUpperCase(); this.nodeName = this.tagName;
    this.parentNode = null; this.children = []; this.style = {}; this.className = '';
    this.attrs = {}; this.listeners = new Map(); this.scrollTop = 0; this.scrollLeft = 0;
    this.clientHeight = 0; this.clientWidth = 0; this.contentEditable = 'false';
    this.classList = {add: name => {this.className = [...new Set(this.className.split(/\s+/).filter(Boolean).concat(name))].join(' ');}};
  }
  get childNodes() {return this.children;}
  get firstChild() {return this.children[0] || null;}
  get nextElementSibling() {if (!this.parentNode) return null; return this.parentNode.children[this.parentNode.children.indexOf(this) + 1] || null;}
  get nextSibling() {return this.nextElementSibling;}
  get offsetHeight() {return Math.min(10000000, parseFloat(this.style.height) || 0);}
  get innerHTML() {return this.html || '';}
  set innerHTML(value) {this.children.forEach(e => {e.parentNode = null;}); this.children = []; this.html = String(value);}
  appendChild(child) {return this.insertBefore(child, null);}
  insertBefore(child, before) {
    if (child.nodeType === 11) {for (const entry of [...child.children]) this.insertBefore(entry, before); return child;}
    if (child.parentNode) child.parentNode.removeChild(child);
    const at = before ? this.children.indexOf(before) : this.children.length;
    if (at < 0) throw new Error('Reference is not a child');
    this.children.splice(at, 0, child); child.parentNode = this; return child;
  }
  removeChild(child) {const at = this.children.indexOf(child); if (at < 0) throw new Error('Not a child'); this.children.splice(at, 1); child.parentNode = null; return child;}
  getAttribute(name) {return name === 'class' ? this.className : (this.attrs[name] ?? null);}
  setAttribute(name, value) {if (name === 'class') this.className = String(value); else this.attrs[name] = String(value);}
  addEventListener(name, fn) {if (!this.listeners.has(name)) this.listeners.set(name, new Set()); this.listeners.get(name).add(fn);}
  removeEventListener(name, fn) {this.listeners.get(name)?.delete(fn);}
  dispatchEvent(event) {
    event.target ||= this; event.currentTarget = this;
    for (const fn of [...(this.listeners.get(event.type) || [])]) fn(event);
    if (event.bubbles && this.parentNode?.dispatchEvent) this.parentNode.dispatchEvent(event);
    return !event.defaultPrevented;
  }
  getBoundingClientRect() {return {top: 0, left: 0, width: 100, height: 20, right: 100, bottom: 20};}
  cloneNode(deep) {const clone = new Element(this.tagName); clone.className = this.className; clone.html = this.html; if (deep) this.children.forEach(e => clone.appendChild(e.cloneNode(true))); return clone;}
  focus() {this.ownerDocument.activeElement = this;}
}
function install() {
  const html = new Element('html'); const body = new Element('body'); html.appendChild(body);
  let frameId = 0; const frames = new Map();
  const document = {documentElement: html, body, hit: body,
    createElement: tag => {const el = new Element(tag); el.ownerDocument = document; return el;},
    createDocumentFragment: () => new Element('fragment', 11),
    elementFromPoint: () => document.hit,
    createEvent: () => ({initEvent(type, bubbles, cancelable) {Object.assign(this, {type, bubbles, cancelable});}})};
  html.ownerDocument = body.ownerDocument = document;
  const window = {document, navigator: {}, innerHeight: 600, innerWidth: 800,
    addEventListener: (...args) => html.addEventListener(...args),
    removeEventListener: (...args) => html.removeEventListener(...args),
    getComputedStyle: () => ({getPropertyValue: () => '0px'}),
    requestAnimationFrame: fn => {const id = ++frameId; frames.set(id, fn); return id;},
    cancelAnimationFrame: id => frames.delete(id)};
  const fire = (target, type, extra = {}) => target.dispatchEvent({type, target, bubbles: true, which: 1, clientX: 1, clientY: 1, pageX: 1, pageY: 1, ...extra,
    preventDefault() {this.defaultPrevented = true;}});
  return {document, window, fire, frames, Element};
}
module.exports = {install, Element};
