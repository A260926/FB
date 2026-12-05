// 无头浏览器冒烟测试（不启服务器、不联网）：
// 用 Chrome headless + SwiftShader 打开 tests/browser-smoke/smoke.html，
// 真实创建 WebGL 与 2D Canvas，走一遍载入夹具、展开、拖拽锚点、翻片、
// 接缝差异更新、保存/重开的完整流程，并检查画布确实画出了像素。
//
// 用法：node tools/browser-smoke.mjs
import { spawn } from 'node:child_process';
import { readFile, writeFile, mkdir, rm } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const dir = path.join(root, 'tests', 'browser-smoke');
await mkdir(dir, { recursive: true });

// file:// 下 fetch 本地 JSON 会被浏览器拦截，冒烟夹具以 ES 模块形式提供。
const fixture = await readFile(path.join(root, 'fixtures', 'workbench.json'), 'utf8');
await writeFile(path.join(dir, 'fixture-data.js'), 'export default ' + fixture + ';\n');

const html = `<!doctype html><html lang="zh-CN"><meta charset="utf-8">
<title>smoke</title>
<canvas id="gl" width="640" height="480"></canvas>
<canvas id="canvas2d" width="640" height="480"></canvas>
<pre id="out">running</pre>
<script type="module" src="smoke.js"></script>`;
await writeFile(path.join(dir, 'smoke.html'), html);

