// Minimal deterministic DOM surface for production API baseline; no layout engine.
export class Element extends EventTarget {
  constructor(tag = 'div') {
    super(); this.tagName = tag.toUpperCase(); this.nodeType = 1;
    this.children = []; this.attrs = {}; this.parentNode = null;
    this.style = {setProperty(key, value) { this[key] = String(value); }};
    this.classList = {
      contains: name => this.className.split(/\s+/).includes(name),
      add: (...names) => { this.className = [...new Set([...this.className.split(/\s+/).filter(Boolean), ...names])].join(' '); },
      remove: (...names) => { this.className = this.className.split(/\s+/).filter(n => !names.includes(n)).join(' '); },
      toggle: name => this.classList.contains(name) ? this.classList.remove(name) : this.classList.add(name)
    };
  }
  get className() { return this.attrs.class || ''; }
  set className(value) { this.attrs.class = value; }
  get id() { return this.attrs.id || ''; }
  set id(value) { this.attrs.id = value; }
  get firstChild() { return this.children[0] || null; }
  get parentElement() { return this.parentNode; }
  setAttribute(key, value) { this.attrs[key] = String(value); }
  getAttribute(key) { return this.attrs[key] ?? null; }
  removeAttribute(key) { delete this.attrs[key]; }
  hasAttribute(key) { return key in this.attrs; }
  appendChild(child) { child.remove(); this.children.push(child); child.parentNode = this; return child; }
  remove() { if (this.parentNode) { const p = this.parentNode; p.children.splice(p.children.indexOf(this), 1); this.parentNode = null; } }
  set textContent(value) { this.children.forEach(c => { c.parentNode = null; }); this.children = []; this._text = String(value); }
  get textContent() { return (this._text || '') + this.children.map(c => c.textContent).join(''); }
  set innerHTML(html) {
    this.textContent = ''; const stack = [this];
    for (const token of html.match(/<[^>]+>|[^<]+/g) || []) {
      if (token.startsWith('</')) { stack.pop(); continue; }
      if (!token.startsWith('<') || token.startsWith('<!')) continue;
      const match = /^<([\w-]+)([\s\S]*?)\/?\s*>$/.exec(token); if (!match) continue;
      const el = new Element(match[1]);
      for (const a of match[2].matchAll(/([\w-]+)(?:=(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g)) el.setAttribute(a[1], a[2] ?? a[3] ?? a[4] ?? '');
      stack.at(-1).appendChild(el);
      if (!['INPUT', 'BR', 'IMG', 'HR', 'META', 'LINK'].includes(el.tagName) && !token.endsWith('/>')) stack.push(el);
    }
  }
  matches(selector) { return selector.startsWith('.') ? this.classList.contains(selector.slice(1)) : selector.startsWith('#') ? this.id === selector.slice(1) : this.tagName === selector.toUpperCase(); }
  querySelectorAll(selector) { const result = []; for (const c of this.children) { if (c.matches(selector)) result.push(c); result.push(...c.querySelectorAll(selector)); } return result; }
  querySelector(selector) { return this.querySelectorAll(selector)[0] || null; }
  getElementsByClassName(name) { return this.querySelectorAll('.' + name); }
  closest(selector) { return this.matches(selector) ? this : this.parentNode?.closest(selector) || null; }
  contains(el) { return el === this || this.children.some(c => c.contains(el)); }
  cloneNode(deep) { const clone = new Element(this.tagName); clone.attrs = {...this.attrs}; clone._text = this._text; if (deep) this.children.forEach(c => clone.appendChild(c.cloneNode(true))); return clone; }
  focus() { document.activeElement = this; }
  click() { this.dispatchEvent(new Event('click', {cancelable: true})); }
}
export function installDOM() {
  const documentElement = new Element('html'); documentElement.clientWidth = 1024; documentElement.clientHeight = 768;
  const body = documentElement.appendChild(new Element('body'));
  globalThis.document = {body, documentElement, createElement: tag => new Element(tag), getElementById: id => documentElement.querySelector('#' + id)};
  globalThis.window = Object.assign(new EventTarget(), {Element, Event, CustomEvent, setTimeout, clearTimeout});
  return document;
}
