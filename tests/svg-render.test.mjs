// SVG 渲染层冒烟测试：用最小 DOM 桩执行 svg.mjs 的真实渲染路径
// （engine -> layout -> renderBoard/renderMiniStrip），校验节点树结构与动作标记。
import { describe, test, before } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { lessonToState, scanState, indexDictionary } from '../js/engine.mjs';
import { computeBoardLayout } from '../js/layout.mjs';
import { renderBoard, renderMiniStrip } from '../js/svg.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..');
const readJson = (p) => readFile(path.join(root, p), 'utf8').then(JSON.parse);

// --- 最小 SVG/DOM 桩（仅实现渲染器用到的接口）---
class ClassList {
  constructor(el) { this.el = el; }
  add(...cs) { const cur = (this.el.attrs.class ?? '').split(/\s+/).filter(Boolean); for (const c of cs) if (!cur.includes(c)) cur.push(c); this.el.attrs.class = cur.join(' '); }
  toggle(c, force) { const has = this.contains(c); const on = force === undefined ? !has : force; this[on ? 'add' : 'remove'](c); return on; }
  remove(...cs) { const cur = (this.el.attrs.class ?? '').split(/\s+/).filter(Boolean).filter((c) => !cs.includes(c)); this.el.attrs.class = cur.join(' '); }
  contains(c) { return (this.el.attrs.class ?? '').split(/\s+/).includes(c); }
}
class FakeNode {
  constructor(tagName) {
    this.tagName = tagName;
    this.attrs = {};
    this.children = [];
    this.textContent = '';
    this.parentNode = null;
    this.classList = new ClassList(this);
  }
  setAttribute(k, v) { this.attrs[k] = String(v); }
  getAttribute(k) { return this.attrs[k] ?? null; }
  appendChild(child) {
    if (typeof child === 'string') child = new FakeText(child);
    child.parentNode = this;
    this.children.push(child);
    return child;
  }
  replaceChildren(...kids) { this.children = []; for (const k of kids) this.appendChild(k); }
}
class FakeText {
  constructor(text) { this.textContent = text; this.parentNode = null; }
}
globalThis.document = {
  createElementNS: (_ns, tag) => new FakeNode(tag),
  createTextNode: (text) => new FakeText(text)
};

const data = await readJson('data/dictionary.json');
const materials = await readJson('data/lesson-materials.json');
const index = indexDictionary(data);
const lessonById = (id) => materials.groups.flatMap((g) => g.lessons).find((l) => l.id === id);

function walk(node, out = []) {
  if (node instanceof FakeText) return out;
  out.push(node);
  for (const c of node.children ?? []) walk(c, out);
  return out;
}
function texts(node) {
  const out = [];
  const go = (n) => {
    if (n instanceof FakeText) { out.push(n.textContent); return; }
    for (const c of n.children ?? []) go(c);
  };
  go(node);
  return out;
}
function renderLesson(lessonId, ui = {}) {
  const state = lessonToState(lessonById(lessonId), data);
  const scan = scanState(state, index);
  const viewing = scan.exactCandidates[0] || scan.bestCandidates[0] || scan.candidates[0];
  const model = computeBoardLayout(state, scan, viewing);
  const svg = new FakeNode('svg');
  renderBoard(svg, model, { selectedSlotIndex: null, selectedUid: null, ...ui });
  return { state, scan, viewing, model, svg, nodes: walk(svg), allText: texts(svg) };
}

describe('svg.mjs 真实渲染（DOM 桩）', () => {
  test('省音行：渲染词片、3 个音节列、省音撤销控件与双来源连接线', () => {
    const r = renderLesson('eli-la-amara', { selectedSlotIndex: 0, selectedUid: 'eli-la-amara-w0' });
    const acts = r.nodes.filter((n) => n.attrs['data-act']);
    const slotCols = acts.filter((n) => n.attrs['data-act'] === 'select-slot');
    assert.equal(slotCols.length, 3);
    assert.deepEqual(slotCols.map((n) => n.attrs['data-index']), ['0', '1', '2']);

    const pills = acts.filter((n) => n.attrs['data-act'] === 'toggle-elision');
    assert.equal(pills.length, 1);
    assert.equal(pills[0].attrs['data-key'], 'eli-la-amara-w0>>eli-la-amara-w1');
    assert.ok(r.allText.some((t) => t.includes('省并中 · 撤销')));

    const gaps = acts.filter((n) => n.attrs['data-act'] === 'insert-pause');
    assert.equal(gaps.length, 1);
    assert.equal(gaps[0].attrs['data-index'], '0');

    const wordChips = r.nodes.filter((n) => (n.attrs.class ?? '').split(/\s+/).includes('chip-word'));
    assert.equal(wordChips.length, 2);
    assert.ok(r.nodes.some((n) => n.attrs.id === 'drag-layer'));
    // 来源标签包含两个原词
    assert.ok(r.allText.some((t) => t.startsWith('la·la')));
    assert.ok(r.allText.some((t) => t.startsWith('amara·a')));
    // 选中词片出现高亮外环
    assert.ok(wordChips[0].children.some((c) => c.attrs.fill === 'none' && c.attrs.stroke === '#fa8c16'));
  });

  test('停顿行：渲染停顿片与删除按钮，且没有省音控件', () => {
    const r = renderLesson('pau-rosa-luna');
    const pauseChips = r.nodes.filter((n) => (n.attrs.class ?? '').split(/\s+/).includes('chip-pause'));
    assert.equal(pauseChips.length, 1);
    const removes = r.nodes.filter((n) => n.attrs['data-act'] === 'remove-item');
    assert.equal(removes.length, 1);
    assert.equal(removes[0].attrs['data-uid'], 'pau-rosa-luna-p0');
    assert.equal(r.nodes.filter((n) => n.attrs['data-act'] === 'toggle-elision').length, 0);
    // 两个间隙都有 + 按钮
    assert.equal(r.nodes.filter((n) => n.attrs['data-act'] === 'insert-pause').length, 2);
    assert.ok(r.allText.some((t) => t === '‖'));
  });

  test('候选小条渲染出与偏离数对应的红环', () => {
    const state = lessonToState(lessonById('var-la-rosa'), data);
    const scan = scanState({ ...state, meterId: 'trochaic' }, index);
    const cand = scan.bestCandidates[0];
    const strip = renderMiniStrip(cand);
    const nodes = walk(strip);
    const rings = nodes.filter((n) => n.attrs.class === undefined && n.attrs.fill === 'none' && n.attrs.stroke === '#cf1322');
    assert.equal(rings.length, cand.score);
    assert.equal(strip.attrs.width > 0, true);
  });

  test('空状态渲染提示文字且不报错', () => {
    const state = lessonToState(lessonById('var-rosa-luna'), data);
    state.items = [];
    const scan = scanState(state, index);
    const model = computeBoardLayout(state, scan, null);
    const svg = new FakeNode('svg');
    assert.doesNotThrow(() => renderBoard(svg, model, {}));
    const allText = texts(svg);
    assert.ok(allText.some((t) => t.includes('输入诗行')));
  });
});