const smokeJs = `
import fixture from './fixture-data.js';
import { buildMesh } from '../../src/mesh.js';
import { flattenIntrinsic, applyAnchorPose, reflectAcrossAnchorLine, edgeLengthReport } from '../../src/flatten.js';
import { makeSeamFromPaths, seamGap2D } from '../../src/panel.js';
import { createWorkspace, initializeAnchorTargets, serializeWorkspace, loadWorkspace, displayedSide } from '../../src/state.js';
import { View3D } from '../../src/ui/view3d.js';
import { View2D } from '../../src/ui/view2d.js';

const log = [];
function check(name, cond, extra) {
  log.push((cond ? 'PASS' : 'FAIL') + ' ' + name + (extra ? ' :: ' + extra : ''));
}
try {
  const mesh = buildMesh(fixture.mesh.vertices, fixture.mesh.triangles);
  const intrinsics = new Map();
  for (const p of fixture.panels) intrinsics.set(p.id, flattenIntrinsic(mesh, p.triangles, p.anchors));
  const seams = fixture.seams.map((s) => makeSeamFromPaths(mesh, s.panelA, s.panelB, s.pathA, s.pathB));

  // ---- 三维 WebGL 视图 ----
  let glOk = true;
  let view3d;
  try {
    view3d = new View3D(document.getElementById('gl'));
    const colors = new Map(fixture.panels.map((p) => [p.id, p.colorFront]));
    const panelOfTri = new Map(fixture.panels.map((p) => [p.id, p.triangles]));
    view3d.setMesh(mesh.vertices, mesh.triangles, panelOfTri, colors);
    view3d.setOverlays(mesh.vertices, fixture.seams.flatMap((s) => [s.pathA, s.pathB]), fixture.panels.flatMap((p) => p.anchors));
    const flipTris = intrinsics.get('S').triReport.filter((r) => r.flip || r.conflict).map((r) => r.triIndex);
    view3d.setHighlightTriangles(flipTris);
    view3d.render();
  } catch (e) { glOk = false; log.push('FAIL WebGL 初始化: ' + e.message); }
  check('WebGL 三维视图初始化并渲染', glOk);

  // ---- 状态与逐片展开（模拟 app 控制器流程）----
  const state = initializeAnchorTargets(createWorkspace(fixture), intrinsics, { gap: 60 });
  const posed = new Map();
  function recompute(ids) {
    for (const id of ids) {
      const ps = state.panels.find((p) => p.id === id);
      const pose = applyAnchorPose(intrinsics.get(id), ps.anchorTargets[0], ps.anchorTargets[1]);
      const positions = ps.turnedOver ? reflectAcrossAnchorLine(pose.positions, ps.anchorTargets[0], ps.anchorTargets[1]) : pose.positions;
      posed.set(id, { positions, edges: edgeLengthReport(mesh, fixture.panels.find((p) => p.id === id).triangles, positions), pose });
    }
  }
  recompute(state.panels.map((p) => p.id));

  const seam = seams[0];
  const gap0 = seamGap2D(seam, posed.get('A').positions, posed.get('B').positions, 18).max;

  // 只移动 B 的锚点：A 的坐标必须逐点不变
  const beforeA = new Map([...posed.get('A').positions].map(([k, v]) => [k, v.slice()]));
  const psB = state.panels.find((p) => p.id === 'B');
  psB.anchorTargets[1] = [psB.anchorTargets[1][0] + 30, psB.anchorTargets[1][1] + 25];
  recompute(['B']);
  let aUntouched = true;
  for (const [k, v] of beforeA) {
    const w = posed.get('A').positions.get(k);
    if (Math.abs(v[0] - w[0]) > 1e-12 || Math.abs(v[1] - w[1]) > 1e-12) aUntouched = false;
  }
  check('调整 B 锚点时 A 的展开逐点不变（独立性）', aUntouched);
  const gap1 = seamGap2D(seam, posed.get('A').positions, posed.get('B').positions, 18).max;
  check('接缝差异随 B 的移动而更新', Math.abs(gap1 - gap0) > 1e-9, gap0.toFixed(3) + ' -> ' + gap1.toFixed(3));

  // 翻片：镜像 + 正反面标记
  const beforeArea = (() => { const t = fixture.panels.find((p) => p.id === 'B').triangles[0]; const tri = mesh.triangles[t];
    const p = posed.get('B').positions; return { t, v: [p.get(tri[0]).slice(), p.get(tri[1]).slice(), p.get(tri[2]).slice()] }; })();
  psB.turnedOver = true;
  recompute(['B']);
  check('翻片后材料标记切到反面', displayedSide(psB) === 'back');
  const pAfter = posed.get('B').positions;
  const tri = mesh.triangles[beforeArea.t];
  const cross = (q) => (q[1][0] - q[0][0]) * (q[2][1] - q[0][1]) - (q[1][1] - q[0][1]) * (q[2][0] - q[0][0]);
  const signFlip = Math.sign(cross(beforeArea.v)) === -Math.sign(cross([pAfter.get(tri[0]), pAfter.get(tri[1]), pAfter.get(tri[2])]));
  check('翻片镜像使带符号面积变号（未取绝对值）', signFlip);

  // ---- 二维 Canvas 视图 ----
  const view2d = new View2D(document.getElementById('canvas2d'), () => {});
  const panels2d = state.panels.map((ps) => {
    const fp = fixture.panels.find((p) => p.id === ps.id);
    return { id: ps.id, name: ps.name, visible: true, positions: posed.get(ps.id).positions,
      triIndices: fp.triangles, meshTriangles: mesh.triangles, triReport: intrinsics.get(ps.id).triReport,
      colors: { front: fp.colorFront, back: fp.colorBack }, turnedOver: ps.turnedOver, anchors: ps.anchorVertices };
  });
  view2d.setPanels(panels2d);
  view2d.setSeamLayer((() => { const r = seamGap2D(seam, posed.get('A').positions, posed.get('B').positions, 18);
    return { gaps: r.gaps, pathA2: r.gaps.map((g) => g.point2A), pathB2: r.gaps.map((g) => g.point2B) }; })());
  view2d.render();
  const ctx2 = document.getElementById('canvas2d').getContext('2d');
  const img = ctx2.getImageData(0, 0, 640, 480).data;
  let painted = 0;
  for (let i = 0; i < img.length; i += 4) {
    if (img[i] !== 251 || img[i + 1] !== 252 || img[i + 2] !== 254) painted++;
  }
  check('二维画布实际绘制了几何像素', painted > 500, '非背景像素=' + painted);

  // 翻转片在二维视图中有红色警告像素
  view2d.setActive('S');
  view2d.render();
  const img2 = ctx2.getImageData(0, 0, 640, 480).data;
  let redWarn = 0;
  for (let i = 0; i < img2.length; i += 4) {
    if (img2[i] > 180 && img2[i + 1] < 110 && img2[i + 2] < 90) redWarn++;
  }
  check('翻转三角形在二维视图显式红色标记', redWarn > 20, '红色像素=' + redWarn);

  // ---- 保存 / 重开：接边关系按顶点 id 重建 ----
  const text = serializeWorkspace(state);
  const reopened = loadWorkspace(fixture, text);
  const posed2 = new Map();
  for (const ps2 of reopened.panels) {
    const pose = applyAnchorPose(intrinsics.get(ps2.id), ps2.anchorTargets[0], ps2.anchorTargets[1]);
    const positions = ps2.turnedOver ? reflectAcrossAnchorLine(pose.positions, ps2.anchorTargets[0], ps2.anchorTargets[1]) : pose.positions;
    posed2.set(ps2.id, positions);
  }
  const gapReopened = seamGap2D(seam, posed2.get('A'), posed2.get('B'), 18);
  const gapNow = seamGap2D(seam, posed.get('A').positions, posed.get('B').positions, 18);
  check('保存重开后接缝偏差完全一致', Math.abs(gapReopened.max - gapNow.max) < 1e-12 &&
    gapReopened.gaps.every((g, i) => Math.abs(g.gap - gapNow.gaps[i].gap) < 1e-12));
  check('重开后翻片标记保持', reopened.panels.find((p) => p.id === 'B').turnedOver === true);
  check('重开后锚点身份仍为顶点 id', JSON.stringify(reopened.panels.find((p) => p.id === 'A').anchorVertices) === JSON.stringify(fixture.panels[0].anchors));
} catch (e) {
  log.push('FAIL 异常: ' + (e && e.stack ? e.stack : e));
}
const failed = log.filter((l) => l.startsWith('FAIL')).length;
log.push(failed === 0 ? 'ALL_SMOKE_PASS' : ('SMOKE_FAILED count=' + failed));
document.getElementById('out').textContent = log.join('\\n');
document.title = failed === 0 ? 'SMOKE_PASS' : 'SMOKE_FAIL';
`;
await writeFile(path.join(dir, 'smoke.js'), smokeJs);

