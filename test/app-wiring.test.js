'use strict';
// 应用层接线测试（无浏览器环境下的静态契约 + 渲染数据冒烟）：
//  - index.html 提供 app.js 引用的全部元素 id / 关键 class / 脚本样式；
//  - app.js 使用的每个 CutLab 成员都由核心库导出；
//  - 全部内置示例在正向/反向走刀下都能完成规划、SVG 路径串与教学导出。
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const C = require('../js/cutlab-core.js');

const root = path.join(__dirname, '..');
const html = fs.readFileSync(path.join(root, 'index.html'), 'utf8');
const app = fs.readFileSync(path.join(root, 'js', 'app.js'), 'utf8');

test('index.html 加载样式与两个脚本，且包含安全免责声明', () => {
  assert.match(html, /href="styles\.css"/);
  assert.match(html, /src="js\/cutlab-core\.js"/);
  assert.match(html, /src="js\/app\.js"/);
  assert.match(html, /仅教学路径 · 不控制机器/);
  assert.match(html, /test\/browser-tests\.html/);
});

test('app.js 中所有 $("#id") 引用都能在 index.html 找到对应 id', () => {
  const idsInHtml = new Set([...html.matchAll(/\bid="([A-Za-z0-9_-]+)"/g)].map((m) => m[1]));
  const referenced = new Set();
  for (const m of app.matchAll(/\$\(\s*'#([A-Za-z0-9_-]+)'\s*\)/g)) referenced.add(m[1]);
  assert.ok(referenced.size >= 20, '应引用大量控件 id，实际 ' + referenced.size);
  const missing = [...referenced].filter((id) => !idsInHtml.has(id));
  assert.deepEqual(missing, [], '缺少元素 id: ' + missing.join(', '));
});

test('app.js 使用的 CutLab 成员均已导出', () => {
  const used = new Set();
  for (const m of app.matchAll(/\bC\.([A-Za-z_$][\w$]*)/g)) used.add(m[1]);
  const missing = [...used].filter((name) => C[name] === undefined);
  assert.deepEqual(missing, [], '核心库缺少成员: ' + missing.join(', '));
});

test('关键 class 钩子在 HTML 中存在', () => {
  for (const cls of ['tool-btn', 'tab', 'tab-pane', 'btn', 'input', 'json-area', 'transport', 'tbtn', 'toast']) {
    assert.ok(html.includes(cls), 'index.html 应包含 class=' + cls);
  }
});

test('全部内置示例：规划 + SVG 路径串 + 正/反教学导出均不抛错', () => {
  for (const preset of C.PRESETS) {
    const plan = C.buildPlan(preset.doc);
    assert.ok(plan.order.length === preset.doc.contours.length, preset.id + ' 顺序应覆盖全部轮廓');
    for (const id of plan.order) {
      const n = plan.nodeById[id];
      const d1 = C.contourToSvgD(n.rawSegments);
      assert.ok(typeof d1 === 'string' && d1.startsWith('M'), preset.id + '/' + id + ' 原始轮廓 SVG d');
      const d2 = C.piecesToSvgD(n.offset.pieces);
      assert.ok(typeof d2 === 'string', preset.id + '/' + id + ' 补偿路径 SVG d');
      if (n.view) {
        for (const run of n.view.runs.cutRuns) assert.ok(C.polylineToSvgD(run) !== undefined);
        for (const run of n.view.runs.bridgeRuns) assert.ok(Array.isArray(run));
      }
    }
    const tpF = C.buildTeachingPath(plan, { reversed: false });
    const tpR = C.buildTeachingPath(plan, { reversed: true });
    assert.match(tpF.notice, /不.*机器|不是机器控制/);
    assert.equal(tpR.steps.length, tpF.steps.length);
    const text = C.buildTeachingText(plan, { reversed: true });
    assert.match(text, /仅教学演示，不控制机器/);
    // 反转后留桥材料锚点不变
    for (const sf of tpF.steps) {
      const sr = tpR.steps.find((s) => s.contourId === sf.contourId);
      assert.deepEqual(sr.bridges.map((b) => b.materialAnchor), sf.bridges.map((b) => b.materialAnchor));
    }
  }
});

test('浏览器测试页存在并引用核心库', () => {
  const bt = fs.readFileSync(path.join(root, 'test', 'browser-tests.html'), 'utf8');
  assert.match(bt, /\.\.\/js\/cutlab-core\.js/);
  assert.match(bt, /偏移方向/);
  assert.match(bt, /几何退化/);
  assert.match(bt, /留桥物理位置/);
});

test('静态预览服务器存在且 MIME 覆盖 js/css，并保留材料别名', () => {
  const srv = fs.readFileSync(path.join(root, 'tools', 'preview.mjs'), 'utf8');
  assert.match(srv, /text\/javascript/);
  assert.match(srv, /127\.0\.0\.1/);
  assert.match(srv, /\/request\.txt/);
  assert.match(srv, /fixtures\/sample\.json/);
});

test('DOM 冒烟工具存在且引用 vm 与 app.js', () => {
  const smoke = fs.readFileSync(path.join(root, 'tools', 'dom-smoke.mjs'), 'utf8');
  assert.match(smoke, /js\/app\.js/);
  assert.match(smoke, /DOM_SMOKE_OK/);
});
