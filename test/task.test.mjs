// 工作台完整测试：真实驱动 server.mjs 的请求处理函数（内存 req/res，覆盖完整路由/持久化/渲染），
// 并直接检查 src/core.mjs 的校准、掩码与布局数学。仅使用 Node 内置模块与 node:test。

import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, rmSync, readFileSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { Readable } from 'node:stream';

import { createServer } from '../server.mjs';
import { WorkbenchStore } from '../src/store.mjs';
import {
  layoutLabels,
  slotRect,
  solveAffine,
  validateCalibration,
  applyMatrix,
  buildPrintHtml,
  buildCalibrationHtml,
  buildPrintSvg,
} from '../src/core.mjs';

const fixture = JSON.parse(readFileSync(new URL('../fixtures/labels.json', import.meta.url), 'utf8'));
const appHtml = readFileSync(new URL('../public/index.html', import.meta.url), 'utf8');
const appJs = readFileSync(new URL('../public/app.js', import.meta.url), 'utf8');
const stylesCss = readFileSync(new URL('../public/styles.css', import.meta.url), 'utf8');
const coreSrc = readFileSync(new URL('../src/core.mjs', import.meta.url), 'utf8');
const serverSrc = readFileSync(new URL('../server.mjs', import.meta.url), 'utf8');

// ---------- 内存 HTTP 驱动：直接调用真实请求处理函数，无需监听端口 ----------
function fakeRequest(spec) {
  const req = new Readable({ read() {} });
  req.method = spec.method || 'GET';
  req.url = spec.path || '/';
  req.headers = { host: '127.0.0.1:0', ...(spec.headers || {}) };
  if (spec.body !== undefined && spec.body !== null) {
    const buf = Buffer.from(typeof spec.body === 'string' ? spec.body : JSON.stringify(spec.body));
    setImmediate(() => { req.push(buf); req.push(null); });
  } else {
    setImmediate(() => req.push(null));
  }
  return req;
}

function fakeResponse() {
  const chunks = [];
  return {
    statusCode: 200,
    headers: {},
    writeHead(status, headers) {
      this.statusCode = status;
      if (headers) this.headers = { ...this.headers, ...headers };
    },
    end(chunk) {
      if (chunk !== undefined && chunk !== null) chunks.push(Buffer.isBuffer(chunk) ? chunk : Buffer.from(String(chunk)));
      this.body = Buffer.concat(chunks).toString('utf8');
      this.ended = true;
    },
    on() { return this; }, once() { return this; }, emit() { return false; }, destroy() {},
  };
}

function newHarness() {
  const dir = mkdtempSync(join(tmpdir(), 'wb-task-test-'));
  const dataFile = join(dir, 'workbench.json');
  const { server, store, handler } = createServer({ dataFile });
  async function call(spec) {
    const req = fakeRequest(spec);
    const res = fakeResponse();
    await handler(req, res);
    let json = null;
    try { json = JSON.parse(res.body); } catch { /* 非 JSON */ }
    return { status: res.statusCode, headers: res.headers, text: res.body || '', json };
  }
  return {
    dir, dataFile, store, server, handler, call,
    cleanup() { try { server.close(); } catch { /* 未监听 */ } rmSync(dir, { recursive: true, force: true }); },
  };
}

