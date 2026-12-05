// 前端渲染冒烟检查：用最小 SVG/DOM 桩在 Node 中执行 web/assets/map.js，
// 验证二维地图与高度尺在典型状态下渲染不抛错、坐标换算可往返。
// 用法：node tools/frontend-smoke.mjs
import vm from 'node:vm';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import assert from 'node:assert/strict';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

function makeEl(tag) {
  return {
    tag, children: [], attrs: {}, style: {}, _text: '', innerHTML: '',
    setAttribute(k, v) { this.attrs[k] = String(v); },
    getAttribute(k) { return this.attrs[k] ?? null; },
    appendChild(c) { this.children.push(c); return c; },
    addEventListener() {}, removeEventListener() {},
    createSVGPoint() { return { x: 0, y: 0, matrixTransform() { return { x: 0, y: 0 }; } }; },
    getScreenCTM() { return { inverse() { return {}; } }; },
    set textContent(v) { this._text = String(v); },
    get textContent() { return this._text; }
  };
}
const documentStub = {
  createElementNS: (_ns, tag) => makeEl(tag),
  createElement: (tag) => makeEl(tag),
  createTextNode: (t) => ({ text: t }),
  getElementById: () => null
};
const sandbox = { console, document: documentStub, setTimeout, clearTimeout };
sandbox.window = sandbox;
vm.createContext(sandbox);
for (const f of ['web/assets/common.js', 'web/assets/map.js']) {
  const code = await readFile(path.join(root, f), 'utf8');
  vm.runInContext(code, sandbox, { filename: f });
}
assert.ok(sandbox.DrillMap && sandbox.DrillAltimeter, 'DrillMap/DrillAltimeter 应导出');

const svg = makeEl('svg');
const map = new sandbox.DrillMap(svg);
assert.equal(svg.children.length, 8, '构造时应创建 8 个图层组');
const cfg = {
  home: { x: 0, y: 0 },
  fence: { x0: -55, y0: -40, x1: -35, y1: 40, top: 60 },
  cruiseAlt: 40, maxAlt: 120
};
map.render({
  config: cfg,
  pose: { x: -56, y: 0, alt: 40 },
  heading: 90,
  trail: [{ x: -90, y: 0 }, { x: -72, y: 0 }, { x: -56, y: 0 }],
  routeToHome: true
});
assert.ok(map.layerGrid.children.length > 20, '网格/标尺/指北针应生成大量节点');
assert.ok(map.layerFence.children.length >= 6, '围栏矩形与标注应生成节点');
assert.ok(map.layerHome.children.length >= 3, '起降点应生成节点');
assert.ok(map.layerDrone.children.length >= 1, '无人机标记组应挂载到地图');
assert.ok(map.layerTrail.children.length >= 1, '轨迹路径应生成节点');
// 等待状态（围栏冲突）也应可渲染。
map.render({ config: cfg, pose: { x: -56, y: 0, alt: 40 }, heading: 0, trail: [], routeToHome: true });

const altSvg = makeEl('svg');
const alt = new sandbox.DrillAltimeter(altSvg);
alt.render({ config: cfg, alt: 40 });
alt.render({ config: cfg, alt: 70 });
assert.ok(alt.g.children.length > 10, '高度尺应生成刻度/标线/标记节点');

map.view = map.computeView(cfg, [{ x: -56, y: 0 }], { x: -56, y: 0 });
const [sx, sy] = map.w2s(0, 0);
const back = map.s2w(sx, sy);
assert.ok(Math.abs(back.x) < 1e-6 && Math.abs(back.y) < 1e-6, '世界/屏幕坐标往返一致');

console.log('FRONTEND_SMOKE_OK mapNodes=' + svg.children.length + ' altNodes=' + altSvg.children.length);
