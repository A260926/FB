// test/task.test.mjs
// 针织说明校对原型的完整测试：
// 嵌套 repeat、多尺码隔离、yo/dec2 平衡、少/过消费、连续短行回转、
// sl 身份保留、来源路径、HTTP 版本历史回看与版本绑定。
import { test, after } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, rmSync, readdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { EventEmitter } from 'node:events';
import { execFileSync } from 'node:child_process';

import { simulatePattern, formatPath, resolvePath } from '../src/core.mjs';
import { createRequestHandler } from '../server.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(HERE, '..');
const fixture = JSON.parse(readFileSync(path.join(REPO, 'fixtures', 'knitting.json'), 'utf8'));

/* ---------------- 测试用 HTTP mock（直接驱动真实路由处理器，无需监听端口） ---------------- */

function mockCall(handler, method, urlPath, payload) {
  return new Promise((resolve, reject) => {
    const req = new EventEmitter();
    req.method = method;
    req.url = urlPath;
    req.headers = payload === undefined ? {} : { 'content-type': 'application/json' };
    req.destroy = () => {};

    const chunks = [];
    let ended = false;
    let statusCode = 200;
    const headers = {};
    const res = {
      get headersSent() { return ended; },
      writeHead(code, h = {}) { statusCode = code; Object.assign(headers, h); },
      setHeader(k, v) { headers[k] = v; },
      write(chunk) { if (chunk) chunks.push(Buffer.isBuffer(chunk) ? chunk : Buffer.from(String(chunk))); },
      end(chunk) {
        if (chunk !== undefined) this.write(chunk);
        ended = true;
        resolve({ status: statusCode, headers, body: Buffer.concat(chunks).toString('utf8') });
      },
    };

    Promise.resolve(handler(req, res)).catch(reject);

    if (payload !== undefined) {
      const body = Buffer.from(JSON.stringify(payload));
      req.emit('data', body);
      req.emit('end');
    } else {
      req.emit('end');
    }
  });
}

function jsonCall(handler, method, urlPath, payload) {
  return mockCall(handler, method, urlPath, payload).then((r) => {
    let json = null;
    try { json = JSON.parse(r.body); } catch { /* 非 JSON */ }
    return { ...r, json };
  });
}

const STORE_FILE = path.join(HERE, `.tmp-http-store-${process.pid}.json`);
after(() => {
  rmSync(STORE_FILE, { force: true });
  // 清掉写盘时可能残留的临时文件。
  for (const name of readdirSync(HERE)) {
    if (name.startsWith('.tmp-http-store-') || name.startsWith('.store-')) {
      rmSync(path.join(HERE, name), { force: true });
    }
  }
});

function newHttpApp() {
  return createRequestHandler({ storeFile: STORE_FILE });
}

/* ---------------- 1. 公开 fixture 与固定消费者契约 ---------------- */

test('fixture 可读且固定消费者契约成立（S=4/M=6，r2 M 含 yo）', () => {
  assert.equal(fixture.pattern.castOn.S, 4);
  assert.equal(fixture.pattern.castOn.M, 6);
  assert.equal(fixture.pattern.rows.length, 2);
  assert.ok(fixture.pattern.rows[1].ops[0].cases.S.some((o) => o.type === 'dec2'));
  assert.ok(fixture.pattern.rows[1].ops[0].cases.M[0].ops.some((o) => o.type === 'yo'));

  const s = simulatePattern(fixture.pattern, 'S');
  assert.deepEqual(s.errors, []);
  assert.equal(s.rows[0].inputCount, 4);
  assert.equal(s.rows[0].outputCount, 4);
  assert.equal(s.rows[1].outputCount, 4);
  assert.equal(s.rows[1].unworkedCount, 0);

  const m = simulatePattern(fixture.pattern, 'M');
  assert.deepEqual(m.errors, []);
  assert.equal(m.rows[1].outputCount, 6);
  assert.equal(m.rows[1].unworkedCount, 0);
});

test('taskcheck 的固定消费者 contract-consumer.mjs 与 fixture-check.mjs 均通过', () => {
  const consumerOut = execFileSync('node', [path.join(REPO, 'contract-consumer.mjs')], { cwd: REPO, encoding: 'utf8' });
  assert.match(consumerOut, /case_93ebf091_CONSUMER_OK/);
  const fixtureOut = execFileSync('node', [path.join(REPO, 'fixture-check.mjs')], { cwd: REPO, encoding: 'utf8' });
  assert.match(fixtureOut, /case_93ebf091_INPUT_FIXTURE_OK/);
});