// ============================================================
// 1. core.mjs 固定契约与几何
// ============================================================
describe('core.layoutLabels 固定契约', () => {
  test('fixture 输入：errors 为空、按标签顺序映射到最小空槽 [1,2]、毫米坐标与恒等矩阵', () => {
    const z = layoutLabels(fixture);
    assert.deepEqual(z.errors, []);
    assert.deepEqual(z.placements.map((p) => p.labelId), ['sample-a', 'sample-b']);
    assert.deepEqual(z.placements.map((p) => p.slotIndex), [1, 2]);
    assert.equal(z.placements[0].x, 35);
    assert.equal(z.placements[0].y, 5);
    assert.equal(z.placements[0].width, 25);
    assert.equal(z.placements[0].height, 20);
    assert.deepEqual(z.placements[0].transform, [1, 0, 0, 1, 0, 0]);
    assert.equal(z.placements[1].x, 65);
    assert.equal(z.placements[1].y, 5);
    assert.deepEqual(z.placements[1].transform, [1, 0, 0, 1, 0, 0]);
  });

  test('slotRect 行优先编号与毫米网格', () => {
    const s = fixture.sheet;
    assert.deepEqual([0, 1, 2, 3, 4, 5].map((i) => slotRect(s, i).x), [5, 35, 65, 5, 35, 65]);
    assert.deepEqual([0, 1, 2, 3, 4, 5].map((i) => slotRect(s, i).y), [5, 5, 5, 30, 30, 30]);
  });

  test('显式排槽：掩码槽位、重复槽、越界都进 errors', () => {
    const masked = layoutLabels({ ...fixture, assignments: [{ labelId: 'sample-a', slotIndex: 0 }, { labelId: 'sample-b', slotIndex: 2 }] });
    assert.ok(masked.errors.some((e) => e.code === 'SLOT_MASKED' && e.slotIndex === 0));

    const dup = layoutLabels({ ...fixture, assignments: [{ labelId: 'sample-a', slotIndex: 1 }, { labelId: 'sample-b', slotIndex: 1 }] });
    assert.ok(dup.errors.some((e) => e.code === 'SLOT_DUPLICATE'));

    const range = layoutLabels({ ...fixture, assignments: [{ labelId: 'sample-a', slotIndex: 9 }, { labelId: 'sample-b', slotIndex: 2 }] });
    assert.ok(range.errors.some((e) => e.code === 'SLOT_OUT_OF_RANGE'));

    const parallel = layoutLabels({ ...fixture, assignments: [4, 5] });
    assert.deepEqual(parallel.errors, []);
    assert.deepEqual(parallel.placements.map((p) => p.slotIndex), [4, 5]);

    const mapForm = layoutLabels({ ...fixture, assignments: { 'sample-a': 4, 'sample-b': 5 } });
    assert.deepEqual(mapForm.placements.map((p) => p.slotIndex), [4, 5]);
  });
});

