// 界面冒烟测试：用最小 DOM 桩跑通 app.js 的初始化与全部按钮/滑杆路径，
// 捕捉渲染函数里的笔误（未定义变量、错误 id 等）。不验证像素，只验证不抛异常且关键面板被填充。
import test from 'node:test';
import assert from 'node:assert/strict';

// ---- 最小 DOM 桩 ----
function makeCtxStub() {
  return new Proxy({}, {
    get: (t, k) => (typeof k === 'string' ? () => {} : undefined),
    set: () => true,
  });
}
function makeEl(id) {
  const handlers = {};
  const children = new Map();
  const el = {
    id,
    value: '0',
    textContent: '',
    innerHTML: '',
    className: '',
    min: 0, max: 0, step: 0, open: false,
    width: 0, height: 0,
    style: {},
    files: [],
    addEventListener: (ev, fn) => { (handlers[ev] ??= []).push(fn); },
    dispatch: (ev, arg) => { for (const fn of handlers[ev] ?? []) fn(arg ?? { target: el }); },
    appendChild: (c) => c,
    remove: () => {},
    click: () => el.dispatch('click'),
    querySelector: (sel) => {
      if (!children.has(sel)) children.set(sel, makeEl(id + '>' + sel));
      return children.get(sel);
    },
    getContext: () => makeCtxStub(),
    getBoundingClientRect: () => ({ left: 0, top: 0 }),
  };
  return el;
}

const ids = [
  'inA', 'inB', 'inC', 'inD', 'inV', 'inK1', 'inK2', 'btnApplySetup', 'btnSolve', 'btnDilute',
  'btnFeed', 'btnUndo', 'btnSave', 'btnLoad', 'fileLoad', 'btnEx1', 'btnEx2', 'projectTitle',
  'msgArea', 'diluteDV', 'feedSpecies', 'feedAmount', 'stateLine', 'xi1Range', 'xi1Num',
  'xi2Range', 'xi2Num', 'sliderHint', 'mapCanvas', 'barsCanvas', 'speciesCards', 'qPanel',
  'consPanel', 'comparisonInfo', 'solverStatus', 'solverMessage', 'stepsTable', 'stepsDetails', 'timelineList',
];
const registry = new Map(ids.map((id) => [id, makeEl(id)]));

globalThis.window = { devicePixelRatio: 1 };
globalThis.document = {
  getElementById: (id) => {
    if (!registry.has(id)) throw new Error(`app.js 引用了不存在的元素 #${id}`);
    return registry.get(id);
  },
  createElement: (tag) => makeEl(tag),
};
const store = new Map();
globalThis.localStorage = {
  getItem: (k) => (store.has(k) ? store.get(k) : null),
  setItem: (k, v) => store.set(k, String(v)),
  removeItem: (k) => store.delete(k),
};

// 初始输入值（对应 index.html 的默认值）
const defaults = { inA: '1', inB: '1', inC: '0', inD: '0', inV: '1', inK1: '2', inK2: '0.5', diluteDV: '1', feedAmount: '0.5', feedSpecies: 'A' };
for (const [id, v] of Object.entries(defaults)) registry.get(id).value = v;

await import('../src/app.js');

const el = (id) => registry.get(id);

test('初始化后各面板被渲染', () => {
  assert.ok(el('speciesCards').innerHTML.includes('共享反应物'), '物种卡应包含 A 的角色说明');
  assert.ok(el('qPanel').innerHTML.includes('反应商无定义'), '初始 C=D=0 时应如实提示 Q 无定义');
  assert.ok(el('consPanel').innerHTML.includes('T1'), '守恒量面板应有 T1');
  assert.ok(el('timelineList').innerHTML.includes('初始设定'), '时间线应有 setup 事件');
  assert.ok(el('sliderHint').textContent.includes('共用同一份 A'), '滑杆提示应说明共享 A');
});

test('滑杆拖动被夹取在可行域内，且联动更新另一根滑杆的区间', () => {
  el('xi1Range').value = '0.6';
  el('xi1Range').dispatch('input');
  // ξ1=0.6 时 ξ2 上界 = min(0.6+0, 1-0.6) = 0.4
  assert.ok(Math.abs(Number(el('xi2Range').max) - 0.4) < 1e-9, `ξ2 上界应为 0.4，实得 ${el('xi2Range').max}`);
  el('xi2Range').value = '0.9'; // 越界 → 应被夹回 0.4
  el('xi2Range').dispatch('input');
  assert.ok(Math.abs(Number(el('xi2Num').value) - 0.4) < 1e-9, '越界的 ξ2 必须被夹回边界');
  assert.ok(el('speciesCards').innerHTML.includes('n ='), '拖动后物种卡应更新');
  el('xi1Range').value = '0.3'; // 拖入内部后 Q 有定义
  el('xi1Range').dispatch('input');
  el('xi2Range').value = '0.2';
  el('xi2Range').dispatch('input');
  assert.ok(el('qPanel').innerHTML.includes('Q ='), '内部点应显示 Q 值');
});

test('求平衡 → 稀释 → 补料 → 撤销 全流程不抛异常', () => {
  el('btnSolve').click();
  assert.ok(el('solverStatus').innerHTML.includes('收敛'), '应显示收敛徽章');
  assert.ok(el('stepsTable').querySelector('tbody').innerHTML.length > 50, '应有逐步求解记录');
  assert.ok(el('timelineList').innerHTML.includes('求平衡'));

  el('btnDilute').click();
  assert.ok(el('stateLine').textContent.includes('V = 2'), '稀释后 V 应为 2 L');
  assert.ok(el('comparisonInfo').textContent.includes('对照'), '扰动后应保留对照');

  el('feedSpecies').value = 'C';
  el('btnFeed').click();
  assert.ok(el('timelineList').innerHTML.includes('补加 C'));

  el('btnUndo').click();
  assert.ok(el('timelineList').innerHTML.includes('撤销'), '撤销应出现在时间线');
});

test('载入样例与保存项目', () => {
  el('btnEx1').click();
  assert.ok(el('projectTitle').textContent.includes('资源竞争'));
  assert.ok(el('timelineList').innerHTML.includes('补料'));
  el('btnEx2').click();
  assert.ok(el('projectTitle').textContent.includes('连续稀释'));
  el('btnSave').click(); // Blob + createObjectURL 在 Node 中可用
  assert.ok([...store.keys()].some((k) => k.includes('project')), '保存应写入本地存储');
});

test('应用初始设定开始新项目', () => {
  el('inA').value = '1.5'; el('inK1').value = '3';
  el('btnApplySetup').click();
  assert.ok(el('stateLine').textContent.includes('K1 = 3'));
  assert.ok(el('timelineList').innerHTML.includes('n₀'));
});
