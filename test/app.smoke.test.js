// 页面主控冒烟测试：用最小 DOM/Canvas 桩在 Node 中加载真实的 app.js，
// 驱动初始化、参数调整、选点查看、张量拖动与撤销等事件路径。
// 不验证像素正确性（那由纯算法测试覆盖），只验证主控串联无异常且状态正确。

import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';

const RES = 40; // 小分辨率，冒烟测试足够且快速
const rafQueue = [];

function flushRaf() {
  // render() 内部还有一层 rAF，循环到队列清空。
  let guard = 0;
  while (rafQueue.length && guard++ < 10) {
    const fns = rafQueue.splice(0);
    fns.forEach((fn) => fn());
  }
}

function makeCtx2d() {
  return new Proxy(
    {},
    {
      get(target, prop) {
        if (prop in target) return target[prop];
        return () => {}; // 所有绘制方法均为空操作
      },
      set(target, prop, value) {
        target[prop] = value;
        return true;
      },
    },
  );
}

function makeElement(id) {
  const listeners = new Map();
  return {
    id,
    value: '',
    textContent: '',
    innerHTML: '',
    hidden: false,
    disabled: false,
    checked: false,
    style: {},
    listeners,
    addEventListener(type, fn) {
      if (!listeners.has(type)) listeners.set(type, []);
      listeners.get(type).push(fn);
    },
    removeEventListener() {},
    dispatch(type, event) {
      (listeners.get(type) || []).forEach((fn) => fn(event));
    },
    appendChild() {},
    setPointerCapture() {},
    getBoundingClientRect() {
      return { left: 0, top: 0, width: 640, height: 640 };
    },
  };
}

let app;
const radios = [];

before(async () => {
  globalThis.__TENSOR_LIC_RESOLUTION__ = RES;
  globalThis.requestAnimationFrame = (fn) => {
    rafQueue.push(fn);
    return rafQueue.length;
  };

  const elements = new Map();
  const ids = [
    'canvas', 'compute-status', 'field-preset', 'noise-seed', 'apply-seed',
    'kernel-length', 'kernel-value', 'streamline-density', 'show-streamlines',
    'show-handles', 'compare-hint', 'undo-edit', 'reset-field', 'inspect-panel',
  ];
  ids.forEach((id) => elements.set(id, makeElement(id)));

  const ctx2d = makeCtx2d();
  elements.get('canvas').getContext = () => ctx2d;

  radios.push(
    Object.assign(makeElement('r-current'), { value: 'current', checked: true }),
    Object.assign(makeElement('r-before'), { value: 'before' }),
    Object.assign(makeElement('r-diff'), { value: 'diff' }),
  );

  globalThis.document = {
    getElementById: (id) => elements.get(id),
    createElement: (tag) => {
      const el = makeElement(tag);
      el.width = RES;
      el.height = RES;
      el.getContext = () => ctx2d;
      return el;
    },
    querySelectorAll: (selector) => (selector === 'input[name="compare"]' ? radios : []),
    querySelector: () => radios[0],
  };

  ({ app } = await import('../app.js'));
  flushRaf();
});

after(() => {
  delete globalThis.document;
  delete globalThis.requestAnimationFrame;
  delete globalThis.__TENSOR_LIC_RESOLUTION__;
});

test('初始化：场、锁定噪声与首张 LIC 纹理就绪', () => {
  assert.ok(app.state.field);
  assert.ok(app.state.noise);
  assert.equal(app.state.noise.width, RES);
  assert.ok(app.state.licCurrent);
  assert.equal(app.state.licCurrent.gray.length, RES * RES);
  assert.match(elements_text('compute-status'), /LIC/);
});

function elements_text(id) {
  return globalThis.document.getElementById(id).textContent;
}

test('切换到各向同性核心场后重新计算，退化掩码非空', () => {
  const select = globalThis.document.getElementById('field-preset');
  select.value = 'isotropic-core';
  select.dispatch('change');
  flushRaf();
  const masked = app.state.licCurrent.degenerate.reduce((n, v) => n + v, 0);
  assert.ok(masked > 0, '核心场应产生退化区掩码');
  assert.equal(app.state.beforeField, null, '切换预设应清空编辑快照');
});