/* ---------------- 2. 嵌套 repeat + 来源路径 ---------------- */

test('嵌套 repeat 按正整数展开且每个出现保留源码路径与迭代链', () => {
  const pattern = {
    castOn: { A: 8 },
    rows: [{
      id: 'nested-row',
      ops: [{
        type: 'size',
        cases: {
          A: [{
            type: 'repeat', count: 2,
            ops: [{
              type: 'repeat', count: 2,
              ops: [{ type: 'k' }, { type: 'p' }],
            }],
          }],
        },
      }],
    }],
  };
  const r = simulatePattern(pattern, 'A');
  assert.deepEqual(r.errors, [], r.errors.map((e) => e.message).join('\n'));
  const row = r.rows[0];
  assert.equal(row.operations.length, 8);
  assert.deepEqual(row.operations.map((o) => o.type), ['k', 'p', 'k', 'p', 'k', 'p', 'k', 'p']);

  const kPath = 'rows[0].ops[0].cases.A[0].ops[0].ops[0]';
  const pPath = 'rows[0].ops[0].cases.A[0].ops[0].ops[1]';
  assert.equal(row.operations[0].operationPath, kPath);
  assert.equal(row.operations[1].operationPath, pPath);
  assert.equal(formatPath(row.operations[0].path), kPath);

  // 路径可解析回真实源码节点，且节点类型正确 —— 没有用字符串替换丢掉位置。
  assert.equal(resolvePath(pattern, row.operations[0].path).type, 'k');
  assert.equal(resolvePath(pattern, row.operations[1].path).type, 'p');

  // 第 5 个出现（seq=4）是外层第 2 次、内层第 1 次的 k。
  const fifth = row.operations[4];
  assert.equal(fifth.type, 'k');
  assert.equal(fifth.iterations.length, 2);
  assert.equal(fifth.iterations[0].iteration, 2); // 外层 repeat
  assert.equal(fifth.iterations[0].count, 2);
  assert.equal(fifth.iterations[1].iteration, 1); // 内层 repeat
  assert.equal(fifth.iterations[1].operationPath, 'rows[0].ops[0].cases.A[0].ops[0]');

  // 8 个起始针各消费一次，无重复消费。
  const consumed = row.operations.flatMap((o) => o.consumes);
  assert.equal(consumed.length, 8);
  assert.equal(new Set(consumed).size, 8);
  assert.equal(row.outputCount, 8);
  assert.equal(row.unworkedCount, 0);
});

test('repeat count 非正整数 / 缺少 ops 产生带路径的错误并保留先前步骤', () => {
  const badCount = simulatePattern({
    castOn: { A: 2 },
    rows: [{ id: 'rc', ops: [{ type: 'repeat', count: 0, ops: [{ type: 'k' }] }] }],
  }, 'A');
  assert.equal(badCount.errors.length, 1);
  assert.equal(badCount.errors[0].code, 'INVALID_REPEAT_COUNT');
  assert.equal(badCount.errors[0].rowId, 'rc');
  assert.equal(badCount.errors[0].operationPath, 'rows[0].ops[0].count');

  const badOps = simulatePattern({
    castOn: { A: 2 },
    rows: [{ id: 'ro', ops: [{ type: 'repeat', count: 2 }] }],
  }, 'A');
  assert.equal(badOps.errors[0].code, 'INVALID_REPEAT_OPS');
  assert.equal(badOps.errors[0].operationPath, 'rows[0].ops[0].ops');
});

/* ---------------- 3. 多尺码切换互不继承 ---------------- */

