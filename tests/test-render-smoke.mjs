// 渲染层冒烟测试：用最小 DOM 桩驱动 renderSeal / renderPrint / renderComponents，
// 验证渲染接线（真实浏览器 DOM 行为由手动预览确认）。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createState, addGlyph, addCut, moveGlyph, MODES } from '../src/core.js';
import { renderSeal, renderPrint, renderComponents } from '../src/render.js';

function fakeNode(name) {
  return {
    name,
    attrs: {},
    children: [],
    style: {},
    dataset: {},
    textContent: '',
    setAttribute(k, v) { this.attrs[k] = String(v); if (k.startsWith('data-')) this.dataset[k.slice(5)] = String(v); },
    appendChild(c) { this.children.push(c); return c; },
    removeChild(c) { const i = this.children.indexOf(c); if (i >= 0) this.children.splice(i, 1); },
    get firstChild() { return this.children[0] ?? null; },
    closest() { return null; },
  };
}

globalThis.document = {
  createElementNS: (_ns, name) => fakeNode(name),
  createTextNode: (t) => ({ text: String(t) }),
};

function fakeSvg() {
  const svg = fakeNode('svg');
  svg.getScreenCTM = () => { throw new Error('not used in render'); };
  return svg;
}

function fakeCanvas() {
  return {
    getContext() {
      return {
        createImageData: (w, h) => ({ data: new Uint8ClampedArray(w * h * 4) }),
        putImageData() {},
      };
    },
  };
}

function findByKind(node, kind, out = []) {
  if (node.attrs && node.attrs['data-kind'] === kind) out.push(node);
  for (const c of node.children || []) findByKind(c, kind, out);
  return out;
}

function findByName(node, name, out = []) {
  if (node.name === name) out.push(node);
  for (const c of node.children || []) findByName(c, name, out);
  return out;
}

test('renderSeal 画出字形、孔路径、刀路与失配状态', () => {
  const state = createState(200);
  const inst = addGlyph(state, 'ring', { x: 10, y: 10 });
  addGlyph(state, 'lines', { x: 10, y: 110 });
  const cut = addCut(state, { from: { x: 35, y: 35 }, to: { x: 45, y: 45 }, width: 6 });
  assert.equal(cut.ownerId, inst.id);
  moveGlyph(state, inst.id, { x: 40, y: 30 }); // 刀路失配

  const svg = fakeSvg();
  renderSeal(svg, state, {
    tool: 'carve',
    preview: { from: { x: 5, y: 5 }, to: { x: 90, y: 90 }, width: 4, riskStrokeKeys: ['g:2/line-a'] },
  });

  const glyphs = findByKind(svg, 'glyph');
  assert.equal(glyphs.length, 2);
  const paths = findByName(svg, 'path').filter((p) => p.attrs['fill-rule'] === 'evenodd');
  assert.equal(paths.length, 3); // ring 一条（带孔）+ lines 两条
  const holePath = paths.find((p) => (p.attrs.d.match(/M/g) || []).length >= 2);
  assert.ok(holePath, '带孔笔画的 path 同时包含外框与孔子路径');

  const cuts = findByKind(svg, 'cut');
  assert.equal(cuts.length, state.cuts.length);
  const mismatchLine = cuts.find((c) => c.children.some((n) => n.attrs && n.attrs['stroke-dasharray']));
  assert.ok(mismatchLine, '失配刀路以虚线绘制');
  assert.equal(cut.ownerId, inst.id);

  const previews = findByKind(svg, 'preview-cut');
  assert.equal(previews.length, 1);
});

test('renderPrint 与 renderComponents 在两种印式下都可运行并返回连通块数', () => {
  const state = createState(200);
  addGlyph(state, 'lines', { x: 10, y: 10 });
  addCut(state, { from: { x: 20, y: 60 }, to: { x: 75, y: 60 }, width: 8 });

  const canvas = fakeCanvas();
  renderPrint(canvas, state, 60);
  state.mode = MODES.WHITE;
  renderPrint(canvas, state, 60);
  const count = renderComponents(fakeCanvas(), state, 60);
  assert.ok(count >= 2);
});

test('浏览器入口模块可在无 DOM 环境下被导入（DOM 仅在调用时使用）', async () => {
  await import('../src/render.js');
  await import('../src/app.js');
  assert.ok(true);
});
