// tests/render.smoke.test.mjs — 用最小 SVG DOM 桩验证渲染层结构（CI 无浏览器环境）。
// 桩只实现 render.mjs 实际用到的接口；事件交互由人工在浏览器中验证。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { render, labelOf } from '../app/js/render.mjs';
import { applyAction, createModel, CONFIRMED, PENDING } from '../app/js/model.mjs';

class FakeNode {
  constructor(name) {
    this.name = name;
    this.attrs = {};
    this.children = [];
    this.textContent = '';
  }
  setAttribute(k, v) { this.attrs[k] = String(v); }
  removeAttribute(k) { delete this.attrs[k]; }
  appendChild(c) { this.children.push(c); return c; }
  replaceChildren(...kids) { this.children = kids; }
  queryAll(sel) {
    const out = [];
    const walk = (n) => {
      for (const c of n.children) {
        if (c.attrs.class && c.attrs.class.split(/\s+/).includes(sel)) out.push(c);
        walk(c);
      }
    };
    walk(this);
    return out;
  }
}

globalThis.document = {
  createElementNS: (_ns, name) => new FakeNode(name),
};

function sampleModel() {
  let model = createModel();
  model = applyAction(model, {
    type: 'addRope',
    rope: { name: '甲', color: '#d83931', closed: false, points: [
      { x: 150, y: 80 }, { x: 150, y: 400 }, { x: 450, y: 400 },
    ] },
  });
  model = applyAction(model, {
    type: 'addRope',
    rope: { name: '乙', color: '#1f7a4d', closed: false, points: [
      { x: 60, y: 200 }, { x: 520, y: 200 },
    ] },
  });
  return model;
}

test('渲染：待确认点画菱形且无断口；确认后产生下穿断口与选择环', () => {
  let model = sampleModel();
  const svg = new FakeNode('svg');
  render(svg, model);
  assert.equal(svg.queryAll('pending-mark').length, 1);
  assert.equal(svg.queryAll('gap').length, 0, '未确认交叉不画断口');
  assert.equal(svg.queryAll('endpoint').length, 4, '两根开口绳共四个真实端点');
  assert.equal(svg.queryAll('point').length, 5);

  const c = model.crossings[0];
  const m = c.members[0];
  model = applyAction(model, {
    type: 'confirmCrossing', crossingId: c.id,
    overMember: { ropeId: m.ropeId, beforePointId: m.beforePointId, afterPointId: m.afterPointId },
  });
  render(svg, model, { selectedCrossingId: c.id });
  assert.equal(svg.queryAll('gap').length, 1, '已确认交叉画一个下穿断口');
  assert.equal(svg.queryAll('pending-mark').length, 0);
  assert.equal(svg.queryAll('select-ring').length, 1);
  const confirmed = model.crossings.find((x) => x.id === c.id);
  assert.match(labelOf(model, confirmed), /上穿/);
});

test('渲染：封闭绳环画阅读起点标记与环向箭头，不画绳头', () => {
  let model = createModel();
  model = applyAction(model, {
    type: 'addRope',
    rope: { name: '环', color: '#2f6fed', closed: true, points: [
      { x: 100, y: 100 }, { x: 300, y: 100 }, { x: 300, y: 300 }, { x: 100, y: 300 },
    ] },
  });
  const svg = new FakeNode('svg');
  render(svg, model);
  assert.equal(svg.queryAll('origin-mark').length, 1);
  assert.equal(svg.queryAll('loop-arrow').length, 1);
  assert.equal(svg.queryAll('endpoint').length, 0);
});

test('渲染：悬空确认点显示警告三角，不再产生断口', () => {
  let model = sampleModel();
  const c = model.crossings[0];
  const m = c.members[0];
  model = applyAction(model, {
    type: 'confirmCrossing', crossingId: c.id,
    overMember: { ropeId: m.ropeId, beforePointId: m.beforePointId, afterPointId: m.afterPointId },
  });
  const [p0, p1] = model.ropes[1].points;
  model = applyAction(model, { type: 'movePoint', ropeId: model.ropes[1].id, pointId: p0.id, x: 50, y: 20 });
  model = applyAction(model, { type: 'movePoint', ropeId: model.ropes[1].id, pointId: p1.id, x: 600, y: 20 });
  const dangling = model.crossings.find((x) => x.id === c.id);
  assert.equal(dangling.dangling, true);
  const svg = new FakeNode('svg');
  render(svg, model);
  assert.equal(svg.queryAll('dangling-mark').length, 1);
  assert.equal(svg.queryAll('gap').length, 0);
  assert.equal(labelOf(model, dangling).includes('悬空'), true);
  void CONFIRMED;
  void PENDING;
});
