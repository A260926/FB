import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';

const html = await readFile(new URL('../index.html', import.meta.url), 'utf8');

/* ------------------------- 最小 DOM / Canvas 桩 ------------------------- */

function makeContext() {
  const calls = [];
  const noop = (name) => (...args) => calls.push([name, args]);
  const ctx = {
    calls,
    strokeStyle: '',
    fillStyle: '',
    lineWidth: 1,
    font: '',
    textAlign: 'left',
    textBaseline: 'top',
    globalAlpha: 1,
  };
  for (const name of [
    'setTransform', 'clearRect', 'fillRect', 'save', 'restore', 'beginPath',
    'rect', 'clip', 'moveTo', 'lineTo', 'stroke', 'fill', 'setLineDash',
    'arc', 'fillText', 'translate', 'rotate', 'strokeRect', 'arcTo',
    'closePath', 'quadraticCurveTo', 'bezierCurveTo', 'ellipse',
  ]) ctx[name] = noop(name);
  ctx.measureText = (text) => ({ width: String(text).length * 6 });
  return ctx;
}

class FakeClassList {
  constructor() { this.tokens = new Set(); }
  add(...names) { names.forEach((name) => this.tokens.add(name)); }
  remove(...names) { names.forEach((name) => this.tokens.delete(name)); }
  contains(name) { return this.tokens.has(name); }
  toggle(name, force) {
    const on = force === undefined ? !this.tokens.has(name) : Boolean(force);
    if (on) this.tokens.add(name); else this.tokens.delete(name);
    return on;
  }
  setFrom(value) {
    this.tokens = new Set(String(value || '').split(/\s+/).filter(Boolean));
  }
}

class FakeElement {
  constructor(id = '', tag = 'div') {
    this.id = id;
    this.tagName = tag.toUpperCase();
    this.dataset = {};
    this.classList = new FakeClassList();
    this.listeners = new Map();
    this.hidden = false;
    this.disabled = false;
    this.value = '';
    this.textContent = '';
    this._innerHTML = '';
    this.parentElement = null;
    this.rect = { width: 820, height: 560, left: 0, top: 0 };
    this.style = { width: '', height: '' };
    this.width = 0;
    this.height = 0;
  }
  set innerHTML(value) { this._innerHTML = String(value); }
  get innerHTML() { return this._innerHTML; }
  setAttribute(name, value) {
    if (name === 'class') this.classList.setFrom(value);
  }
  getAttribute(name) { return name === 'class' ? [...this.classList.tokens].join(' ') : null; }
  getBoundingClientRect() {
    return { ...this.rect, right: this.rect.left + this.rect.width, bottom: this.rect.top + this.rect.height };
  }
  addEventListener(type, handler) {
    if (!this.listeners.has(type)) this.listeners.set(type, []);
    this.listeners.get(type).push(handler);
  }
  dispatchEvent(event) {
    const payload = { target: this, preventDefault() {}, ...event };
    for (const handler of this.listeners.get(payload.type) || []) handler(payload);
    return true;
  }
  focus() {}
  scrollIntoView() {}
}

function buildDom() {
  const ids = [...html.matchAll(/id="([^"]+)"/g)].map((match) => match[1]);
  const elements = new Map(ids.map((id) => [id, new FakeElement(id, id === 'chart' ? 'canvas' : 'div')]));

  const chips = [...html.matchAll(/class="order-chip" data-order="([^"]+)"/g)].map((match) => {
    const chip = new FakeElement('', 'span');
    chip.dataset.order = match[1];
    return chip;
  });

  const canvas = elements.get('chart');
  canvas.parentElement = elements.get('canvasWrap') || new FakeElement('canvasWrap');
  const context = makeContext();
  canvas.getContext = () => context;
  canvas.rect = { width: 820, height: 560, left: 0, top: 0 };

  const documentListeners = new Map();
  const document = {
    getElementById: (id) => elements.get(id) || null,
    querySelectorAll: (selector) => (selector === '.order-chip' ? chips : []),
    addEventListener: (type, handler) => {
      if (!documentListeners.has(type)) documentListeners.set(type, []);
      documentListeners.get(type).push(handler);
    },
    dispatchEvent: (event) => {
      const payload = { target: null, preventDefault() {}, ...event };
      for (const handler of documentListeners.get(payload.type) || []) handler(payload);
      return true;
    },
    listeners: documentListeners,
  };

  const frames = [];
  const windowObject = {
    devicePixelRatio: 1,
    addEventListener() {},
    requestAnimationFrame: (callback) => { frames.push(callback); return frames.length; },
  };

  const resizeCallbacks = [];
  class ResizeObserver {
    constructor(callback) { resizeCallbacks.push(callback); }
    observe() { this.callback?.(); }
  }

  return { document, windowObject, frames, elements, chips, resizeCallbacks, ResizeObserver, context };
}

async function boot() {
  const dom = buildDom();
  globalThis.document = dom.document;
  globalThis.window = dom.windowObject;
  globalThis.devicePixelRatio = 1;
  globalThis.requestAnimationFrame = dom.windowObject.requestAnimationFrame;
  globalThis.ResizeObserver = dom.ResizeObserver;
  await import('../src/app.js?smoke=' + Date.now());
  flush(dom);
  return { ...dom, api: null };
}