test('多尺码从各自 castOn 初始状态解释，切换不继承活针身份', () => {
  const pattern = {
    castOn: { S: 4, M: 6 },
    rows: [{
      id: 'r1',
      ops: [{
        type: 'size',
        cases: {
          S: [{ type: 'repeat', count: 2, ops: [{ type: 'k' }, { type: 'p' }] }],
          M: [{ type: 'repeat', count: 3, ops: [{ type: 'k' }, { type: 'p' }] }],
        },
      }],
    }],
  };
  const s = simulatePattern(pattern, 'S');
  const m = simulatePattern(pattern, 'M');
  const sAgain = simulatePattern(pattern, 'S');

  assert.deepEqual(s.errors, []);
  assert.deepEqual(m.errors, []);
  assert.equal(s.rows[0].inputCount, 4);
  assert.equal(m.rows[0].inputCount, 6);
  assert.deepEqual(s.rows[0].frozen, ['cast-0', 'cast-1', 'cast-2', 'cast-3']);
  assert.deepEqual(m.rows[0].frozen, ['cast-0', 'cast-1', 'cast-2', 'cast-3', 'cast-4', 'cast-5']);
  // 每次调用身份计数器重置：两个结果都从 st-1 开始，但针数与来源互不影响。
  assert.equal(s.rows[0].operations[0].produces[0].id, 'st-1');
  assert.equal(m.rows[0].operations[0].produces[0].id, 'st-1');
  assert.equal(s.line.length, 4);
  assert.equal(m.line.length, 6);
  assert.deepEqual(sAgain.errors, []);
  assert.equal(sAgain.line.length, 4);

  // 请求不存在的尺码返回 UNKNOWN_SIZE 错误而非借用其他尺码。
  const x = simulatePattern(pattern, 'L');
  assert.equal(x.errors.length, 1);
  assert.equal(x.errors[0].code, 'UNKNOWN_SIZE');
  assert.equal(x.rows.length, 0);
});

test('size 节点缺少请求尺码的 cases 时定位到 cases', () => {
  const r = simulatePattern({
    castOn: { S: 2 },
    rows: [{ id: 'sz', ops: [{ type: 'size', cases: { M: [{ type: 'k' }] } }] }],
  }, 'S');
  assert.equal(r.errors.length, 1);
  assert.equal(r.errors[0].code, 'SIZE_CASE_MISSING');
  assert.equal(r.errors[0].rowId, 'sz');
  assert.equal(r.errors[0].operationPath, 'rows[0].ops[0].cases');
});

/* ---------------- 4. yo / dec2 守恒与来源 ---------------- */

test('yo/dec2 平衡：dec2 合并两针、yo 增补一针，身份来源完整', () => {
  const r = simulatePattern({
    castOn: { B: 3 },
    rows: [{ id: 'bal', ops: [{ type: 'dec2' }, { type: 'yo' }, { type: 'k' }] }],
  }, 'B');
  assert.deepEqual(r.errors, [], r.errors.map((e) => e.message).join('\n'));
  const row = r.rows[0];
  assert.equal(row.inputCount, 3);
  assert.equal(row.outputCount, 3); // -1(dec2) +1(yo)
  assert.equal(row.unworkedCount, 0);
  assert.equal(row.dec2Count, 1);
  assert.equal(row.yoCount, 1);

  const dec = row.operations[0].produces[0];
  assert.equal(dec.kind, 'dec2');
  assert.deepEqual(dec.sources, ['cast-0', 'cast-1']);
  assert.deepEqual(r.stitches[dec.id].sources, ['cast-0', 'cast-1']);

  const yo = row.operations[1].produces[0];
  assert.equal(yo.kind, 'yo');
  assert.deepEqual(yo.sources, []);

  assert.equal(row.operations[2].consumes[0], 'cast-2');
  assert.deepEqual(r.line, ['st-1', 'st-2', 'st-3']);
});

test('连续 dec2 净减针与 yo 净增针的计数正确', () => {
  const decOnly = simulatePattern({
    castOn: { B: 4 },
    rows: [{ id: 'd', ops: [{ type: 'dec2' }, { type: 'dec2' }] }],
  }, 'B');
  assert.deepEqual(decOnly.errors, []);
  assert.equal(decOnly.rows[0].outputCount, 2);
  assert.deepEqual(decOnly.line, ['st-1', 'st-2']);

  // yo 不消费冻结针；其后的 k 仍消费行首冻结身份，不能吃到本行新针。
  const yoThenK = simulatePattern({
    castOn: { B: 1 },
    rows: [{ id: 'y', ops: [{ type: 'yo' }, { type: 'k' }] }],
  }, 'B');
  assert.deepEqual(yoThenK.errors, []);
  assert.equal(yoThenK.rows[0].outputCount, 2);
  assert.deepEqual(yoThenK.rows[0].operations[1].consumes, ['cast-0']);
  assert.deepEqual(yoThenK.line, ['st-1', 'st-2']);
});

