// 用极简 DOM 垫片在 Node 中执行 SVG 渲染器，覆盖三个示例与 3×3 情形的
// 矩阵图 / 概率轴 / 单纯形 / 2×2 最佳回应图代码路径，防止浏览器运行时错误。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Rat, R } from '../src/rat.mjs';
import { analyzeExample, analyzeGame, brGraph2x2 } from '../src/game.mjs';
import { renderMatrixSVG, renderBRGraph, renderFactorPlot, renderTernary } from '../src/svg.js';

// ---- 最小 SVG/DOM 垫片（仅实现 svg.js 用到的接口）----
function makeNode(tag) {
  return {
    tagName: tag,
    attrs: {},
    children: [],
    setAttribute(k, v) {
      this.attrs[k] = String(v);
    },
    appendChild(child) {
      this.children.push(child);
      return child;
    },
    get firstChild() {
      return this.children[0] ?? null;
    },
    removeChild(child) {
      const i = this.children.indexOf(child);
      if (i >= 0) this.children.splice(i, 1);
    },
  };
}
globalThis.document = {
  createElementNS(_ns, tag) {
    return makeNode(tag);
  },
  createTextNode(text) {
    return { text: String(text), children: [] };
  },
};

function walk(node, out = []) {
  if (node.text !== undefined) {
    out.push(node.text);
    return out;
  }
  for (const c of node.children || []) walk(c, out);
  return out;
}
function textOf(root) {
  return walk(root).join('');
}
function findAll(root, tag, acc = []) {
  if (root.tagName === tag) acc.push(root);
  for (const c of root.children || []) findAll(c, tag, acc);
  return acc;
}

test('矩阵 SVG：三个示例都能渲染并包含精确收益与纯均衡星标', () => {
  for (const id of ['pennies', 'bos', 'degenerate']) {
    const { game } = analyzeExample(id);
    const mount = makeNode('div');
    const svg = renderMatrixSVG(mount, game);
    assert.equal(svg.tagName, 'svg');
    const txt = textOf(svg);
    // 每个收益的精确文本都应出现（整数收益）
    for (let i = 0; i < game.m; i++) {
      for (let j = 0; j < game.n; j++) {
        assert.ok(txt.includes(game.A[i][j].toString()), `${id} 缺少 A[${i}][${j}]`);
        assert.ok(txt.includes(game.B[i][j].toString()), `${id} 缺少 B[${i}][${j}]`);
      }
    }
    if (game.pureNE.length) {
      assert.ok(txt.includes('★'), `${id} 应有纯均衡星标`);
      const rings = findAll(svg, 'rect').filter((r) => r.attrs.stroke === '#16a34a');
      assert.ok(rings.length >= game.pureNE.length, `${id} 纯均衡绿环数量不足`);
    }
  }
});

test('2×2 最佳回应图：阈值标签与均衡形状渲染', () => {
  const pennies = analyzeExample('pennies').game;
  const mount = makeNode('div');
  const svg = renderBRGraph(mount, brGraph2x2(pennies), pennies);
  const txt = textOf(svg);
  assert.ok(txt.includes('q*=1/2'));
  assert.ok(txt.includes('p*=1/2'));
  // 猜硬币只有一个均衡点 → 一个绿色圆点
  const circles = findAll(svg, 'circle').filter((c) => c.attrs.fill === '#16a34a');
  assert.equal(circles.length, 1);

  const deg = analyzeExample('degenerate').game;
  const svg2 = renderBRGraph(makeNode('div'), brGraph2x2(deg), deg);
  const txt2 = textOf(svg2);
  assert.ok(txt2.includes('p*=2/5'));
  assert.ok(txt2.includes('行玩家对所有 q 无差异'));
  // Z 形集合包含线段（line 元素数量充足）
  assert.ok(findAll(svg2, 'line').length >= 10);

  const bos = analyzeExample('bos').game;
  const svg3 = renderBRGraph(makeNode('div'), brGraph2x2(bos), bos);
  const txt3 = textOf(svg3);
  assert.ok(txt3.includes('q*=1/4') && txt3.includes('p*=3/4'));
  assert.ok(findAll(svg3, 'text').some((t) => textOf(t).includes('★')));
});

test('因子图：2 策略轴区间与 3 策略单纯形均可渲染（含锁定标记）', () => {
  const deg = analyzeExample('degenerate').game;
  const vert = deg.candidates.find((c) => c.id === 'R12C12');
  // q 是线段因子 → 概率轴带 [0,1] 端点
  const axisMount = makeNode('div');
  renderFactorPlot(axisMount, vert.q, { lock: { index: 0, value: R(1, 2) } });
  const axisTxt = textOf(axisMount);
  assert.ok(axisTxt.includes('锁定 1/2'));
  assert.ok(axisTxt.includes('0') && axisTxt.includes('1'));

  // 3×3 RPS 全支持因子 → 单纯形多边形 + 三个 1/3 顶点标签
  const A = [
    [R(0), R(-1), R(1)],
    [R(1), R(0), R(-1)],
    [R(-1), R(1), R(0)],
  ];
  const B = A.map((row) => row.map((x) => x.neg()));
  const game3 = analyzeGame(A, B);
  const full = game3.candidates.find((c) => c.id === 'R123C123');
  const terMount = makeNode('div');
  renderTernary(terMount, { labels: ['行1', '行2', '行3'], region: full.p.region });
  const terTxt = textOf(terMount);
  assert.ok(terTxt.includes('(1/3, 1/3, 1/3)'));
  assert.ok(findAll(terMount, 'polygon').length >= 1); // 三角形边框
  assert.ok(findAll(terMount, 'circle').length >= 1); // 均匀混合顶点

  // 锁定等值线
  const terLock = makeNode('div');
  renderTernary(terLock, { labels: ['行1', '行2', '行3'], region: full.p.region, lock: { index: 0, value: R(1, 3) } });
  assert.ok(textOf(terLock).includes('锁定 行1=1/3'));
});

test('所有示例全部候选的因子图渲染不抛异常', () => {
  for (const id of ['pennies', 'bos', 'degenerate']) {
    const game = analyzeExample(id).game;
    for (const c of game.candidates) {
      for (const f of [c.p, c.q]) {
        const mount = makeNode('div');
        assert.doesNotThrow(() => renderFactorPlot(mount, f));
      }
    }
  }
});