function flush(dom) {
  let safety = 0;
  while (dom.frames.length > 0 && safety < 20) {
    const callback = dom.frames.shift();
    callback(performance.now());
    safety += 1;
  }
}

function byId(dom, id) {
  return dom.elements.get(id);
}

/* --------------------------------- 用例 -------------------------------- */

test('页面脚本可加载，默认方案展示第 1 级并绘出图形', async () => {
  const dom = await boot();
  const progress = byId(dom, 'stageProgress');
  const status = byId(dom, 'statusTag');
  assert.match(progress.textContent, /第 1 \/ 12 级/);
  assert.equal(status.textContent, '逐级推演中');
  assert.equal(byId(dom, 'validation').hidden, true, '有效参数时不应显示校验错误');
  assert.equal(byId(dom, 'nextBtn').disabled, false);
  assert.equal(byId(dom, 'backBtn').disabled, true);
  const strokeCount = dom.context.calls.filter(([name]) => name === 'stroke').length;
  assert.ok(strokeCount > 5, '至少画出了平衡线、操作线、对角线与台阶');
});

test('下一级/上一级按钮逐级移动并更新组成表', async () => {
  const dom = await boot();
  const next = byId(dom, 'nextBtn');
  const back = byId(dom, 'backBtn');
  for (let i = 0; i < 3; i += 1) {
    next.dispatchEvent({ type: 'click' });
    flush(dom);
  }
  assert.match(byId(dom, 'stageProgress').textContent, /第 4 \/ 12 级/);
  const rows = [...byId(dom, 'stageRows').innerHTML.matchAll(/<tr class="(?:current)?[^"]*">/g)];
  assert.equal(rows.length, 4);
  back.dispatchEvent({ type: 'click' });
  flush(dom);
  assert.match(byId(dom, 'stageProgress').textContent, /第 3 \/ 12 级/);
});

test('键盘左右键也能前进和回退', async () => {
  const dom = await boot();
  dom.document.dispatchEvent({ type: 'keydown', key: 'ArrowRight', target: { tagName: 'BODY' }, preventDefault() {} });
  flush(dom);
  assert.match(byId(dom, 'stageProgress').textContent, /第 2 \/ 12 级/);
  dom.document.dispatchEvent({ type: 'keydown', key: 'ArrowLeft', target: { tagName: 'BODY' } });
  flush(dom);
  assert.match(byId(dom, 'stageProgress').textContent, /第 1 \/ 12 级/);
});

test('无效组成顺序被阻止，且保留原方案不动', async () => {
  const dom = await boot();
  const xF = byId(dom, 'xFRange');
  xF.value = '0.95'; // xF >= xD
  xF.dispatchEvent({ type: 'input' });
  flush(dom);
  assert.equal(byId(dom, 'validationTag').textContent, '组成顺序无效');
  assert.equal(byId(dom, 'validation').hidden, false);
  assert.match(byId(dom, 'validation').innerHTML, /xF &lt; xD/);
  assert.match(byId(dom, 'stageProgress').textContent, /第 1 \/ 12 级/, '旧方案仍可展示');
  byId(dom, 'applyBtn').dispatchEvent({ type: 'click' });
  flush(dom);
  assert.match(byId(dom, 'stageNote').textContent, /阻止启动/);
});

test('修正参数后重新启动，上一方案进入对照卡', async () => {
  const dom = await boot();
  const R = byId(dom, 'RNum');
  R.value = '2.4';
  R.dispatchEvent({ type: 'change' });
  flush(dom);
  assert.match(byId(dom, 'stageProgress').textContent, /第 1 \//);
  const compare = byId(dom, 'compareCard');
  assert.equal(compare.hidden, false);
  assert.match(byId(dom, 'compareBody').innerHTML, /上一方案/);
  assert.match(byId(dom, 'stageRows').innerHTML, /class="section-pill/);
});

test('聚焦当前级把视图缩放到当前台阶附近', async () => {
  const dom = await boot();
  const zoom = byId(dom, 'zoomFocusBtn');
  assert.equal(zoom.disabled, false);
  zoom.dispatchEvent({ type: 'click' });
  flush(dom);
  assert.equal(byId(dom, 'zoomResetBtn').disabled, false, '聚焦后视图应可复位');
  byId(dom, 'zoomResetBtn').dispatchEvent({ type: 'click' });
  flush(dom);
  assert.equal(byId(dom, 'zoomResetBtn').disabled, true);
});

test('全部展开后给出终止原因；夹点方案不给出板数', async () => {
  const dom = await boot();
  byId(dom, 'allBtn').dispatchEvent({ type: 'click' });
  flush(dom);
  assert.equal(byId(dom, 'terminationCard').hidden, false);
  assert.match(byId(dom, 'terminationCard').innerHTML, /推演完成/);
  assert.match(byId(dom, 'stageNote').textContent, /共 12 个理论级/);

  const R = byId(dom, 'RNum');
  R.value = '1';
  R.dispatchEvent({ type: 'change' });
  flush(dom);
  assert.equal(byId(dom, 'refluxBadge').textContent, 'R ≤ R_min · 夹点');
  byId(dom, 'allBtn').dispatchEvent({ type: 'click' });
  flush(dom);
  assert.match(byId(dom, 'terminationCard').innerHTML, /无法在有限级内达到目标/);
  assert.equal(byId(dom, 'nextBtn').disabled, true);
});
