// UI 冒烟测试：用极简 DOM/Canvas 桩加载 ui.js，验证启动与主要交互不抛异常。
import { test } from 'node:test';
import assert from 'node:assert/strict';

class ElementStub {
  constructor(tag = 'div') {
    this.tagName = tag;
    this.children = [];
    this.classList = { add() {}, remove() {} };
    this.style = {};
    this.dataset = {};
    this._listeners = {};
    this.value = '';
    this.disabled = false;
    this.checked = false;
    this.width = 900;
    this.height = 600;
    this.clientWidth = 900;
    this.clientHeight = 600;
    this.textContent = '';
    this.innerHTML = '';
    this._ctx = null;
  }

  addEventListener(type, fn) {
    (this._listeners[type] ||= []).push(fn);
  }

  dispatch(type, event = {}) {
    for (const fn of this._listeners[type] || []) fn({ target: this, ...event });
  }

  appendChild(el) { this.children.push(el); return el; }
  append(...els) { this.children.push(...els); }
  querySelector() { return new ElementStub(); }
  querySelectorAll() { return []; }
  setAttribute() {}
  focus() {}

  getContext() {
    if (!this._ctx) {
      const target = {};
      this._ctx = new Proxy(target, {
        get(t, prop) {
          if (prop in t) return t[prop];
          return () => {};
        },
        set(t, prop, value) { t[prop] = value; return true; },
      });
    }
    return this._ctx;
  }
}

function installDom() {
  const ids = [
    'map', 'airspeed', 'turnrate', 'winddir', 'windkt', 'stepsec', 'speed', 'spshow',
    'resetbtn', 'runbtn', 'pausebtn', 'applywind', 'branches', 'timeline', 'reasons',
    'readout', 'status', 'example-nw', 'example-xw', 'example-coarse',
  ];
  const registry = {};
  for (const id of ids) registry[id] = new ElementStub(id === 'map' ? 'canvas' : 'div');
  registry.airspeed.value = '100';
  registry.turnrate.value = '3';
  registry.winddir.value = '0';
  registry.windkt.value = '0';
  registry.stepsec.value = '1';
  registry.speed.value = '1';

  globalThis.document = {
    getElementById: (id) => registry[id] || null,
    querySelector: (sel) => registry[sel.replace(/^#/, '')] || null,
    querySelectorAll: () => [],
    createElement: (tag) => new ElementStub(tag),
    createTextNode: (text) => ({ nodeType: 3, textContent: String(text) }),
  };
  globalThis.window = {
    devicePixelRatio: 1,
    addEventListener() {},
  };
  globalThis.performance = { now: () => 0 };
  let rafCalls = 0;
  globalThis.requestAnimationFrame = () => { rafCalls += 1; return rafCalls; };
  globalThis.cancelAnimationFrame = () => {};
  return registry;
}

test('ui.js 启动加载无风样例并渲染，不抛异常', async () => {
  const registry = installDom();
  const ui = await import('../src/ui.js');
  assert.ok(ui);
  assert.match(registry.status.textContent, /就绪|已载入样例/);
  assert.ok(registry.timeline.children.length > 0 || registry.timeline.innerHTML !== '');
  assert.ok(registry.reasons.children.length > 0 || registry.reasons.innerHTML !== '');
  assert.ok(registry.readout.textContent.includes('headingDeg'));
});

test('UI 交互：开始→暂停→改风→重试分支 不抛异常', async () => {
  const registry = installDom();
  await import('../src/ui.js?case=interact');
  // 开始：requestAnimationFrame 桩不会回调，因此只验证按钮状态
  registry.runbtn.dispatch('click');
  assert.equal(registry.runbtn.disabled, true, '开始后开始按钮禁用');
  registry.pausebtn.dispatch('click');
  assert.equal(registry.runbtn.disabled, false, '暂停后开始按钮恢复');

  registry.windkt.value = '30';
  registry.winddir.value = '270';
  registry.applywind.dispatch('click');
  assert.match(registry.status.textContent, /分界|相同/);

  registry['example-coarse'].dispatch('click');
  assert.match(registry.status.textContent, /粗步长/);
});

test('UI 播放倍率滑块只改观看速度提示', async () => {
  const registry = installDom();
  await import('../src/ui.js?case=speed');
  registry.speed.value = '8';
  registry.speed.dispatch('input');
  assert.match(registry.spshow.textContent, /8×/);
  assert.match(registry.status.textContent, /不改变/);
});
