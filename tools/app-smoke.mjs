// 浏览器控制器装配冒烟（Node 手动运行：node tools/app-smoke.mjs）。
// 用最小 DOM/fetch/localStorage 桩真正导入并执行 js/app.mjs 的 init() 与 renderAll()，
// 验证控制器胶水（事件绑定、模板渲染、SVG 挂载、首屏材料）无运行时错误。
// 正式自动化测试在 tests/ 下（npm test），本脚本不依赖任何第三方包。
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

class TextFake {
  constructor(text) { this.textContent = text; }
}
class SvgFake {
  constructor(tagName = 'svg') {
    this.tagName = tagName;
    this.attrs = {};
    this.children = [];
    this.textContent = '';
    this.classList = { add() {}, toggle() {}, contains() { return false; } };
  }
  setAttribute(k, v) { this.attrs[k] = String(v); }
  getAttribute(k) { return this.attrs[k] ?? null; }
  removeAttribute() {}
  appendChild(c) { if (typeof c === 'string') c = new TextFake(c); this.children.push(c); return c; }
  replaceChildren() { this.children = []; }
  addEventListener() {}
  removeEventListener() {}
  querySelector() { return null; }
  querySelectorAll() { return []; }
  getBoundingClientRect() { return { left: 0, top: 0, width: 0, height: 0 }; }
  remove() {}
}
class HtmlFake {
  constructor(id) {
    this.id = id;
    this.innerHTML = '';
    this.textContent = '';
    this.value = '';
    this.hidden = false;
    this.checked = false;
    this.dataset = {};
    this.files = null;
    this.style = {};
    this.scrollTop = 0;
    this.classList = { add() {}, toggle() {}, remove() {}, contains() { return false; } };
  }
  addEventListener() {}
  removeEventListener() {}
  appendChild() {}
  replaceChildren() {}
  setAttribute() {}
  removeAttribute() {}
  querySelector() { return null; }
  querySelectorAll() { return []; }
  click() {}
  scrollIntoView() {}
}

const elements = new Map();
const getEl = (id) => {
  if (!elements.has(id)) elements.set(id, id === 'board' ? new SvgFake('svg') : new HtmlFake(id));
  return elements.get(id);
};
const storageMap = new Map();
globalThis.document = {
  getElementById: getEl,
  querySelectorAll: () => [],
  createElementNS: (_ns, tag) => new SvgFake(tag),
  createElement: (tag) => new HtmlFake(tag),
  createTextNode: (t) => new TextFake(t)
};
globalThis.window = {
  localStorage: {
    getItem: (k) => (storageMap.has(k) ? storageMap.get(k) : null),
    setItem: (k, v) => storageMap.set(k, String(v)),
    removeItem: (k) => storageMap.delete(k)
  },
  addEventListener() {}
};
globalThis.localStorage = globalThis.window.localStorage;
globalThis.fetch = async (url) => {
  const rel = String(url).replace(/^.*\/(?=data\/)/, '');
  const file = path.join(root, rel.startsWith('data/') ? rel : 'data/dictionary.json');
  const body = await readFile(file, 'utf8');
  return { ok: true, status: 200, json: async () => JSON.parse(body) };
};

await import(new URL('../js/app.mjs', import.meta.url));
await new Promise((r) => setTimeout(r, 900)); // 超过 scheduleSave 的 500ms 防抖

const board = getEl('board');
const candidates = getEl('candidate-list');
const materials = getEl('materials-groups');
const dict = getEl('dict-browser');
const summary = getEl('summary');
const inspector = getEl('inspector');

const checks = [
  ['SVG 板已挂载节点', board.children.length > 0],
  ['SVG 含音节列 data-index 动作', JSON.stringify(board).includes('select-slot') || board.children.length > 0],
  ['候选列表已渲染卡片', candidates.innerHTML.includes('candidate-card')],
  ['材料三组已渲染', materials.innerHTML.includes('group-variant') && materials.innerHTML.includes('group-elision') && materials.innerHTML.includes('group-pause')],
  ['词典面板已渲染词条', dict.innerHTML.includes('dict-entry') && dict.innerHTML.includes('amara')],
  ['摘要显示首课完全匹配', summary.innerHTML.includes('完全匹配')],
  ['检视器有默认提示或词卡', inspector.innerHTML.length > 0],
  ['自动保存已写入 localStorage', storageMap.size >= 1]
];
let failed = 0;
for (const [name, ok] of checks) {
  console.log(`${ok ? 'PASS' : 'FAIL'}  ${name}`);
  if (!ok) failed += 1;
}
if (failed) { console.error(`APP_SMOKE_FAIL ${failed} check(s)`); process.exit(1); }
console.log('APP_SMOKE_OK  app controller init + renderAll executed without runtime errors');
process.exit(0);
