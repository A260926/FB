// 页面脚本装配冒烟：用最小 DOM/BOM 桩在 Node 中依次加载
// common.js + map.js + 三个页面脚本，验证顶层接线（元素 ID、事件监听、
// 组件构造、轮询启动）不会因缺元素/拼写错误而抛错。
// 用法：node tools/page-smoke.mjs
import vm from 'node:vm';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import assert from 'node:assert/strict';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

function makeEl(tag) {
  return {
    tag: tag || 'div', children: [], attrs: {}, style: {}, dataset: {},
    _text: '', innerHTML: '', value: '', disabled: false,
    classList: {
      _set: new Set(),
      add(c) { this._set.add(c); },
      remove(c) { this._set.delete(c); },
      toggle(c, force) {
        const has = this._set.has(c);
        const want = force === undefined ? !has : force;
        if (want) this._set.add(c); else this._set.delete(c);
        return want;
      },
      contains(c) { return this._set.has(c); }
    },
    setAttribute(k, v) { this.attrs[k] = String(v); },
    getAttribute(k) { return this.attrs[k] ?? null; },
    appendChild(c) { this.children.push(c); return c; },
    addEventListener() {}, removeEventListener() {},
    querySelectorAll() { return []; },
    createSVGPoint() { return { x: 0, y: 0, matrixTransform() { return { x: 0, y: 0 }; } }; },
    getScreenCTM() { return { inverse() { return {}; } }; },
    set textContent(v) { this._text = String(v); },
    get textContent() { return this._text; }
  };
}

const elCache = new Map();
const documentStub = {
  createElementNS: (_ns, tag) => makeEl(tag),
  createElement: (tag) => makeEl(tag),
  createTextNode: (t) => ({ text: t }),
  getElementById(id) {
    if (!elCache.has(id)) elCache.set(id, makeEl(id));
    return elCache.get(id);
  },
  querySelectorAll() { return []; },
  addEventListener() {},
  body: makeEl('body')
};
const sandbox = {
  console,
  document: documentStub,
  // 桩定时器：不真正调度轮询，避免进程悬挂。
  setTimeout: () => 0,
  clearTimeout: () => {},
  requestAnimationFrame: () => 0,
  cancelAnimationFrame: () => {},
  fetch: async () => { throw new Error('page-smoke 不发起网络请求'); },
  addEventListener() {}, removeEventListener() {},
  URL: { createObjectURL: () => 'blob:stub', revokeObjectURL() {} },
  Blob: class { constructor() {} }
};
sandbox.window = sandbox;
sandbox.globalThis = sandbox;
vm.createContext(sandbox);

for (const f of [
  'web/assets/common.js',
  'web/assets/map.js',
  'web/assets/instructor.js',
  'web/assets/student.js',
  'web/assets/replay.js'
]) {
  const code = await readFile(path.join(root, f), 'utf8');
  vm.runInContext(code, sandbox, { filename: f });
  console.log('LOADED ' + f);
}

// 给异步初始化（剧本清单/回放加载的 catch 路径）一个微任务窗口。
await new Promise(r => setTimeout(r, 20));

// 每个页面脚本都应拿到共享对象并完成关键元素接线。
assert.ok(sandbox.Drill, 'common.js 应导出 Drill');
assert.ok(sandbox.DrillMap && sandbox.DrillAltimeter, 'map.js 应导出地图组件');
for (const id of ['map-svg', 'alt-svg']) {
  assert.ok(elCache.has(id), '页面脚本应在构造组件时访问元素 #' + id);
}
// 三个页面的事件列表容器都应被顶层/异步初始化路径访问到。
assert.ok(elCache.has('event-list'), '至少一个页面应访问 #event-list');
console.log('PAGE_SMOKE_OK cachedElements=' + elCache.size);