/* ---------------- 5. 少消费 / 过消费 / 同针两次 ---------------- */

test('少消费：普通行未耗尽冻结序列，报 UNDERCONSUMED 并保留已成功步骤', () => {
  const r = simulatePattern({
    castOn: { A: 4 },
    rows: [{ id: 'under-row', ops: [{ type: 'k' }, { type: 'k' }] }],
  }, 'A');
  assert.equal(r.rows.length, 1);
  assert.equal(r.errors.length, 1);
  const err = r.errors[0];
  assert.equal(err.code, 'UNDERCONSUMED');
  assert.equal(err.rowId, 'under-row');
  assert.equal(err.rowIndex, 0);
  assert.equal(err.operationPath, 'rows[0].ops');
  assert.equal(err.remainingCount, 2);
  assert.deepEqual(err.remainingIds, ['cast-2', 'cast-3']);

  const row = r.rows[0];
  assert.equal(row.status, 'error');
  assert.equal(row.unworkedCount, 2);
  assert.equal(row.operations.length, 2);
  assert.ok(row.operations.every((o) => o.ok));
  // 最后一个成功步骤的快照仍能看到未消费区间。
  const lastSnap = row.operations[1].needle;
  assert.deepEqual(lastSnap.line.map((c) => c.id), ['st-1', 'st-2', 'cast-2', 'cast-3']);
  assert.deepEqual(lastSnap.frozenOrder.slice(lastSnap.frozenPointer), ['cast-2', 'cast-3']);
});

test('过消费：非法操作定位到具体 op，失败操作不生效且停在上一成功步骤', () => {
  const r = simulatePattern({
    castOn: { A: 2 },
    rows: [{ id: 'over-row', ops: [{ type: 'k' }, { type: 'k' }, { type: 'k' }] }],
  }, 'A');
  assert.equal(r.errors.length, 1);
  const err = r.errors[0];
  assert.equal(err.code, 'OVERCONSUMED');
  assert.equal(err.rowId, 'over-row');
  assert.equal(err.operationPath, 'rows[0].ops[2]');
  assert.equal(err.required, 1);
  assert.equal(err.available, 0);

  const row = r.rows[0];
  assert.equal(row.operations.length, 3);
  assert.equal(row.operations[0].ok, true);
  assert.equal(row.operations[1].ok, true);
  assert.equal(row.operations[2].ok, false);
  assert.equal(row.operations[2].error.code, 'OVERCONSUMED');
  // 失败的第三 k 没有改动针列：快照停在两次成功 k 之后。
  assert.deepEqual(row.operations[2].needle.line.map((c) => c.id), ['st-1', 'st-2']);
  assert.equal(row.outputCount, 2);
});

test('dec2 一次要 2 针但只剩 1 针时原子失败', () => {
  const r = simulatePattern({
    castOn: { A: 3 },
    rows: [{ id: 'dec-over', ops: [{ type: 'k' }, { type: 'k' }, { type: 'dec2' }] }],
  }, 'A');
  assert.equal(r.errors.length, 1);
  assert.equal(r.errors[0].code, 'OVERCONSUMED');
  assert.equal(r.errors[0].required, 2);
  assert.equal(r.errors[0].available, 1);
  assert.equal(r.errors[0].operationPath, 'rows[0].ops[2]');
  // 前两个 k 成功保留；dec2 原子失败、未产出。
  const row = r.rows[0];
  assert.equal(row.operations.length, 3);
  assert.deepEqual(row.operations[0].produces.map((p) => p.id), ['st-1']);
  assert.deepEqual(row.operations[1].produces.map((p) => p.id), ['st-2']);
  assert.equal(row.operations[2].ok, false);
  assert.equal(row.operations[2].produces.length, 0);
  assert.deepEqual(row.operations[2].needle.line.map((c) => c.id), ['st-1', 'st-2', 'cast-2']);
});

/* ---------------- 6. 连续短行回转与保留区重新纳入 ---------------- */