// ============================================================
// 2. 校准数学：非共线、反射、退化、越界
// ============================================================
describe('三点仿射校准', () => {
  test('已知平移+缩放+旋转矩阵可由三对点精确解出并往返', () => {
    const M = [1.1, 0.15, -0.1, 0.95, 3, -2];
    const logical = [[0, 0], [100, 0], [0, 70]];
    const measured = logical.map((p) => applyMatrix(M, p[0], p[1]));
    const r = solveAffine(logical, measured);
    assert.equal(r.ok, true);
    assert.ok(r.determinant > 0);
    for (let i = 0; i < 6; i++) assert.ok(Math.abs(r.matrix[i] - M[i]) < 1e-9, `matrix[${i}] ${r.matrix[i]} != ${M[i]}`);
    for (const p of logical) {
      const q = applyMatrix(r.matrix, p[0], p[1]);
      const want = applyMatrix(M, p[0], p[1]);
      assert.ok(Math.hypot(q[0] - want[0], q[1] - want[1]) < 1e-8);
    }
  });

  test('镜像测量被判定为反射并拒绝', () => {
    const v = validateCalibration({
      sheet: fixture.sheet,
      calibration: { logical: fixture.calibration.logical, measured: [[100, 0], [0, 0], [100, 70]] },
      printable: fixture.printable,
    });
    assert.equal(v.ok, false);
    assert.ok(v.errors.some((e) => e.code === 'CALIBRATION_REFLECTION'));
    assert.deepEqual(v.exceededSlots, []);
  });

  test('逻辑点共线 / 实测点共线均拒绝', () => {
    const logicalCollinear = validateCalibration({
      sheet: fixture.sheet,
      calibration: { logical: [[0, 0], [50, 10], [100, 20]], measured: fixture.calibration.measured },
      printable: fixture.printable,
    });
    assert.equal(logicalCollinear.ok, false);
    assert.ok(logicalCollinear.errors.some((e) => e.code === 'CALIBRATION_LOGICAL_COLLINEAR'));

    const measuredCollinear = validateCalibration({
      sheet: fixture.sheet,
      calibration: { logical: fixture.calibration.logical, measured: [[0, 0], [50, 0], [100, 0]] },
      printable: fixture.printable,
    });
    assert.equal(measuredCollinear.ok, false);
    assert.ok(measuredCollinear.errors.some((e) => e.code === 'CALIBRATION_MEASURED_COLLINEAR'));
  });

  test('缩放把内容框推出可打印区域时拒绝并指出槽位 [2,5]', () => {
    const v = validateCalibration({
      sheet: fixture.sheet,
      calibration: { logical: fixture.calibration.logical, measured: [[0, 0], [120, 0], [0, 84]] },
      printable: fixture.printable,
    });
    assert.equal(v.ok, false);
    assert.ok(v.errors.some((e) => e.code === 'CALIBRATION_OUTSIDE_PRINTABLE'));
    assert.deepEqual([...v.exceededSlots].sort((a, b) => a - b), [2, 5]);
  });

  test('打印 SVG/HTML 以毫米尺寸输出且每个标签只应用一次矩阵', () => {
    const svg = buildPrintSvg({ sheet: fixture.sheet, items: [{ labelId: 'sample-a', text: '样品甲', slotIndex: 1 }], matrix: [1, 0, 0, 1, 0, 0] });
    assert.match(svg, /width="100mm" height="70mm"/);
    assert.match(svg, /viewBox="0 0 100 70"/);
    assert.equal((svg.match(/transform="matrix\(/g) || []).length, 1);
    assert.match(svg, /transform="matrix\(1 0 0 1 0 0\)"/);
    assert.match(svg, /x="35" y="5" width="25" height="20"/);
    assert.match(svg, /样品甲/);

    const html = buildPrintHtml({ sheet: fixture.sheet, items: [{ labelId: 'sample-a', text: '样品甲', slotIndex: 1 }], matrix: [1, 0, 0, 1, 0, 0] });
    assert.match(html, /@page \{ size: 100mm 70mm; margin: 0; \}/);

    const cal = buildCalibrationHtml({ sheet: fixture.sheet, logicalPoints: fixture.calibration.logical });
    assert.equal((cal.match(/class="cal-cross"/g) || []).length, 3);
    assert.match(cal, /width="100mm" height="70mm"/);
  });
});

// ============================================================
// 3. 服务端：播种、校准持久化（失败保留上次有效）、静态与打印 CSS
// ============================================================
describe('server 校准配置与打印 CSS', () => {
  let h;
  before(() => { h = newHarness(); });
  after(() => h.cleanup());

  test('首次启动从 fixtures/labels.json 播种纸张实例、标签与有效恒等校准', async () => {
    const r = await h.call({ method: 'GET', path: '/api/state' });
    assert.equal(r.status, 200);
    assert.equal(r.json.ok, true);
    assert.deepEqual(r.json.state.sheets['sheet-a'].usedSlots, [0, 3]);
    assert.deepEqual(r.json.state.labels && Object.keys(r.json.state.labels).sort(), ['sample-a', 'sample-b']);
    assert.deepEqual(r.json.state.calibrations['sheet-a'].matrix, [1, 0, 0, 1, 0, 0]);
    assert.ok(existsSync(h.dataFile), '状态应持久化到 JSON 文件');
  });

  test('反射校准被 422 拒绝且保留上次有效配置', async () => {
    const bad = await h.call({
      method: 'POST', path: '/api/sheets/sheet-a/calibration',
      body: { logical: fixture.calibration.logical, measured: [[100, 0], [0, 0], [100, 70]] },
    });
    assert.equal(bad.status, 422);
    assert.equal(bad.json.ok, false);
    assert.equal(bad.json.error.code, 'CALIBRATION_REJECTED');
    assert.ok(bad.json.errors.some((e) => e.code === 'CALIBRATION_REFLECTION'));
    const state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.deepEqual(state.calibrations['sheet-a'].matrix, [1, 0, 0, 1, 0, 0]);
  });

  test('越界校准返回超出槽位并仍保留恒等配置；有效平移校准才更新', async () => {
    const outside = await h.call({
      method: 'POST', path: '/api/sheets/sheet-a/calibration',
      body: { logical: fixture.calibration.logical, measured: [[0, 0], [120, 0], [0, 84]] },
    });
    assert.equal(outside.status, 422);
    assert.deepEqual(outside.json.exceededSlots, [2, 5]);
    let state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.deepEqual(state.calibrations['sheet-a'].matrix, [1, 0, 0, 1, 0, 0]);

    const good = await h.call({
      method: 'POST', path: '/api/sheets/sheet-a/calibration',
      body: { logical: fixture.calibration.logical, measured: [[2, 1], [102, 1], [2, 71]] },
    });
    assert.equal(good.status, 200);
    assert.ok(Math.abs(good.json.matrix[4] - 2) < 1e-9 && Math.abs(good.json.matrix[5] - 1) < 1e-9);
    state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.deepEqual(state.calibrations['sheet-a'].matrix.slice(0, 4), [1, 0, 0, 1]);

    // 再次失败：保留的是“上一次有效”的平移矩阵，而不是最初的恒等
    const againBad = await h.call({
      method: 'POST', path: '/api/sheets/sheet-a/calibration',
      body: { logical: fixture.calibration.logical, measured: [[100, 0], [0, 0], [100, 70]] },
    });
    assert.equal(againBad.status, 422);
    state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.deepEqual(state.calibrations['sheet-a'].matrix, [1, 0, 0, 1, 2, 1]);
  });

  test('页面/样式/共享核心/前端脚本均可访问且包含打印尺寸与原生打印接线', async () => {
    const index = await h.call({ method: 'GET', path: '/' });
    assert.equal(index.status, 200);
    assert.match(index.headers['content-type'], /text\/html/);
    for (const needle of ['已经印到这张纸', '/app.js', '/styles.css', 'id="sheet-svg"', 'cal-apply-btn']) {
      assert.ok(index.text.includes(needle), `index.html 应包含 ${needle}`);
    }
    assert.ok(appJs.includes("from '/core.mjs'"), 'app.js 应从 /core.mjs 导入共享逻辑');

    const css = await h.call({ method: 'GET', path: '/styles.css' });
    assert.equal(css.status, 200);
    assert.match(css.text, /@page\s*\{[^}]*size:\s*100mm\s+70mm\s*;\s*margin:\s*0/);
    assert.match(css.text, /@media\s+print/);
    assert.match(css.text, /#print-root\s+\.print-svg\s*\{[^}]*width:\s*100mm[^}]*height:\s*70mm/);

    const core = await h.call({ method: 'GET', path: '/core.mjs' });
    assert.equal(core.status, 200);
    assert.match(core.headers['content-type'], /javascript/);
    assert.ok(core.text.includes('export function layoutLabels'));
    assert.ok(core.text.includes('export function buildPrintSvg'));

    const app = await h.call({ method: 'GET', path: '/app.js' });
    assert.equal(app.status, 200);
    assert.ok(app.text.includes('window.print'));
    assert.ok(app.text.includes('/confirm'));
    assert.ok(app.text.includes('/api/reprints'));
    assert.ok(app.text.includes('data-reprint'));
    assert.ok(app.text.includes("getData('application/x-label-id')"));
  });

  test('app.js 的 afterprint 只提示确认，绝不自动调用 confirm', () => {
    const m = appJs.match(/addEventListener\('afterprint'[\s\S]*?\}\);/);
    assert.ok(m, '应有 afterprint 监听');
    assert.ok(!m[0].includes('confirmPrinted'), '取消/关闭打印对话框不能自动确认');
    assert.ok(!m[0].includes('/confirm'), 'afterprint 不能直接发确认请求');
  });

  test('打印页路由输出真实毫米 CSS、槽位尺寸与当前校准矩阵（每标签一次 transform）', async () => {
    const batch = await h.call({ method: 'POST', path: '/api/batches', body: { sheetId: 'sheet-a' } });
    const batchId = batch.json.batch.id;
    const layout = await h.call({
      method: 'PUT', path: `/api/batches/${batchId}/layout`,
      body: { assignments: [{ labelId: 'sample-a', slotIndex: 1 }, { labelId: 'sample-b', slotIndex: 2 }] },
    });
    assert.equal(layout.status, 200);

    const doc = await h.call({ method: 'GET', path: `/print/${batchId}` });
    assert.equal(doc.status, 200);
    assert.match(doc.text, /@page \{ size: 100mm 70mm; margin: 0; \}/);
    assert.match(doc.text, /width="100mm" height="70mm"/);
    assert.match(doc.text, /viewBox="0 0 100 70"/);
    assert.match(doc.text, /x="35" y="5" width="25" height="20"/);
    assert.match(doc.text, /x="65" y="5" width="25" height="20"/);
    assert.ok(doc.text.includes('样品甲') && doc.text.includes('样品乙'));
    assert.ok(doc.text.includes('data-label-id="sample-a"'));
    assert.equal((doc.text.match(/transform="matrix\(/g) || []).length, 2, '两个标签各应用一次矩阵');
    assert.match(doc.text, /transform="matrix\(1 0 0 1 2 1\)"/, '预览/打印必须使用已保存的非恒等校准');

    const calPage = await h.call({ method: 'GET', path: '/calibration-print?sheetId=sheet-a' });
    assert.equal(calPage.status, 200);
    assert.equal((calPage.text.match(/class="cal-cross"/g) || []).length, 3);
    assert.match(calPage.text, /size: 100mm 70mm/);

    // 仅查看打印页不会产生任何打印记录（浏览器取消语义的服务端保证）
    const state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.equal(state.records.length, 0);
  });

  test('未知 API 与路径穿越不泄露服务端源码', async () => {
    const nf = await h.call({ method: 'GET', path: '/api/does-not-exist' });
    assert.equal(nf.status, 404);
    assert.equal(nf.json.error.code, 'NOT_FOUND');
    const trav = await h.call({ method: 'GET', path: '/../server.mjs' });
    assert.equal(trav.status, 404);
    assert.ok(!trav.text.includes('LABEL_WORKBENCH_LISTENING'));
    assert.ok(serverSrc.includes('createRequestHandler')); // 源码本身存在且已被测试覆盖
  });
});

// ============================================================
// 4. 掩码、纸张隔离、排版改槽、确认幂等、重印谱系
// ============================================================
describe('业务链路：掩码 / 纸张隔离 / 重印谱系 / 确认重试', () => {
  let h;
  before(() => { h = newHarness(); });
  after(() => h.cleanup());

  test('同模板新建纸张拥有独立 usedSlots，撕格标记互不影响', async () => {
    const created = await h.call({ method: 'POST', path: '/api/sheets', body: { templateId: 'sheet-a' } });
    assert.equal(created.status, 201);
    const sheetB = created.json.sheet;
    assert.notEqual(sheetB.id, 'sheet-a');
    assert.equal(sheetB.templateId, 'sheet-a');
    assert.deepEqual(sheetB.usedSlots, []);

    const markB0 = await h.call({ method: 'POST', path: `/api/sheets/${sheetB.id}/slots/0/mark`, body: { used: true } });
    assert.deepEqual(markB0.json.sheet.usedSlots, [0]);
    const markB5 = await h.call({ method: 'POST', path: `/api/sheets/${sheetB.id}/slots/5/mark`, body: { used: true } });
    assert.deepEqual(markB5.json.sheet.usedSlots, [0, 5]);

    const markBad = await h.call({ method: 'POST', path: `/api/sheets/${sheetB.id}/slots/9/mark`, body: { used: true } });
    assert.equal(markBad.status, 400);
    assert.equal(markBad.json.error.code, 'SLOT_OUT_OF_RANGE');

    const state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.deepEqual(state.sheets['sheet-a'].usedSlots, [0, 3], '原纸 usedSlots 不受新纸标记影响');
    assert.deepEqual(state.sheets[sheetB.id].usedSlots, [0, 5]);
    h.sheetBId = sheetB.id;
  });

  test('掩码槽位拒绝排版；重复槽拒绝且失败不留痕', async () => {
    const batch = await h.call({ method: 'POST', path: '/api/batches', body: { sheetId: h.sheetBId } });
    assert.equal(batch.status, 201);
    h.batchBId = batch.json.batch.id;

    const masked = await h.call({
      method: 'PUT', path: `/api/batches/${h.batchBId}/layout`,
      body: { assignments: [{ labelId: 'sample-a', slotIndex: 0 }] },
    });
    assert.equal(masked.status, 422);
    assert.equal(masked.json.error.code, 'SLOT_MASKED');

    const ok1 = await h.call({
      method: 'PUT', path: `/api/batches/${h.batchBId}/layout`,
      body: { assignments: [{ labelId: 'sample-a', slotIndex: 1 }] },
    });
    assert.equal(ok1.status, 200);
    assert.equal(ok1.json.items[0].slotIndex, 1);

    const dup = await h.call({
      method: 'PUT', path: `/api/batches/${h.batchBId}/layout`,
      body: { assignments: [{ labelId: 'sample-a', slotIndex: 1 }, { labelId: 'sample-b', slotIndex: 1 }] },
    });
    assert.equal(dup.status, 422);
    assert.equal(dup.json.error.code, 'SLOT_DUPLICATE');

    const state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.equal(state.batches[h.batchBId].assignments.length, 1, '失败的排版保存不得改动现有排版');
    assert.equal(state.batches[h.batchBId].assignments[0].labelId, 'sample-a');

    // 正常保存完整排版：sheetB 草稿占用槽 1、2（供后续跨纸重印验证占用避让）
    const full = await h.call({
      method: 'PUT', path: `/api/batches/${h.batchBId}/layout`,
      body: { assignments: [{ labelId: 'sample-a', slotIndex: 1 }, { labelId: 'sample-b', slotIndex: 2 }] },
    });
    assert.equal(full.status, 200);
    assert.deepEqual(full.json.items.map((i) => [i.labelId, i.slotIndex]).sort(), [['sample-a', 1], ['sample-b', 2]]);
  });

  test('sheet-a 主批次：未打印实例可换槽位且 printInstanceId 稳定', async () => {
    const batch = await h.call({ method: 'POST', path: '/api/batches', body: { sheetId: 'sheet-a' } });
    h.batchAId = batch.json.batch.id;
    const laid = await h.call({
      method: 'PUT', path: `/api/batches/${h.batchAId}/layout`,
      body: { assignments: [{ labelId: 'sample-a', slotIndex: 1 }, { labelId: 'sample-b', slotIndex: 2 }] },
    });
    assert.equal(laid.status, 200);
    h.piA = laid.json.batch.assignments.find((a) => a.labelId === 'sample-a').instanceId;
    h.piB = laid.json.batch.assignments.find((a) => a.labelId === 'sample-b').instanceId;
    assert.ok(h.piA && h.piB);

    const moved = await h.call({
      method: 'PUT', path: `/api/batches/${h.batchAId}/layout`,
      body: { assignments: [{ labelId: 'sample-a', slotIndex: 4 }, { labelId: 'sample-b', slotIndex: 2 }] },
    });
    assert.equal(moved.status, 200);
    const state1 = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.equal(state1.instances[h.piA].slotIndex, 4);
    assert.equal(state1.batches[h.batchAId].assignments.find((a) => a.labelId === 'sample-a').instanceId, h.piA, '换槽不得新建实例');

    await h.call({
      method: 'PUT', path: `/api/batches/${h.batchAId}/layout`,
      body: { assignments: [{ labelId: 'sample-a', slotIndex: 1 }, { labelId: 'sample-b', slotIndex: 2 }] },
    });
  });

  test('显式确认才完成：写记录、消耗槽位；重复确认幂等不重复消耗', async () => {
    const confirm1 = await h.call({ method: 'POST', path: `/api/batches/${h.batchAId}/confirm`, body: {} });
    assert.equal(confirm1.status, 200);
    assert.equal(confirm1.json.alreadyConfirmed, false);
    assert.equal(confirm1.json.records.length, 2);
    assert.deepEqual(confirm1.json.sheet.usedSlots, [0, 1, 2, 3]);

    // 模拟确认请求重发（浏览器/网络重试）
    const confirm2 = await h.call({ method: 'POST', path: `/api/batches/${h.batchAId}/confirm`, body: {} });
    assert.equal(confirm2.status, 200);
    assert.equal(confirm2.json.alreadyConfirmed, true);

    const state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.equal(state.records.length, 2);
    assert.deepEqual(state.sheets['sheet-a'].usedSlots, [0, 1, 2, 3]);
    assert.equal(state.instances[h.piA].status, 'printed');
    assert.equal(state.instances[h.piB].status, 'printed');
    // 打印记录保留稳定 labelId
    assert.deepEqual(state.records.map((r) => r.labelId).sort(), ['sample-a', 'sample-b']);
  });

  test('重印关联原 labelId/原实例：新建实例与新空槽，不动原纸 usedSlots；并发确认不重复消耗', async () => {
    const reprint = await h.call({
      method: 'POST', path: '/api/reprints',
      body: { originPrintInstanceId: h.piA },
    });
    assert.equal(reprint.status, 201);
    const rp = reprint.json;
    h.batchRId = rp.batch.id;
    h.piR = rp.instance.id;
    assert.equal(rp.instance.labelId, 'sample-a', '重印仍是同一样品 labelId');
    assert.equal(rp.instance.lineage.reprintOf, h.piA);
    assert.equal(rp.instance.lineage.originPrintInstanceId, h.piA);
    assert.equal(rp.instance.lineage.generation, 1);
    assert.equal(rp.batch.kind, 'reprint');
    assert.equal(rp.batch.originPrintInstanceId, h.piA);
    assert.equal(rp.instance.slotIndex, 4, 'used [0,1,2,3] 后最小新空槽为 4');

    let state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.deepEqual(state.sheets['sheet-a'].usedSlots, [0, 1, 2, 3], '发起重印不得提前/悄悄清改原纸 usedSlots');
    assert.equal(state.instances[h.piA].slotIndex, 1, '原实例槽位与内容不变');
    assert.equal(state.instances[h.piA].status, 'printed');

    // 未确认实例不能作为重印源头；不存在的实例 404
    const reprintPending = await h.call({ method: 'POST', path: '/api/reprints', body: { originPrintInstanceId: h.piR } });
    assert.equal(reprintPending.status, 409);
    assert.equal(reprintPending.json.error.code, 'ORIGIN_NOT_PRINTED');
    const reprintMissing = await h.call({ method: 'POST', path: '/api/reprints', body: { originPrintInstanceId: 'pi-nope' } });
    assert.equal(reprintMissing.status, 404);

    // 并发重发同一确认（两个请求同时在途）
    const [c1, c2] = await Promise.all([
      h.call({ method: 'POST', path: `/api/batches/${h.batchRId}/confirm`, body: {} }),
      h.call({ method: 'POST', path: `/api/batches/${h.batchRId}/confirm`, body: {} }),
    ]);
    assert.equal(c1.status, 200);
    assert.equal(c2.status, 200);
    const firstCount = [c1.json.alreadyConfirmed, c2.json.alreadyConfirmed].filter((v) => v === false).length;
    assert.equal(firstCount, 1, '并发中只有一次真正完成');

    state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.equal(state.records.length, 3);
    assert.deepEqual(state.sheets['sheet-a'].usedSlots, [0, 1, 2, 3, 4], '新槽只消耗一次');
    const newRecord = state.records.find((r) => r.printInstanceId === h.piR);
    assert.ok(newRecord);
    assert.equal(newRecord.labelId, 'sample-a');
    assert.equal(newRecord.lineage.reprintOf, h.piA);
  });

  test('跨纸张重印走新纸空槽（避开该纸未确认占用），纸张隔离与谱系聚合正确', async () => {
    const reprintB = await h.call({
      method: 'POST', path: '/api/reprints',
      body: { originPrintInstanceId: h.piB, sheetId: h.sheetBId },
    });
    assert.equal(reprintB.status, 201);
    const rp2 = reprintB.json;
    // sheetB used [0,5]，且批次 batchB 的未确认实例占 1、2 → 自动新槽为 3
    assert.equal(rp2.instance.slotIndex, 3);
    assert.equal(rp2.instance.sheetId, h.sheetBId);
    h.batchR2Id = rp2.batch.id;

    const confirm = await h.call({ method: 'POST', path: `/api/batches/${h.batchR2Id}/confirm`, body: {} });
    assert.equal(confirm.status, 200);

    const state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.deepEqual(state.sheets[h.sheetBId].usedSlots, [0, 3, 5]);
    assert.deepEqual(state.sheets['sheet-a'].usedSlots, [0, 1, 2, 3, 4], '另一张纸的确认不影响 sheet-a');
    assert.equal(Object.keys(state.labels).length, 2, '重印不新增样品内容标签');

    const histA = await h.call({ method: 'GET', path: '/api/labels/sample-a/history' });
    // 谱系聚合包含该 labelId 的全部实例（含 sheetB 上未确认的排版）；已打印谱系为 piA → piR
    const printedA = histA.json.history.instances.filter((i) => i.status === 'printed');
    assert.equal(printedA.length, 2);
    assert.deepEqual(printedA.map((i) => i.id).sort(), [h.piA, h.piR].sort());
    const histB = await h.call({ method: 'GET', path: '/api/labels/sample-b/history' });
    assert.ok(histB.json.history.instances.some((i) => i.id === h.piB && i.status === 'printed'));
    assert.ok(histB.json.history.instances.some((i) => i.id === rp2.instance.id && i.status === 'printed'));

    // 已确认批次不能原地改排版
    const lockA = await h.call({ method: 'PUT', path: `/api/batches/${h.batchAId}/layout`, body: { assignments: [] } });
    assert.equal(lockA.status, 409);
    assert.equal(lockA.json.error.code, 'BATCH_CONFIRMED_LOCKED');
    const lockR = await h.call({ method: 'PUT', path: `/api/batches/${h.batchRId}/layout`, body: { assignments: [] } });
    assert.equal(lockR.status, 409);

    // 打印预览/校准页访问不产生记录（取消对话框≠成功的服务端保证）
    await h.call({ method: 'GET', path: `/print/${h.batchAId}` });
    await h.call({ method: 'GET', path: `/calibration-print?sheetId=${h.sheetBId}` });
    const afterViews = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.equal(afterViews.records.length, 4);
  });

  test('clientConfirmId 重放返回同一结果且只消耗一次；不同令牌对已确认批次仍幂等', async () => {
    const batch = await h.call({ method: 'POST', path: '/api/batches', body: { sheetId: 'sheet-a' } });
    const batchCId = batch.json.batch.id;
    await h.call({
      method: 'PUT', path: `/api/batches/${batchCId}/layout`,
      body: { assignments: [{ labelId: 'sample-b', slotIndex: 5 }] },
    });
    const body = { clientConfirmId: 'fixed-confirm-token-001' };
    const c1 = await h.call({ method: 'POST', path: `/api/batches/${batchCId}/confirm`, body });
    assert.equal(c1.status, 200);
    assert.equal(c1.json.alreadyConfirmed, false);
    const c2 = await h.call({ method: 'POST', path: `/api/batches/${batchCId}/confirm`, body });
    assert.equal(c2.status, 200);
    assert.equal(c2.json.tokenReplay, true);
    const c3 = await h.call({ method: 'POST', path: `/api/batches/${batchCId}/confirm`, body: { clientConfirmId: 'another-token' } });
    assert.equal(c3.status, 200);
    assert.equal(c3.json.alreadyConfirmed, true);

    const state = (await h.call({ method: 'GET', path: '/api/state' })).json.state;
    assert.equal(state.records.filter((r) => r.batchId === batchCId).length, 1);
    assert.deepEqual(state.sheets['sheet-a'].usedSlots, [0, 1, 2, 3, 4, 5]);
  });

  test('状态落盘后可“刷新/重启”恢复：未确认草稿与全部谱系仍在，普通草稿可复用继续', async () => {
    // 用同一数据文件新建 store，模拟服务重启 / 浏览器刷新后服务端仍保有排版。
    const reopened = new WorkbenchStore({ dataFile: h.dataFile });
    assert.deepEqual(reopened.state.sheets['sheet-a'].usedSlots, [0, 1, 2, 3, 4, 5]);
    assert.equal(reopened.state.records.length, 5);
    assert.ok(reopened.state.instances[h.piR]?.lineage.reprintOf === h.piA);

    // sheetB 上的 batchB 始终是未确认普通草稿（前面只改过排版、未确认）
    const reuse = reopened.createBatch(h.sheetBId);
    assert.equal(reuse.reused, true);
    assert.equal(reuse.batch.id, h.batchBId, '刷新后继续同一份未确认排版，而不是新建批次');
    assert.deepEqual(reuse.batch.assignments.map((a) => [a.labelId, a.slotIndex]).sort(), [['sample-a', 1], ['sample-b', 2]]);
  });
});

// ============================================================
// 5. 源码级契约守卫：taskcheck 与人工审阅关心的文件齐备
// ============================================================
describe('交付文件与源码守卫', () => {
  test('taskcheck 要求的四个文件与依赖边界存在且无第三方 import', () => {
    assert.ok(appHtml.includes('<script type="module" src="/app.js">'));
    assert.ok(coreSrc.includes('export function layoutLabels'));
    assert.ok(serverSrc.includes('createRequestHandler'));
    // 只允许 Node 内置模块 / 相对路径导入
    const imports = [...serverSrc.matchAll(/from '([^']+)'/g)].map((m) => m[1])
      .concat([...coreSrc.matchAll(/from '([^']+)'/g)].map((m) => m[1]));
    for (const spec of imports) {
      assert.ok(spec.startsWith('node:') || spec.startsWith('./') || spec.startsWith('../'), `非法依赖: ${spec}`);
    }
    const appImports = [...appJs.matchAll(/from '([^']+)'/g)].map((m) => m[1]);
    assert.deepEqual(appImports, ['/core.mjs']);
    assert.ok(!/require\(['"]barcode|jspdf|qrcode|print-js/i.test(serverSrc + appJs + coreSrc), '不得引入条码/打印服务依赖');
  });
});