test('调整积分长度：参数与有效长度随之变化', () => {
  // 取靠近边缘的非退化像素（核心场中心是退化点，有效长度恒为 0）。
  const idx = 2 * RES + 2;
  const before = app.state.licCurrent.effLength[idx];
  const slider = globalThis.document.getElementById('kernel-length');
  slider.value = '36';
  slider.dispatch('input');
  flushRaf();
  assert.equal(app.state.kernelPixels, 36);
  const after = app.state.licCurrent.effLength[idx];
  assert.ok(after > before, `有效长度应随核长增大：${before} -> ${after}`);
});

test('噪声种子可更换且锁定：应用后噪声整体改变', () => {
  const oldNoise = app.state.noise.values.slice(0, 8);
  const input = globalThis.document.getElementById('noise-seed');
  input.value = '424242';
  globalThis.document.getElementById('apply-seed').dispatch('click');
  flushRaf();
  assert.equal(app.state.noiseSeed, 424242);
  assert.notDeepEqual(Array.from(app.state.noise.values.slice(0, 8)), Array.from(oldNoise));
});

test('选点查看：面板展示张量分解结果', () => {
  app.inspectPoint(RES / 2, RES / 2, app.state.licCurrent && {
    scaleX: (RES - 1) / (app.state.field.nx - 1),
    scaleY: (RES - 1) / (app.state.field.ny - 1),
    toField(px, py) {
      return { x: px / this.scaleX, y: py / this.scaleY };
    },
    toPixel(x, y) {
      return { x: x * this.scaleX, y: y * this.scaleY };
    },
  });
  const html = globalThis.document.getElementById('inspect-panel').innerHTML;
  assert.match(html, /各向异性/);
  assert.match(html, /主轴角度/);
});

test('拖动格点张量：留存编辑前快照，编辑后纹理更新且可撤销', () => {
  // 切回旋转场：核心场中心各向同性，旋转主轴不会改变分量。
  const select = globalThis.document.getElementById('field-preset');
  select.value = 'rotating';
  select.dispatch('change');
  flushRaf();

  const gridIdx = 6 * app.state.field.nx + 6;
  const beforeTensor = { ...app.state.field.get(6, 6) };

  app.beginDrag(gridIdx, { pointerId: 1 });
  assert.ok(app.state.beforeField, '首次拖动应留存编辑前场快照');
  assert.equal(radios.every((r) => r.disabled), false, '对比单选应被启用');

  // 画布显示尺寸 640、内部分辨率 RES；拖动阈值按内部像素判定，需要足够大的位移。
  const scale = 640 / RES;
  const centerInternal = 6 * ((RES - 1) / (app.state.field.nx - 1));
  const centerClient = centerInternal * scale;
  app.onDragMove({ clientX: centerClient + 160, clientY: centerClient - 160 });
  flushRaf();

  const edited = app.state.field.get(6, 6);
  assert.ok(
    Math.abs(edited.a - beforeTensor.a) > 1e-9 || Math.abs(edited.b - beforeTensor.b) > 1e-9,
    '被拖动格点的张量分量应发生变化',
  );
  assert.equal(app.state.preview, true, '拖动过程应处于低分辨率预览模式');
  assert.ok(app.state.licBeforePreview, '预览模式应保留编辑前的低分辨率纹理');
  assert.equal(app.state.licCurrentPreview.width, RES);

  app.endDrag();
  flushRaf();
  assert.equal(app.state.preview, false, '松手后恢复全分辨率');
  assert.ok(app.state.licBefore, '松手后应计算编辑前的全分辨率纹理');
  assert.equal(app.state.licCurrent.width, RES);

  // 撤销恢复编辑前的场（state.field 会指向当时留存的快照对象）。
  globalThis.document.getElementById('undo-edit').dispatch('click');
  flushRaf();
  assert.equal(app.state.beforeField, null);
  assert.deepEqual(app.state.field.get(6, 6), beforeTensor);
});