test('连续短行 turn：反向穿过刚形成针段，随后完整行重新纳入保留区', () => {
  const pattern = {
    castOn: { T: 6 },
    rows: [
      { id: 'a', ops: [{ type: 'k' }, { type: 'k' }, { type: 'turn' }] },
      { id: 'b', ops: [{ type: 'k' }, { type: 'k' }, { type: 'turn' }] },
      { id: 'c', ops: [{ type: 'k' }, { type: 'k' }, { type: 'dec2' }, { type: 'dec2' }] },
    ],
  };
  const r = simulatePattern(pattern, 'T');
  assert.deepEqual(r.errors, [], r.errors.map((e) => `${e.code}:${e.message}`).join('\n'));
  const [ra, rb, rc] = r.rows;

  assert.equal(ra.direction, 1);
  assert.equal(rb.direction, -1);
  assert.equal(rc.direction, 1);
  assert.equal(ra.turn, true);
  assert.equal(rb.turn, true);
  assert.equal(rc.turn, false);

  // 第一短行：从左缘处理 2 针后回转，4 个旧针保留在另一侧。
  assert.equal(ra.inputCount, 6);
  assert.equal(ra.outputCount, 6);
  assert.equal(ra.unworkedCount, 4);
  assert.deepEqual(ra.lineAfter, ['st-1', 'st-2', 'cast-2', 'cast-3', 'cast-4', 'cast-5']);

  // 第二短行冻结的是“刚形成针段”的反向身份序列，而不是整幅重置成计数。
  assert.deepEqual(rb.frozen, ['st-2', 'st-1']);
  assert.deepEqual(rb.reserved, ['cast-2', 'cast-3', 'cast-4', 'cast-5']);
  assert.equal(rb.unworkedCount, 4); // 整幅口径：本行只消费 2 个起始身份

  // 第二个 turn 后锚点回到最左，完整行冻结整幅，先前保留区重新纳入。
  assert.deepEqual(rc.frozen, ['st-4', 'st-3', 'cast-2', 'cast-3', 'cast-4', 'cast-5']);
  assert.equal(rc.unworkedCount, 0);
  const decSteps = rc.operations.filter((o) => o.type === 'dec2');
  assert.deepEqual(decSteps[0].produces[0].sources, ['cast-2', 'cast-3']);
  assert.deepEqual(decSteps[1].produces[0].sources, ['cast-4', 'cast-5']);
  assert.equal(rc.outputCount, 4);
  assert.deepEqual(r.line, ['st-5', 'st-6', 'st-7', 'st-8']);

  // 保留区的针身份在 r 的来源表里仍然存在且未被凭空替换。
  for (const id of ['cast-2', 'cast-3', 'cast-4', 'cast-5']) {
    assert.equal(r.stitches[id].kind, 'castOn');
  }
});

test('短行只消费冻结段首部即 turn：边界移动后旧保留区被纳入、新保留区留在另一侧', () => {
  const pattern = {
    castOn: { T: 6 },
    rows: [
      { id: 'a', ops: [{ type: 'k' }, { type: 'k' }, { type: 'turn' }] },
      { id: 'b', ops: [{ type: 'k' }, { type: 'turn' }] },
      { id: 'c', ops: [{ type: 'dec2' }, { type: 'k' }, { type: 'k' }, { type: 'k' }] },
    ],
  };
  const r = simulatePattern(pattern, 'T');
  assert.deepEqual(r.errors, [], r.errors.map((e) => e.message).join('\n'));
  const [ra, rb, rc] = r.rows;

  assert.deepEqual(rb.frozen, ['st-2', 'st-1']);
  assert.equal(rb.unworkedCount, 5); // 只消费 st-2
  assert.deepEqual(rb.lineAfter, ['st-1', 'st-3', 'cast-2', 'cast-3', 'cast-4', 'cast-5']);

  // 第三行冻结从新边界 st-3 向右到边缘：纳入旧保留 cast-2..5，st-1 成为另一侧保留。
  assert.deepEqual(rc.frozen, ['st-3', 'cast-2', 'cast-3', 'cast-4', 'cast-5']);
  assert.deepEqual(rc.reserved, ['st-1']);
  assert.equal(rc.unworkedCount, 1);
  assert.equal(rc.outputCount, 5); // 一个 dec2 净减 1
  assert.deepEqual(r.line, ['st-1', 'st-4', 'st-5', 'st-6', 'st-7']);
});

