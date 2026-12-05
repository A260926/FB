/**
 * DOM 层快速测试：用 jsdom 装载 index.html + app.js，
 * 验证页面初始化、预设切换、角度调整、消光显示与逐级表格。
 *
 * WebGL / Canvas 在 jsdom 中不可用，因此用桩替代 getContext，
 * 只验证应用逻辑与 DOM 接线，物理正确性由其它测试覆盖。
 *
 * 运行：node --test tests/dom.test.mjs
 */

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';

let JSDOM = null;
try {
  ({ JSDOM } = await import('jsdom'));
} catch {
  // jsdom 未安装时跳过 DOM 测试；物理与渲染契约仍由其它测试覆盖。
}

const root = new URL('../', import.meta.url);
let loadCounter = 0;

async function loadPage() {
  if (!JSDOM) return null;
  loadCounter += 1;
  const html = await readFile(new URL('index.html', root), 'utf8');
  const dom = new JSDOM(html, {
    url: 'http://localhost/',
    pretendToBeVisual: true,
    runScripts: 'outside-only',
  });
  const { window } = dom;

  // Canvas 上下文桩
  const context2dStub = {
    setTransform() {},
    clearRect() {},
    fillRect() {},
    beginPath() {},
    moveTo() {},
    lineTo() {},
    arc() {},
    arcTo() {},
    rect() {},
    clip() {},
    stroke() {},
    fill() {},
    closePath() {},
    save() {},
    restore() {},
    fillText() {},
    createLinearGradient() { return { addColorStop() {} }; },
    createRadialGradient() { return { addColorStop() {} }; },
    setLineDash() {},
    measureText() { return { width: 0 }; },
  };

  window.HTMLCanvasElement.prototype.getContext = function getContext(type) {
    if (type === '2d') return context2dStub;
    return null;
  };
  Object.defineProperty(window.HTMLCanvasElement.prototype, 'getBoundingClientRect', {
    value() {
      return { width: 400, height: 300, top: 0, left: 0, right: 400, bottom: 300 };
    },
  });
  window.devicePixelRatio = 1;
  window.requestAnimationFrame = () => 1;
  window.matchMedia = () => ({ matches: true, addEventListener() {}, removeEventListener() {} });

  // app.js 依赖模块；把 window 暴露到全局以加载 ES module
  globalThis.window = window;
  globalThis.document = window.document;
  globalThis.requestAnimationFrame = window.requestAnimationFrame;
  globalThis.matchMedia = window.matchMedia;
  globalThis.HTMLElement = window.HTMLElement;
  globalThis.HTMLCanvasElement = window.HTMLCanvasElement;

  await import(`../src/app.js?dom-test=${loadCounter}`);
  return { dom, window, document: window.document };
}

function readoutNumber(document) {
  const node = document.querySelector('#summaryReadout span');
  return node ? node.textContent : '';
}

const domTest = JSDOM ? test : test.skip;

domTest('页面初始化后默认加载交叉偏振，并显示消光', async () => {
  const loaded = await loadPage();
  if (!loaded) return;
  const { window, document } = loaded;
  const api = window.__polarizationDemo;
  assert.ok(api, '应暴露调试接口');

  const state = api.getState();
  assert.equal(state.stages.length, 2);
  assert.equal(state.stages[0].type, 'linear-polarizer');
  assert.equal(state.stages[1].angleDeg, 90);

  const scene = api.getScene();
  const analysis = api.getAnalysis();
  assert.ok(scene.result.intensity < 1e-20);
  assert.ok(analysis.intensity < 1e-20);

  const readout = document.querySelector('#summaryReadout').textContent;
  assert.match(readout, /0\.00%/);
  assert.match(readout, /消光/);
  assert.match(document.querySelector('#ellipseState').textContent, /消光/);
  assert.equal(document.querySelector('#screenReadout').dataset.extinct, 'true');
});

domTest('椭圆叠加层在消光时不绘制亮轨迹（DOM 文本为空场状态）', async () => {
  const { document } = await loadPage();
  assert.match(document.querySelector('#ellipseState').textContent, /消光|低于可绘阈值/);
});

