// 无浏览器环境下的 app.js 启动与交互冒烟：用极简 DOM 桩加载真实前端模块，
// 依次驱动：启动渲染 → 选中输入节点改值（触发旧带失效+新运行）→ 单步走完 →
// 载入分段函数材料并走到 max 折点步，检查关键讲解 HTML。
// 用法：node tools/smoke-dom.mjs
import assert from 'node:assert/strict';

class FakeClassList {
  constructor() { this.set = new Set(); }
  toggle(name, force) {
    const on = force === undefined ? !this.set.has(name) : force;
    if (on) this.set.add(name); else this.set.delete(name);
  }
  add(name) { this.set.add(name); }
  remove(name) { this.set.delete(name); }
}

class FakeEl {
  constructor(tag = 'div') {
    this.tagName = String(tag).toUpperCase();
    this.attributes = {};
    this.dataset = {};
    this.style = {};
    this.classList = new FakeClassList();
    this._listeners = {};
    this.children = [];
    this._html = '';
    this.value = '';
    this.textContent = '';
    this.draggable = false;
    this.disabled = false;
    this.files = [];
    this.hidden = false;
    this.checked = false;
  }
  setAttribute(k, v) {
    this.attributes[k] = String(v);
    if (k === 'class') this.className = String(v);
    if (k.startsWith('data-')) {
      const dk = k.slice(5).replace(/-([a-z])/g, (_, c) => c.toUpperCase());
      this.dataset[dk] = String(v);
    }
  }
  getAttribute(k) { return this.attributes[k] ?? null; }
  appendChild(c) { this.children.push(c); return c; }
  addEventListener(type, fn) { (this._listeners[type] ??= []).push(fn); }
  removeEventListener() {}
  querySelectorAll() { return []; }
  querySelector() { return null; }
  closest() { return null; }
  click() {}
  focus() {}
  blur() {}
  createSVGPoint() { return { x: 0, y: 0, matrixTransform() { return { x: 120, y: 120 }; } }; }
  getScreenCTM() { return { inverse() { return {}; } }; }
  set innerHTML(v) { this._html = String(v); }
  get innerHTML() { return this._html; }
}

const idMap = new Map();
const documentStub = {
  getElementById(id) {
    if (!idMap.has(id)) idMap.set(id, new FakeEl('div'));
    return idMap.get(id);
  },
  createElement(tag) { return new FakeEl(tag); },
  createElementNS(_ns, tag) { return new FakeEl(tag); },
  querySelectorAll() { return []; },
  elementFromPoint() { return null; },
  body: new FakeEl('body'),
};
const windowStub = new FakeEl('window');

globalThis.document = documentStub;
globalThis.window = windowStub;

const errors = [];
process.on('uncaughtException', (e) => { errors.push(e); });

await import('../src/app.js');

const byId = (id) => documentStub.getElementById(id);
const click = (id) => {
  const handlers = byId(id)._listeners.click ?? [];
  assert.ok(handlers.length > 0, `#${id} 应有 click 监听`);
  for (const h of handlers) h({});
};

// 1) 启动后应渲染出共享材料介绍页与时间条
assert.ok(byId('tab-explain').innerHTML.includes('运行 #1'), '介绍页应显示运行 #1');
assert.ok(byId('timeline').innerHTML.includes('F1'), '时间条应有前向芯片');
assert.ok(byId('palette').children.length === 8, '节点库应有 8 个节点类型');
console.log('SMOKE boot OK: palette=8, explain intro rendered');

// 2) 模拟点选 x 输入节点（svg pointerdown 委托）
const svg = byId('canvas');
const nodeTarget = { closest(sel) { return sel === '.node-g' ? { dataset: { nodeId: 'p_shared_x' } } : null; } };
svg._listeners.pointerdown[0]({ button: 0, target: nodeTarget, preventDefault() {} });
assert.ok(byId('inspector').innerHTML.includes('inspValue'), '选中输入节点后应出现数值输入');

// 3) 把 x 从 3 改为 4 并提交 change
const valueInput = byId('inspValue');
valueInput.value = '4';
const changeHandlers = valueInput._listeners.change ?? [];
assert.ok(changeHandlers.length >= 1, '数值输入应有 change 监听');
changeHandlers[0]({ target: valueInput });
assert.ok(byId('runBanner').innerHTML.includes('#2'), '改版后横幅应指向运行 #2');
assert.ok(byId('outputList').innerHTML.includes('y=32'), `x=4 时 f 应为 32，输出列表：${byId('outputList').innerHTML.slice(0, 200)}`);
console.log('SMOKE edit OK: x=3→4 触发运行 #2');

// 4) 单步走完新运行（3 前向 + 3 反向 = 6 步），每步渲染不应抛错
for (let i = 0; i < 6; i += 1) click('stepBtn');
const explainEnd = byId('tab-explain').innerHTML;
assert.ok(explainEnd.includes('到达伴随'), '第 6 步应停在最后一个反向步（x）');
assert.ok(explainEnd.includes('16'), 'x=4 时最后一步伴随应为 16（df/dx）');
console.log('SMOKE stepping OK: 6 steps rendered, final explain contains 16');

// 5) 载入分段函数材料，走到 max 折点反向步（B1 = m）
byId('presetSelect').value = 'piecewise';
click('loadPresetBtn');
// 前向 3 步
for (let i = 0; i < 3; i += 1) click('stepBtn');
// 第一个反向步即 max 折点
click('stepBtn');
const tieHtml = byId('tab-explain').innerHTML;
assert.ok(tieHtml.includes('不可导'), '折点步应显示不可导');
assert.ok(tieHtml.includes('左分支') && tieHtml.includes('右分支'), '折点步应同时显示左右分支');
assert.ok(tieHtml.includes('次梯度'), '应显示次梯度集合');
console.log('SMOKE piecewise tie OK: 折点讲解含双分支与次梯度');

// 6) 版本面板应列出 3 次运行（#1 shared 旧、#2 x=4、#3 piecewise）
const versionsHtml = byId('tab-versions').innerHTML;
assert.ok(versionsHtml.includes('#1') && versionsHtml.includes('#2') && versionsHtml.includes('#3'), '版本列表应含三次运行');
assert.ok(versionsHtml.includes('旧带已失效'), '旧运行应标记失效');
console.log('SMOKE versions OK: 3 runs listed with invalidation badges');

// 7) 差分面板应给出 piecewise x=0 的 skip 行
const diffHtml = byId('tab-diff').innerHTML;
assert.ok(diffHtml.includes('跳过差分') || diffHtml.includes('不可导'), '差分面板应跳过折点');
console.log('SMOKE diff panel OK: tie point skipped');

if (errors.length) {
  console.error('SMOKE FAIL: uncaught errors', errors);
  process.exit(1);
}
console.log('SMOKE_DOM_OK');
process.exit(0);