test('turn 只能是最外层最后一条：非末尾与嵌套 turn 都报错并定位', () => {
  const notLast = simulatePattern({
    castOn: { A: 3 },
    rows: [{ id: 'tn', ops: [{ type: 'k' }, { type: 'turn' }, { type: 'k' }] }],
  }, 'A');
  assert.equal(notLast.errors[0].code, 'TURN_NOT_LAST');
  assert.equal(notLast.errors[0].operationPath, 'rows[0].ops[1]');
  // 第一个 k 的成功步骤保留。
  assert.equal(notLast.rows[0].operations.length, 1);
  assert.equal(notLast.rows[0].operations[0].type, 'k');

  const nested = simulatePattern({
    castOn: { A: 2 },
    rows: [{ id: 'tnd', ops: [{ type: 'repeat', count: 1, ops: [{ type: 'turn' }] }] }],
  }, 'A');
  assert.equal(nested.errors[0].code, 'TURN_NOT_LAST');
  assert.equal(nested.errors[0].operationPath, 'rows[0].ops[0].ops[0]');

  // 合法的单行 turn 不报错且记录回转步骤。
  const bare = simulatePattern({
    castOn: { A: 2 },
    rows: [{ id: 'ok-turn', ops: [{ type: 'turn' }] }],
  }, 'A');
  assert.deepEqual(bare.errors, []);
  assert.equal(bare.rows[0].turn, true);
  assert.equal(bare.rows[0].operations[0].type, 'turn');
  assert.equal(bare.rows[0].directionAfter, -1);
});

/* ---------------- 7. sl 稳定身份 ---------------- */

test('sl 消费一针并原样保留身份，且同一针不会在一行内被消费两次', () => {
  const r = simulatePattern({
    castOn: { S: 3 },
    rows: [{ id: 'sl-row', ops: [{ type: 'sl' }, { type: 'k' }, { type: 'k' }] }],
  }, 'S');
  assert.deepEqual(r.errors, []);
  const row = r.rows[0];
  const slStep = row.operations[0];
  assert.deepEqual(slStep.consumes, ['cast-0']);
  assert.equal(slStep.produces[0].id, 'cast-0');
  assert.equal(slStep.produces[0].preserved, true);
  assert.equal(r.stitches['cast-0'].kind, 'castOn'); // 没有生成新身份
  assert.equal(r.line[0], 'cast-0');
  assert.deepEqual(r.line.slice(1), ['st-1', 'st-2']);

  const allConsumed = row.operations.flatMap((o) => o.consumes);
  assert.equal(allConsumed.length, 3);
  assert.equal(new Set(allConsumed).size, 3);
});

test('repeat 中的 sl 逐个保留不同 castOn 身份', () => {
  const r = simulatePattern({
    castOn: { S: 2 },
    rows: [{ id: 'sl-rep', ops: [{ type: 'repeat', count: 2, ops: [{ type: 'sl' }] }] }],
  }, 'S');
  assert.deepEqual(r.errors, []);
  assert.deepEqual(r.line, ['cast-0', 'cast-1']);
  assert.equal(r.rows[0].operations[0].produces[0].id, 'cast-0');
  assert.equal(r.rows[0].operations[1].produces[0].id, 'cast-1');
});

/* ---------------- 8. 来源位置（错误穿过 size/repeat 仍可定位） ---------------- */

test('深层错误的 rowId + operationPath + 迭代链完整', () => {
  const r = simulatePattern({
    castOn: { A: 1 },
    rows: [{
      id: 'deep-src',
      ops: [{
        type: 'size',
        cases: {
          A: [{
            type: 'repeat', count: 2,
            ops: [{ type: 'k' }, { type: 'p' }],
          }],
        },
      }],
    }],
  }, 'A');
  assert.equal(r.errors.length, 1);
  const err = r.errors[0];
  assert.equal(err.code, 'OVERCONSUMED');
  assert.equal(err.rowId, 'deep-src');
  assert.equal(err.operationPath, 'rows[0].ops[0].cases.A[0].ops[1]');
  assert.deepEqual(err.path, ['rows', 0, 'ops', 0, 'cases', 'A', 0, 'ops', 1]);
  assert.equal(err.path[4], 'cases');
  assert.equal(err.path[5], 'A');
  assert.equal(err.iterations.length, 1);
  assert.equal(err.iterations[0].iteration, 1);
  assert.equal(err.iterations[0].count, 2);
  // 失败步骤带 ok:false，前一成功 k 步骤保留。
  assert.equal(r.rows[0].operations[0].ok, true);
  assert.equal(r.rows[0].operations[1].ok, false);
});