domTest('切换到圆偏振预设后屏幕强度为 100%', async () => {
  const { window, document } = await loadPage();
  const api = window.__polarizationDemo;
  const buttons = [...document.querySelectorAll('.preset-button')];
  const circularButton = buttons.find((button) => button.dataset.preset === 'circular');
  assert.ok(circularButton, '应存在圆偏振预设按钮');
  circularButton.click();

  const scene = api.getScene();
  assert.ok(Math.abs(scene.result.intensity - 1) < 1e-10);
  const readout = document.querySelector('#summaryReadout').textContent;
  assert.match(readout, /100\.00%/);
  assert.match(readout, /圆偏振/);
  assert.match(document.querySelector('#ellipseReadout').textContent, /CIRCLE|圆偏振/);
});

domTest('逐级表格包含光源与每一级复振幅', async () => {
  const { window, document } = await loadPage();
  const api = window.__polarizationDemo;
  const rows = [...document.querySelectorAll('#amplitudeTableBody tr')];
  assert.equal(rows.length, api.getScene().result.stages.length);
  assert.equal(rows[0].textContent.includes('E₀'), true);
  assert.equal(rows[1].textContent.includes('偏振片'), true);
});

domTest('修改轴角后结果实时更新（交叉偏振改为平行）', async () => {
  const { window, document } = await loadPage();
  const api = window.__polarizationDemo;
  const state = api.getState();
  const secondUid = state.stages[1].uid;

  // 直接通过状态接口改变角度，模拟检查器滑块
  const next = {
    ...state,
    stages: state.stages.map((stage) => (
      stage.uid === secondUid ? { ...stage, angleDeg: 0 } : stage
    )),
    activeStageUid: secondUid,
  };
  api.setState(next);

  const scene = api.getScene();
  assert.ok(Math.abs(scene.result.intensity - 1) < 1e-10);
  assert.match(document.querySelector('#summaryReadout').textContent, /100\.00%/);
});

domTest('换序预设的两个变体显示不同最终强度', async () => {
  const { window, document } = await loadPage();
  const api = window.__polarizationDemo;
  const buttons = [...document.querySelectorAll('.preset-button')];
  const reorderButton = buttons.find((button) => button.dataset.preset === 'reorder');
  assert.ok(reorderButton);
  reorderButton.click();

  const variants = [...document.querySelectorAll('.variant-button')];
  assert.equal(variants.length, 2);

  variants[0].click();
  const first = api.getScene().result.intensity;
  variants[1].click();
  const second = api.getScene().result.intensity;
  assert.ok(first < 1e-20, `次序 A 应消光，得到 ${first}`);
  assert.ok(Math.abs(second - 1) < 1e-10, `次序 B 应满强度，得到 ${second}`);
});

domTest('光源切换与全局相位不改变最终强度', async () => {
  const { window, document } = await loadPage();
  const api = window.__polarizationDemo;
  const initial = api.getScene().result.intensity;

  const slider = document.querySelector('#phaseSlider');
  slider.value = '90';
  slider.dispatchEvent(new window.Event('input', { bubbles: true }));

  const after = api.getScene().result.intensity;
  assert.ok(Math.abs(after - initial) < 1e-10);
});

domTest('元件检查器显示局部与全局矩阵', async () => {
  const { window, document } = await loadPage();
  const inspector = document.querySelector('#stageInspector');
  assert.equal(inspector.hidden, false);
  assert.match(inspector.textContent, /局部矩阵 D/);
  assert.match(inspector.textContent, /R\(θ\) D Rᵀ\(θ\)/);
  assert.match(inspector.textContent, /输入 E/);
});

domTest('点击元件卡片把该级设为活动并更新检查器', async () => {
  const { window, document } = await loadPage();
  const cards = [...document.querySelectorAll('.stage-card')];
  assert.equal(cards.length, 2);
  cards[1].click();
  const api = window.__polarizationDemo;
  assert.equal(api.getState().activeStageUid, api.getState().stages[1].uid);
  assert.match(document.querySelector('#stageInspector').textContent, /第 2 级/);
});

domTest('检查器角度输入实时更新光路与结果', async () => {
  const { window, document } = await loadPage();
  const api = window.__polarizationDemo;
  const range = document.querySelector('#angleRange');
  assert.ok(range, '检查器应包含轴角滑块');

  range.value = '45';
  range.dispatchEvent(new window.Event('input', { bubbles: true }));

  const stage = api.getState().stages.find((candidate) => candidate.uid === api.getState().activeStageUid);
  assert.equal(stage.angleDeg, 45);
  // 第一片 0°→45°：先损失 cos²45°=0.5，再被 90° 偏振片投影一半，最终 25%
  assert.match(document.querySelector('#summaryReadout').textContent, /25\.00%/);
});