const chrome = '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const args = [
  '--headless=new',
  '--no-sandbox',
  '--disable-gpu',
  '--use-angle=swiftshader',
  '--enable-unsafe-swiftshader',
  '--allow-file-access-from-files',
  // 独立 profile，避免触碰用户 Chrome 目录；放在仓库内可写位置。
  '--user-data-dir=' + path.join(root, '.chrome-profile'),
  '--disable-crash-reporter',
  '--disable-breakpad',
  '--no-first-run',
  '--no-default-browser-check',
  '--virtual-time-budget=8000',
  '--dump-dom',
  'file://' + path.join(dir, 'smoke.html'),
];
let out = '';
let err = '';
let code = 1;
try {
  const proc = spawn(chrome, args);
  proc.stdout.on('data', (d) => (out += d));
  proc.stderr.on('data', (d) => (err += d));
  code = await new Promise((resolve) => proc.on('close', resolve));
} finally {
  await rm(path.join(dir, 'fixture-data.js'), { force: true });
  await rm(path.join(root, '.chrome-profile'), { recursive: true, force: true });
}

const match = out.match(/<pre id="out">([\s\S]*?)<\/pre>/);
if (!match) {
  console.error('未取到冒烟测试输出（Chrome 退出码 ' + code + '）。');
  console.error('若在受限沙箱中运行，Chrome 可能被禁止创建 profile socket；请在普通终端执行: node tools/browser-smoke.mjs');
  console.error(err.split('\n').slice(0, 8).join('\n'));
  process.exit(1);
}
const result = match[1].replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&amp;/g, '&');
console.log(result);
process.exit(result.includes('ALL_SMOKE_PASS') ? 0 : 1);