test('未知操作类型与畸形行给出路径错误', () => {
  const u = simulatePattern({ castOn: { A: 1 }, rows: [{ id: 'u', ops: [{ type: 'knit' }] }] }, 'A');
  assert.equal(u.errors[0].code, 'UNKNOWN_OP');
  assert.equal(u.errors[0].operationPath, 'rows[0].ops[0]');

  const noOps = simulatePattern({ castOn: { A: 1 }, rows: [{ id: 'noops' }] }, 'A');
  assert.equal(noOps.errors[0].code, 'ROW_OPS_MISSING');
  assert.equal(noOps.errors[0].rowId, 'noops');
});

/* ---------------- 9. HTTP 服务：静态页 + 版本保存/历史回看/版本绑定 ---------------- */

test('HTTP 静态页面与 API 健康检查可经处理器访问', async () => {
  const app = newHttpApp();
  const health = await jsonCall(app.handler, 'GET', '/api/health');
  assert.equal(health.status, 200);
  assert.equal(health.json.ok, true);

  const index = await mockCall(app.handler, 'GET', '/');
  assert.equal(index.status, 200);
  assert.match(index.headers['content-type'], /text\/html/);
  assert.match(index.body, /id="patternEditor"/);
  assert.match(index.body, /手工针织说明校对原型/);

  const js = await mockCall(app.handler, 'GET', '/app.js');
  assert.equal(js.status, 200);
  assert.match(js.headers['content-type'], /javascript/);
  assert.match(js.body, /runLiveSimulate/);

  const css = await mockCall(app.handler, 'GET', '/styles.css');
  assert.equal(css.status, 200);
  assert.match(css.headers['content-type'], /text\/css/);

  const fx = await jsonCall(app.handler, 'GET', '/api/fixture');
  assert.equal(fx.status, 200);
  assert.equal(fx.json.pattern.castOn.S, 4);

  // 路径穿越被拦在 public 目录之外。
  const trav = await mockCall(app.handler, 'GET', '/%2e%2e%2f%2e%2e%2fserver.mjs');
  assert.ok([403, 404].includes(trav.status), `traversal status=${trav.status}`);
});

test('HTTP 无状态试算返回 core 结果', async () => {
  const app = newHttpApp();
  const resp = await jsonCall(app.handler, 'POST', '/api/simulate', { pattern: fixture.pattern, size: 'S' });
  assert.equal(resp.status, 200);
  assert.deepEqual(resp.json.result.errors, []);
  assert.equal(resp.json.result.rows[0].inputCount, 4);

  const bad = await jsonCall(app.handler, 'POST', '/api/simulate', { pattern: { castOn: { A: 1 }, rows: [] }, size: 'A' });
  assert.equal(bad.status, 200);
  assert.deepEqual(bad.json.result.rows, []);

  const invalid = await jsonCall(app.handler, 'POST', '/api/simulate', { pattern: { rows: [] }, size: 'A' });
  assert.equal(invalid.status, 400);
  assert.equal(invalid.json.error.code, 'INVALID_PATTERN');
});

test('HTTP 保存版本并固化试算结果，历史回看读取该版本自己的错误位置', async () => {
  const app = newHttpApp();

  // v1：少消费版本（3 针只织 2 针），错误路径 rows[0].ops。
  const v1Pattern = { castOn: { S: 3 }, rows: [{ id: 'r1', ops: [{ type: 'k' }, { type: 'k' }] }] };
  const save1 = await jsonCall(app.handler, 'POST', '/api/versions', { pattern: v1Pattern, label: 'v1-少消费' });
  assert.equal(save1.status, 201);
  const v1Id = save1.json.version.id;
  assert.ok(v1Id);
  assert.equal(save1.json.detail.simulations.S.result.errors[0].code, 'UNDERCONSUMED');
  assert.equal(save1.json.detail.simulations.S.result.errors[0].operationPath, 'rows[0].ops');

  // 编辑后的新说明（模拟撤销/修改）：变成过消费，错误位置在 rows[0].ops[2]。
  const v2Draft = { castOn: { S: 2 }, rows: [{ id: 'r1', ops: [{ type: 'k' }, { type: 'k' }, { type: 'k' }] }] };
  const live = await jsonCall(app.handler, 'POST', '/api/simulate', { pattern: v2Draft, size: 'S' });
  assert.equal(live.json.result.errors[0].code, 'OVERCONSUMED');
  assert.equal(live.json.result.errors[0].operationPath, 'rows[0].ops[2]');

  // 无状态试算不得改写已保存版本：回看 v1 仍是旧错误位置。
  const get1 = await jsonCall(app.handler, 'GET', `/api/versions/${v1Id}`);
  assert.equal(get1.status, 200);
  const storedV1Err = get1.json.version.simulations.S.result.errors[0];
  assert.equal(storedV1Err.code, 'UNDERCONSUMED');
  assert.equal(storedV1Err.operationPath, 'rows[0].ops');
  assert.deepEqual(get1.json.version.pattern, v1Pattern);

  // 保存编辑后的版本 v2。
  const save2 = await jsonCall(app.handler, 'POST', '/api/versions', { pattern: v2Draft, label: 'v2-过消费' });
  assert.equal(save2.status, 201);
  const v2Id = save2.json.version.id;
  assert.equal(save2.json.detail.simulations.S.result.errors[0].operationPath, 'rows[0].ops[2]');

  // 历史列表含两个版本及各自错误计数。
  const list = await jsonCall(app.handler, 'GET', '/api/versions');
  assert.equal(list.status, 200);
  assert.equal(list.json.versions.length, 2);
  const byId = Object.fromEntries(list.json.versions.map((v) => [v.id, v]));
  assert.equal(byId[v1Id].errorCounts.S, 1);
  assert.equal(byId[v2Id].errorCounts.S, 1);
  assert.equal(byId[v1Id].label, 'v1-少消费');

  // 对 v1 绑定重算：结果仍来自 v1 全文，不会拿 v2 的错误位置指新操作。
  const rebind = await jsonCall(app.handler, 'POST', `/api/versions/${v1Id}/simulate`, { size: 'S' });
  assert.equal(rebind.status, 200);
  assert.equal(rebind.json.result.errors[0].operationPath, 'rows[0].ops');

  // 对干净的 fixture 版本保存后，回看其固化结果与固定消费者一致。
  const saveFx = await jsonCall(app.handler, 'POST', '/api/versions', { pattern: fixture.pattern, label: 'fixture' });
  const fxId = saveFx.json.version.id;
  assert.deepEqual(saveFx.json.detail.simulations.S.result.errors, []);
  assert.equal(saveFx.json.detail.simulations.S.result.rows[1].outputCount, 4);
  assert.equal(saveFx.json.detail.simulations.M.result.rows[1].outputCount, 6);
  const getFx = await jsonCall(app.handler, 'GET', `/api/versions/${fxId}`);
  assert.deepEqual(getFx.json.version.simulations.M.result.errors, []);

  // 404 与尺码错误。
  const missing = await jsonCall(app.handler, 'GET', '/api/versions/nope');
  assert.equal(missing.status, 404);
  const badSize = await jsonCall(app.handler, 'POST', `/api/versions/${fxId}/simulate`, { size: 'L' });
  assert.equal(badSize.status, 400);
  assert.equal(badSize.json.error.code, 'INVALID_SIZE');
});

test('HTTP 存储文件落盘且可被新处理器实例回看（历史持久化）', async () => {
  const app1 = newHttpApp();
  const save = await jsonCall(app1.handler, 'POST', '/api/versions', {
    pattern: { castOn: { A: 2 }, rows: [{ id: 'p', ops: [{ type: 'k' }, { type: 'k' }] }] },
    label: 'persist-me',
  });
  const id = save.json.version.id;

  const app2 = createRequestHandler({ storeFile: STORE_FILE });
  const got = await jsonCall(app2.handler, 'GET', `/api/versions/${id}`);
  assert.equal(got.status, 200);
  assert.equal(got.json.version.label, 'persist-me');
  assert.deepEqual(got.json.version.simulations.A.result.errors, []);
});
