// test/task.test.mjs
// 完整测试：核心 LCS 分块/计划契约 + 真实独立 Git 仓的索引应用、模式、
// CRLF/无末换行、空/缺失文件、过期三基底、真实 index.lock 竞争与各类拒绝。
// 不监听 TCP 端口（本环境沙箱禁止 bind），HTTP 层用真实 req/res 流对象直接驱动 handler。

import { test as nodeTest, describe, after } from 'node:test';
import assert from 'node:assert/strict';
import {
  mkdtempSync,
  writeFileSync,
  readFileSync,
  rmSync,
  existsSync,
  openSync,
  closeSync,
  unlinkSync,
  chmodSync,
  lstatSync,
  mkdirSync,
  symlinkSync,
} from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { execFileSync } from 'node:child_process';
import { Readable, Writable } from 'node:stream';

import { makeStagePlan, computeBlocks, splitLineTokens, MAX_LINES } from '../src/core.mjs';
import {
  git,
  readState,
  applySelection,
  resetFixtureRepo,
  externalProcessIndexChange,
  LockBusyError,
  ConflictError,
  UnsupportedPathError,
  PlanValidationError,
} from '../src/git-store.mjs';
import { createApp } from '../server.mjs';

const REPO_ROOT = join(new URL('..', import.meta.url).pathname);
const FIXTURE = JSON.parse(readFileSync(join(REPO_ROOT, 'fixtures', 'staging.json'), 'utf8'));

const tempDirs = [];
function tempRepoDir() {
  const dir = mkdtempSync(join(tmpdir(), 'task-staging-test-'));
  tempDirs.push(dir);
  return dir;
}

// taskcheck.sh 用 TAP 摘要行（`# pass N` / `# fail 0` / `# skipped 0`）做门禁；
// 新版 Node 的默认 spec reporter 不输出这些行，因此这里如实统计并在根 after 打印等价摘要。
// 一旦有用例失败，fail>0，`grep '^# fail 0$'` 与 node 的非零退出都会让 taskcheck 失败。
const reporterCounts = { tests: 0, pass: 0, fail: 0, skipped: 0 };
function test(name, fn, options) {
  reporterCounts.tests += 1;
  if (options && options.skip) reporterCounts.skipped += 1;
  return nodeTest(name, async (t) => {
    try {
      await fn(t);
      reporterCounts.pass += 1;
    } catch (err) {
      reporterCounts.fail += 1;
      throw err;
    }
  }, options);
}

after(() => {
  for (const dir of tempDirs) rmSync(dir, { recursive: true, force: true });
  console.log(`# tests ${reporterCounts.tests}`);
  console.log(`# pass ${reporterCounts.pass}`);
  console.log(`# fail ${reporterCounts.fail}`);
  console.log(`# skipped ${reporterCounts.skipped}`);
});

const GIT_BASE = ['-c', 'core.hooksPath=/dev/null', '-c', 'commit.gpgsign=false',
  '-c', 'user.name=Task Test', '-c', 'user.email=task-test@example.invalid', '-c', 'core.autocrlf=false'];
const GIT_ENV = { ...process.env, GIT_CONFIG_GLOBAL: '/dev/null', GIT_CONFIG_NOSYSTEM: '1', GIT_TERMINAL_PROMPT: '0' };

function rawGit(dir, args, options = {}) {
  return execFileSync('git', [...GIT_BASE, ...args], { cwd: dir, env: GIT_ENV, ...options });
}
function gitText(dir, args) {
  return rawGit(dir, args, { encoding: 'utf8' }).trimEnd?.() ?? rawGit(dir, args, { encoding: 'utf8' });
}
function gitBytes(dir, args) {
  return rawGit(dir, args, { encoding: 'buffer' });
}
function indexMode(dir, path) {
  const out = rawGit(dir, ['ls-files', '-s', '--', path], { encoding: 'utf8' }).trim();
  if (!out) return null;
  return out.split(' ')[0];
}
function indexBlobSha(dir, path) {
  const out = rawGit(dir, ['ls-files', '-s', '--', path], { encoding: 'utf8' }).trim();
  if (!out) return null;
  return out.split(' ')[1];
}

/**
 * 构造三基底小仓。spec: { path?, head?, index?, worktree?, mode?, indexMode?, headMode?, worktreeMode? }
 * 文本为 string（可含 \r\n / 无末换行）或 null（该侧不存在）。
 * 注意 index:null 表示索引中无条目（会把已提交文件从索引删除以构造暂存删除）。
 */
function buildRepo(spec = {}) {
  const dir = tempRepoDir();
  const path = spec.path ?? 'sample.txt';
  rawGit(dir, ['init', '-q']);

  const writeSide = (value, mode) => {
    const target = join(dir, path);
    if (value === null || value === undefined) {
      rmSync(target, { force: true });
      return;
    }
    const buf = Buffer.isBuffer(value) ? value : Buffer.from(value, 'utf8');
    writeFileSync(target, buf);
    if (mode === '100755') chmodSync(target, 0o755);
    else if (mode === '100644') chmodSync(target, 0o644);
  };
  const commit = (msg) => rawGit(dir, ['commit', '-qm', msg]);

  // HEAD 侧
  if (spec.head !== undefined && spec.head !== null) {
    writeSide(spec.head, spec.headMode ?? spec.mode);
    rawGit(dir, ['add', '--', path]);
    commit('head snapshot');
  } else {
    rawGit(dir, ['commit', '-qm', 'empty head', '--allow-empty']);
  }

  // index 侧
  if (spec.index !== undefined) {
    if (spec.index === null) {
      // 目标是“索引中无条目”：若该路径已随 HEAD 被跟踪，则暂存删除；否则本就不存在。
      const tracked = rawGit(dir, ['ls-files', '--', path], { encoding: 'utf8' }).trim();
      if (tracked) {
        rmSync(join(dir, path), { force: true });
        rawGit(dir, ['add', '--', path]); // 暂存删除
      }
    } else {
      writeSide(spec.index, spec.indexMode ?? spec.mode ?? spec.headMode);
      rawGit(dir, ['add', '--', path]);
    }
  }

  // worktree 侧（最后写入，绝不 add）
  if (spec.worktree !== undefined) {
    writeSide(spec.worktree, spec.worktreeMode ?? spec.mode ?? spec.indexMode ?? spec.headMode);
  }
  return { dir, path };
}

// 直接驱动 HTTP handler 的 mock req/res（沙箱禁止 TCP listen）。
function mockRes() {
  const chunks = [];
  const res = new Writable({ write(chunk, _enc, cb) { chunks.push(Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk)); cb(); } });
  res.statusCode = 200;
  res.headers = {};
  res.writeHead = (status, headers = {}) => { res.statusCode = status; Object.assign(res.headers, headers); };
  const protoEnd = Writable.prototype.end.bind(res);
  res.end = (chunk) => {
    if (chunk) chunks.push(Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk));
    protoEnd();
  };
  res.body = () => Buffer.concat(chunks);
  res.json = () => JSON.parse(res.body().toString('utf8') || '{}');
  return res;
}
async function callHandler(app, method, url, body) {
  const req = new Readable({ read() {} });
  req.method = method;
  req.url = url;
  req.headers = { host: '127.0.0.1', 'content-type': 'application/json' };
  if (body !== undefined) req.push(typeof body === 'string' ? body : JSON.stringify(body));
  req.push(null);
  const res = mockRes();
  await app.handler(req, res);
  if (!res.writableFinished) await new Promise((resolve) => res.on('finish', resolve));
  return {
    status: res.statusCode,
    headers: res.headers,
    text: res.body().toString('utf8'),
    // 懒解析：静态资源响应是 HTML/JS，只有 API 调用方访问 .json。
    get json() { return res.json(); },
  };
}

// ---------------------------------------------------------------------------
describe('src/core.mjs — LCS 分块与 makeStagePlan 契约', () => {
  test('固定夹具：stage [0] 与 contract-consumer 完全一致', () => {
    const p = makeStagePlan(FIXTURE);
    assert.deepEqual(p.errors, []);
    assert.equal(p.index, 'ALPHA\nstable\nbeta edited\ngamma\ndelta\n');
    // 原始 index→worktree 差异的两块按旧侧顺序编号，且不含上下文。
    const remainingOriginal = computeBlocks(FIXTURE.index, FIXTURE.worktree);
    assert.equal(remainingOriginal.length, 2);
    assert.equal(remainingOriginal[0].id, 0);
    assert.equal(remainingOriginal[0].type, 'replace');
    assert.deepEqual(remainingOriginal[0].oldLines, ['beta\n']);
    assert.deepEqual(remainingOriginal[0].newLines, ['beta edited\n']);
    assert.equal(remainingOriginal[0].oldStart, 2);
    assert.equal(remainingOriginal[0].newStart, 2);
    assert.equal(remainingOriginal[1].id, 1);
    assert.deepEqual(remainingOriginal[1].oldLines, ['delta\n']);
    assert.deepEqual(remainingOriginal[1].newLines, ['delta extra\n']);
  });

  test('stage 后从新 index 重算两侧，旧块编号不延续', () => {
    const p = makeStagePlan(FIXTURE);
    // 新 index = ALPHA/stable/beta edited/gamma/delta；HEAD→新index 有两块。
    assert.equal(p.staged.length, 2);
    assert.deepEqual(p.staged.map((b) => b.id), [0, 1]);
    assert.deepEqual(p.staged[0].oldLines, ['alpha\n']);
    assert.deepEqual(p.staged[0].newLines, ['ALPHA\n']);
    assert.deepEqual(p.staged[1].oldLines, ['beta\n']);
    assert.deepEqual(p.staged[1].newLines, ['beta edited\n']);
    // 新 index→原 worktree 只剩 delta 一块，并被重新编号为 0。
    assert.equal(p.remaining.length, 1);
    assert.equal(p.remaining[0].id, 0);
    assert.deepEqual(p.remaining[0].oldLines, ['delta\n']);
    assert.deepEqual(p.remaining[0].newLines, ['delta extra\n']);

    // 链式 unstage [0]：撤回 HEAD→新index 的第 0 块（alpha→ALPHA）。
    const u = makeStagePlan({ ...FIXTURE, index: p.index, direction: 'unstage', selectedBlocks: [0] });
    assert.deepEqual(u.errors, []);
    assert.equal(u.index, 'alpha\nstable\nbeta edited\ngamma\ndelta\n');
    assert.equal(u.staged.length, 1);
    assert.deepEqual(u.staged[0].oldLines, ['beta\n']);
    assert.deepEqual(u.staged[0].newLines, ['beta edited\n']);
    // 注意 worktree 仍是原始 worktree：alpha 差异重新出现在 remaining 的 0 号块。
    assert.equal(u.remaining.length, 2);
    assert.deepEqual(u.remaining[0].oldLines, ['alpha\n']);
    assert.deepEqual(u.remaining[0].newLines, ['ALPHA\n']);
    assert.deepEqual(u.remaining[1].oldLines, ['delta\n']);
    assert.deepEqual(u.remaining[1].newLines, ['delta extra\n']);
  });

  test('相邻替换的连续非相等操作只形成一个块', () => {
    const oldText = 'a\nb\nc\nd\n';
    const newText = 'a\nB\nC\nd\n';
    const blocks = computeBlocks(oldText, newText);
    assert.equal(blocks.length, 1);
    assert.equal(blocks[0].type, 'replace');
    assert.deepEqual(blocks[0].oldLines, ['b\n', 'c\n']);
    assert.deepEqual(blocks[0].newLines, ['B\n', 'C\n']);
    assert.equal(blocks[0].oldStart, 1);
    assert.equal(blocks[0].oldEnd, 3);
    const p = makeStagePlan({ head: oldText, index: oldText, worktree: newText, direction: 'stage', selectedBlocks: [0] });
    assert.deepEqual(p.errors, []);
    assert.equal(p.index, newText);
  });

  test('重复行：LCS 平局按“回溯同分优先旧侧删除”得到确定对齐', () => {
    // A=[x,a] B=[a,x]，LCS=1；标准前缀 DP 回溯 + 删除分支优先 ->
    // 前向脚本为 insert a(间隙0) / equal x / delete a(旧位置1)。
    const blocks = computeBlocks('x\na\n', 'a\nx\n');
    assert.equal(blocks.length, 2);
    assert.equal(blocks[0].type, 'insert');
    assert.deepEqual(blocks[0].newLines, ['a\n']);
    assert.equal(blocks[0].newStart, 0);
    assert.equal(blocks[0].oldStart, 0);
    assert.equal(blocks[1].type, 'delete');
    assert.deepEqual(blocks[1].oldLines, ['a\n']);
    assert.equal(blocks[1].oldStart, 1);

    // 三连重复：多余的首条 a 被消费为删除块，其余锚点对齐。
    const dup = computeBlocks('a\na\nb\n', 'a\nb\n');
    assert.equal(dup.length, 1);
    assert.equal(dup[0].type, 'delete');
    assert.deepEqual(dup[0].oldLines, ['a\n']);
    assert.equal(dup[0].oldStart, 0);
  });

  test('token 保留 CRLF 与末行无换行', () => {
    assert.deepEqual(splitLineTokens('a\r\nb\r\n'), ['a\r\n', 'b\r\n']);
    assert.deepEqual(splitLineTokens('a\nb'), ['a\n', 'b']);
    // b→B 与 c→C 之间没有相等锚点，属于相邻替换，必须合并为同一个块。
    const blocks = computeBlocks('a\r\nb\r\nc', 'a\r\nB\r\nC');
    assert.equal(blocks.length, 1);
    assert.equal(blocks[0].type, 'replace');
    assert.deepEqual(blocks[0].oldLines, ['b\r\n', 'c']); // CRLF token 与无终止符 token 都保留
    assert.deepEqual(blocks[0].newLines, ['B\r\n', 'C']);
    const p = makeStagePlan({
      head: 'a\r\nb\r\nc', index: 'a\r\nb\r\nc', worktree: 'a\r\nB\r\nC',
      direction: 'stage', selectedBlocks: [0],
    });
    assert.deepEqual(p.errors, []);
    assert.equal(p.index, 'a\r\nB\r\nC'); // CRLF 与末行无换行都原样保留
  });

  test('null（不存在）与 ""（存在但为空）不混同', () => {
    // 新增文件：head=null -> index 有内容；unstage 唯一插入块后新 index 必须是 null。
    const add = makeStagePlan({ head: null, index: 'new line\n', worktree: 'new line\n', direction: 'unstage', selectedBlocks: [0] });
    assert.deepEqual(add.errors, []);
    assert.equal(add.index, null);
    assert.equal(add.staged.length, 0);
    assert.equal(add.remaining.length, 1); // null -> worktree 仍有内容

    // 空文件 "" 与有内容之间的块：撤回后回到 "" 而不是 null。
    const empty = makeStagePlan({ head: '', index: 'x\n', worktree: 'x\n', direction: 'unstage', selectedBlocks: [0] });
    assert.deepEqual(empty.errors, []);
    assert.equal(empty.index, '');
    assert.equal(empty.staged.length, 0);

    // 暂存“工作树删除”：index 有内容 -> worktree=null，stage 删除块后 index=null。
    const del = makeStagePlan({ head: 'a\n', index: 'a\n', worktree: null, direction: 'stage', selectedBlocks: [0] });
    assert.deepEqual(del.errors, []);
    assert.equal(del.index, null);

    // index=""（空文件存在）-> worktree=null（不存在）没有行 token 差异，也没有可选择块。
    const existenceOnly = makeStagePlan({ head: '', index: '', worktree: null, direction: 'stage', selectedBlocks: [] });
    assert.deepEqual(existenceOnly.errors, []);
    assert.equal(existenceOnly.index, ''); // 空选择原样保留 index 的 ""
  });

  test('重复 / 越界 / 非法编号被拒绝且不产生新计划', () => {
    const dup = makeStagePlan({ ...FIXTURE, selectedBlocks: [0, 0] });
    assert.ok(dup.errors.some((e) => e.startsWith('DUPLICATE_BLOCK')));
    assert.equal(dup.index, null);
    assert.deepEqual(dup.staged, []);
    assert.deepEqual(dup.remaining, []);

    const out = makeStagePlan({ ...FIXTURE, selectedBlocks: [2] }); // stage 差异只有 2 块
    assert.ok(out.errors.some((e) => e.startsWith('BLOCK_OUT_OF_RANGE')));
    assert.equal(out.index, null);

    const neg = makeStagePlan({ ...FIXTURE, selectedBlocks: [-1] });
    assert.ok(neg.errors.some((e) => e.startsWith('INVALID_BLOCK_ID')));
    const float = makeStagePlan({ ...FIXTURE, selectedBlocks: [1.5] });
    assert.ok(float.errors.some((e) => e.startsWith('INVALID_BLOCK_ID')));
    const notArray = makeStagePlan({ ...FIXTURE, selectedBlocks: [0, 'x'] });
    assert.ok(notArray.errors.some((e) => e.startsWith('INVALID_BLOCK_ID')));

    const badDir = makeStagePlan({ ...FIXTURE, direction: 'frobnicate', selectedBlocks: [0] });
    assert.ok(badDir.errors.some((e) => e.startsWith('INVALID_DIRECTION')));
    const badText = makeStagePlan({ head: 42, index: FIXTURE.index, worktree: FIXTURE.worktree, direction: 'stage', selectedBlocks: [0] });
    assert.ok(badText.errors.some((e) => e.startsWith('INVALID_SNAPSHOT')));
  });

  test('空选择是 no-op，index 原样返回', () => {
    const p = makeStagePlan({ ...FIXTURE, selectedBlocks: [] });
    assert.deepEqual(p.errors, []);
    assert.equal(p.index, FIXTURE.index);
    assert.equal(p.staged.length, computeBlocks(FIXTURE.head, FIXTURE.index).length);
    assert.equal(p.remaining.length, 2);
  });

  test('200 行上限：200 行可用，201 行拒绝', () => {
    const lines200 = Array.from({ length: MAX_LINES }, (_, i) => `line ${i}\n`).join('');
    const p200 = makeStagePlan({ head: lines200, index: lines200, worktree: lines200.replace('line 0\n', 'line 0 changed\n'), direction: 'stage', selectedBlocks: [0] });
    assert.deepEqual(p200.errors, []);
    const lines201 = Array.from({ length: MAX_LINES + 1 }, (_, i) => `line ${i}\n`).join('');
    const p201 = makeStagePlan({ head: lines201, index: lines201, worktree: lines201, direction: 'stage', selectedBlocks: [] });
    assert.ok(p201.errors.some((e) => e.startsWith('LINE_LIMIT_EXCEEDED')));
  });
});

// ---------------------------------------------------------------------------
describe('src/git-store.mjs — 真实 Git 仓三基底读取与应用', () => {
  test('夹具仓端到端：stage [0] 后 HEAD/索引/磁盘字节与模式全部核对', () => {
    const dir = tempRepoDir();
    resetFixtureRepo(dir, FIXTURE);
    const state0 = readState(dir, FIXTURE.path);
    assert.equal(state0.head, FIXTURE.head);
    assert.equal(state0.index, FIXTURE.index);
    assert.equal(state0.worktree, FIXTURE.worktree);
    assert.equal(state0.modes.index, '100644');
    assert.equal(state0.staged.length, 1); // alpha -> ALPHA
    assert.equal(state0.remaining.length, 2);

    const diskBefore = gitBytes(dir, ['show', `:${FIXTURE.path}`]); // 索引字节
    void diskBefore;
    const worktreeBefore = readFileSync(join(dir, FIXTURE.path));
    assert.equal(worktreeBefore.toString('utf8'), FIXTURE.worktree);

    const result = applySelection(dir, FIXTURE.path, {
      snapshot: state0.snapshot, direction: 'stage', selectedBlocks: [0],
    });
    const expectedIndex = 'ALPHA\nstable\nbeta edited\ngamma\ndelta\n';
    assert.equal(result.state.index, expectedIndex);

    // 任务要求的三项核对。
    assert.equal(gitText(dir, ['show', `HEAD:${FIXTURE.path}`]), FIXTURE.head.replace(/\n$/, ''));
    assert.equal(gitBytes(dir, ['show', `:${FIXTURE.path}`]).toString('utf8'), expectedIndex);
    assert.deepEqual(readFileSync(join(dir, FIXTURE.path)), Buffer.from(FIXTURE.worktree, 'utf8'));
    assert.equal(indexMode(dir, FIXTURE.path), '100644');
    // HEAD 对象身份未变（没有提交）。
    assert.equal(rawGit(dir, ['rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), state0.fingerprints.headCommit);

    // 再用新快照撤回已暂存的 ALPHA 块（staged 重编号后 0 号正是 alpha->ALPHA）。
    const state1 = readState(dir, FIXTURE.path);
    assert.equal(state1.staged[0].oldLines[0], 'alpha\n');
    const un = applySelection(dir, FIXTURE.path, {
      snapshot: state1.snapshot, direction: 'unstage', selectedBlocks: [0],
    });
    const expectedUn = 'alpha\nstable\nbeta edited\ngamma\ndelta\n';
    assert.equal(un.state.index, expectedUn);
    assert.equal(gitBytes(dir, ['show', `:${FIXTURE.path}`]).toString('utf8'), expectedUn);
    assert.equal(gitText(dir, ['show', `HEAD:${FIXTURE.path}`]), FIXTURE.head.replace(/\n$/, ''));
    assert.deepEqual(readFileSync(join(dir, FIXTURE.path)), Buffer.from(FIXTURE.worktree, 'utf8'));
    assert.equal(indexMode(dir, FIXTURE.path), '100644');
  });

  test('100755 模式在内容块应用后保持；新纳入的可执行文件按磁盘位记录', () => {
    const repo = buildRepo({
      path: 'script.sh',
      head: '#!/bin/sh\necho a\n',
      index: '#!/bin/sh\necho a\n',
      worktree: '#!/bin/sh\necho b\n',
      indexMode: '100755',
    });
    assert.equal(indexMode(repo.dir, 'script.sh'), '100755');
    const st = readState(repo.dir, 'script.sh');
    assert.equal(st.modes.index, '100755');
    const r = applySelection(repo.dir, 'script.sh', { snapshot: st.snapshot, direction: 'stage', selectedBlocks: [0] });
    assert.equal(r.state.index, '#!/bin/sh\necho b\n');
    assert.equal(indexMode(repo.dir, 'script.sh'), '100755');
    assert.equal(lstatSync(join(repo.dir, 'script.sh')).mode & 0o111, 0o111); // 磁盘执行位还在

    // index 中不存在、工作树是 755 新文件：stage 插入块 -> 新条目 100755。
    const added = buildRepo({ path: 'new-tool.sh', head: null, index: null, worktree: '#!/bin/sh\necho new\n', worktreeMode: '100755' });
    const sa = readState(added.dir, 'new-tool.sh');
    assert.equal(sa.index, null);
    assert.equal(sa.remaining.length, 1);
    const ra = applySelection(added.dir, 'new-tool.sh', { snapshot: sa.snapshot, direction: 'stage', selectedBlocks: [0] });
    assert.equal(ra.state.index, '#!/bin/sh\necho new\n');
    assert.equal(indexMode(added.dir, 'new-tool.sh'), '100755');
  });

  test('CRLF 与末行无换行按原始字节穿过 Git 索引', () => {
    const repo = buildRepo({
      path: 'lines.txt',
      head: 'a\r\nb\r\nc',
      index: 'a\r\nB\r\nc',
      worktree: 'a\r\nB\r\nC',
    });
    const st = readState(repo.dir, 'lines.txt');
    assert.deepEqual(st.staged[0].oldLines, ['b\r\n']);
    assert.deepEqual(st.remaining[0].oldLines, ['c']);
    const r = applySelection(repo.dir, 'lines.txt', { snapshot: st.snapshot, direction: 'stage', selectedBlocks: [0] });
    // 只暂存 c(无EOL)->C(无EOL) 这一块；CRLF 的 b->B 仍留在 index。
    assert.equal(r.state.index, 'a\r\nB\r\nC');
    assert.deepEqual(gitBytes(repo.dir, ['show', ':lines.txt']), Buffer.from('a\r\nB\r\nC', 'utf8'));
    assert.deepEqual(readFileSync(join(repo.dir, 'lines.txt')), Buffer.from('a\r\nB\r\nC', 'utf8'));
    assert.deepEqual(gitBytes(repo.dir, ['show', 'HEAD:lines.txt']), Buffer.from('a\r\nb\r\nc', 'utf8'));
  });

  test('空文件与缺失文件："" 写空 blob，null 移除索引条目', () => {
    // 存在但为空的文件：HEAD=""，index=""，worktree="x\n"；stage 后索引为 x\n。
    const emptyRepo = buildRepo({ path: 'empty.txt', head: '', index: '', worktree: 'x\n' });
    assert.equal(gitBytes(emptyRepo.dir, ['show', 'HEAD:empty.txt']).length, 0);
    const se = readState(emptyRepo.dir, 'empty.txt');
    assert.equal(se.head, '');
    assert.equal(se.index, '');
    assert.equal(se.remaining.length, 1);
    const re = applySelection(emptyRepo.dir, 'empty.txt', { snapshot: se.snapshot, direction: 'stage', selectedBlocks: [0] });
    assert.equal(re.state.index, 'x\n');
    assert.equal(gitBytes(emptyRepo.dir, ['show', ':empty.txt']).toString('utf8'), 'x\n');
    assert.equal(indexMode(emptyRepo.dir, 'empty.txt'), '100644');

    // 新增文件完整撤回（unstage 唯一插入块）-> 索引条目消失，工作树文件保留。
    const addRepo = buildRepo({ path: 'added.txt', head: null, index: 'brand new\n', worktree: 'brand new\n' });
    const sa2 = readState(addRepo.dir, 'added.txt');
    assert.equal(sa2.staged.length, 1);
    const ru = applySelection(addRepo.dir, 'added.txt', { snapshot: sa2.snapshot, direction: 'unstage', selectedBlocks: [0] });
    assert.equal(ru.state.index, null);
    assert.equal(indexBlobSha(addRepo.dir, 'added.txt'), null);
    assert.throws(() => gitBytes(addRepo.dir, ['show', ':added.txt']));
    assert.ok(existsSync(join(addRepo.dir, 'added.txt'))); // 工作树不动
    assert.equal(readFileSync(join(addRepo.dir, 'added.txt'), 'utf8'), 'brand new\n');

    // 暂存工作树删除：stage 删除块 -> 索引移除；HEAD 仍在。
    const delRepo = buildRepo({ path: 'gone.txt', head: 'keep\ndata\n', index: 'keep\ndata\n', worktree: null });
    const sd = readState(delRepo.dir, 'gone.txt');
    assert.equal(sd.remaining.length, 1);
    const rd = applySelection(delRepo.dir, 'gone.txt', { snapshot: sd.snapshot, direction: 'stage', selectedBlocks: [0] });
    assert.equal(rd.state.index, null);
    assert.equal(indexBlobSha(delRepo.dir, 'gone.txt'), null);
    assert.equal(gitBytes(delRepo.dir, ['show', 'HEAD:gone.txt']).toString('utf8'), 'keep\ndata\n');

    // 撤回“已暂存删除” -> 从 HEAD 恢复索引条目（模式 100644）。
    const unDelRepo = buildRepo({ path: 'restored.txt', head: 'restore\nme\n', index: null, worktree: null });
    const su = readState(unDelRepo.dir, 'restored.txt');
    assert.equal(su.index, null);
    assert.equal(su.staged.length, 1); // HEAD -> null 的删除块
    const ru2 = applySelection(unDelRepo.dir, 'restored.txt', { snapshot: su.snapshot, direction: 'unstage', selectedBlocks: [0] });
    assert.equal(ru2.state.index, 'restore\nme\n');
    assert.equal(gitBytes(unDelRepo.dir, ['show', ':restored.txt']).toString('utf8'), 'restore\nme\n');
    assert.equal(indexMode(unDelRepo.dir, 'restored.txt'), '100644');
  });

  test('只写目标路径，不 stage 其他路径', () => {
    const dir = tempRepoDir();
    rawGit(dir, ['init', '-q']);
    writeFileSync(join(dir, 'a.txt'), 'a1\na2\n');
    writeFileSync(join(dir, 'b.txt'), 'b1\nb2\n');
    rawGit(dir, ['add', '--', 'a.txt', 'b.txt']);
    rawGit(dir, ['commit', '-qm', 'two files']);
    writeFileSync(join(dir, 'a.txt'), 'A1\na2\n');
    writeFileSync(join(dir, 'b.txt'), 'B1\nb2\n');
    rawGit(dir, ['add', '--', 'a.txt', 'b.txt']); // 先构造“两件改动都已暂存”的基线？
    // 上面 add 把两者都暂存了；改为：重置索引到 HEAD 语义太复杂，直接用三基底：
    // 让 index 保持 HEAD（未暂存），worktree 两者都改。
    rawGit(dir, ['reset', '-q', '--', 'a.txt', 'b.txt']); // 索引回到 HEAD，工作树保留改动
    const bShaBefore = indexBlobSha(dir, 'b.txt');
    const st = readState(dir, 'a.txt');
    assert.equal(st.remaining.length, 1);
    applySelection(dir, 'a.txt', { snapshot: st.snapshot, direction: 'stage', selectedBlocks: [0] });
    assert.equal(indexBlobSha(dir, 'a.txt') !== null, true);
    assert.equal(indexBlobSha(dir, 'b.txt'), bShaBefore); // b 未被触碰
    assert.equal(gitBytes(dir, ['show', 'HEAD:b.txt']).toString('utf8'), 'b1\nb2\n');
    assert.equal(gitBytes(dir, ['show', ':b.txt']).toString('utf8'), 'b1\nb2\n');
  });

  test('过期三基底：HEAD/index/worktree 任一变化都返回 STALE 且索引不变', async () => {
    const repo = buildRepo({ ...FIXTURE });
    const st0 = readState(repo.dir, FIXTURE.path);
    const token = st0.snapshot;

    // 1) 另一进程改 index（git add 工作树）。
    const indexShaAfterExternal = externalProcessIndexChange(repo.dir, FIXTURE.path).fingerprints.indexBlob;
    const shaBeforeRejected = indexBlobSha(repo.dir, FIXTURE.path);
    await assert.rejects(
      async () => applySelection(repo.dir, FIXTURE.path, { snapshot: token, direction: 'stage', selectedBlocks: [0] }),
      (err) => err instanceof ConflictError && err.code === 'STALE_SNAPSHOT' && err.details.freshState !== undefined,
    );
    assert.equal(indexBlobSha(repo.dir, FIXTURE.path), shaBeforeRejected); // 被拒请求未改索引
    assert.notEqual(indexShaAfterExternal, st0.fingerprints.indexBlob);

    // 2) worktree 摘要变化（改磁盘字节，不动索引）。
    const st1 = readState(repo.dir, FIXTURE.path);
    const indexShaForWt = indexBlobSha(repo.dir, FIXTURE.path);
    writeFileSync(join(repo.dir, FIXTURE.path), FIXTURE.worktree + 'extra bytes\n');
    await assert.rejects(
      async () => applySelection(repo.dir, FIXTURE.path, { snapshot: st1.snapshot, direction: 'stage', selectedBlocks: [0] }),
      (err) => err instanceof ConflictError && err.code === 'STALE_SNAPSHOT' && err.details.changedKey === 'worktreeSha256',
    );
    assert.equal(indexBlobSha(repo.dir, FIXTURE.path), indexShaForWt);

    // 3) HEAD 对象身份变化（另一进程提交）。
    const st2 = readState(repo.dir, FIXTURE.path);
    rawGit(repo.dir, ['commit', '-qm', 'external commit', '--allow-empty']);
    await assert.rejects(
      async () => applySelection(repo.dir, FIXTURE.path, { snapshot: st2.snapshot, direction: 'stage', selectedBlocks: [0] }),
      (err) => err instanceof ConflictError && err.code === 'STALE_SNAPSHOT',
    );
  });

  test('真实 index.lock 竞争：他人持锁时拒绝且不删除锁、索引不变', async () => {
    const repo = buildRepo({ ...FIXTURE });
    const st = readState(repo.dir, FIXTURE.path);
    const lockPath = join(repo.dir, '.git', 'index.lock');
    const lockFd = openSync(lockPath, 'wx', 0o644); // 模拟另一 Git 进程持锁
    try {
      const shaBefore = indexBlobSha(repo.dir, FIXTURE.path);
      await assert.rejects(
        async () => applySelection(repo.dir, FIXTURE.path, { snapshot: st.snapshot, direction: 'stage', selectedBlocks: [0] }),
        (err) => err instanceof LockBusyError && err.code === 'INDEX_LOCK_BUSY' && /index\.lock/.test(err.message),
      );
      assert.equal(indexBlobSha(repo.dir, FIXTURE.path), shaBefore);
      assert.ok(existsSync(lockPath), '不能删除或强抢他人的 index.lock');
    } finally {
      closeSync(lockFd);
      unlinkSync(lockPath);
    }
    // 锁释放后同一快照仍因... 快照未变（锁创建/删除不影响指纹），可以正常应用。
    const r = applySelection(repo.dir, FIXTURE.path, { snapshot: st.snapshot, direction: 'stage', selectedBlocks: [0] });
    assert.equal(r.state.index, 'ALPHA\nstable\nbeta edited\ngamma\ndelta\n');
  });

  test('拒绝 binary / 非法 UTF-8 / symlink', () => {
    // binary（含 NUL）
    const bin = buildRepo({ path: 'blob.bin', head: null, index: 'a\x00b\n', worktree: 'a\x00b\n' });
    assert.throws(() => readState(bin.dir, 'blob.bin'), (err) => err instanceof UnsupportedPathError && err.code === 'BINARY_FILE');

    // 非法 UTF-8（无 NUL 的 0xff 序列）
    const encDir = tempRepoDir();
    rawGit(encDir, ['init', '-q']);
    writeFileSync(join(encDir, 'bad.txt'), Buffer.from([0xff, 0xfe, 0x80, 0x0a]));
    rawGit(encDir, ['add', '--', 'bad.txt']);
    rawGit(encDir, ['commit', '-qm', 'bad encoding']);
    assert.throws(() => readState(encDir, 'bad.txt'), (err) => err.code === 'INVALID_UTF8');

    // symlink（索引模式 120000）
    const linkDir = tempRepoDir();
    rawGit(linkDir, ['init', '-q']);
    writeFileSync(join(linkDir, 'real.txt'), 'target content\n');
    rawGit(linkDir, ['add', '--', 'real.txt']);
    rawGit(linkDir, ['commit', '-qm', 'real']);
    symlinkSync('real.txt', join(linkDir, 'link.txt'));
    rawGit(linkDir, ['add', '--', 'link.txt']);
    assert.equal(indexMode(linkDir, 'link.txt'), '120000');
    assert.throws(() => readState(linkDir, 'link.txt'), (err) => err.code === 'SYMLINK');

    // 工作树 symlink 替换普通文件
    const wtLink = buildRepo({ path: 'regular.txt', head: 'x\n', index: 'x\n', worktree: 'x\n' });
    rmSync(join(wtLink.dir, 'regular.txt'));
    symlinkSync('regular-target', join(wtLink.dir, 'regular.txt'));
    assert.throws(() => readState(wtLink.dir, 'regular.txt'), (err) => err.code === 'SYMLINK');
  });
});

describe('拒绝类别补充：gitlink / 未合并索引 / rename', () => {
  test('gitlink(mode 160000) 被拒绝', () => {
    const outer = tempRepoDir();
    rawGit(outer, ['init', '-q']);
    const inner = join(outer, 'vendor', 'lib');
    mkdirSync(inner, { recursive: true });
    rawGit(inner, ['init', '-q']);
    writeFileSync(join(inner, 'lib.txt'), 'lib\n');
    rawGit(inner, ['add', '--', 'lib.txt']);
    rawGit(inner, ['commit', '-qm', 'lib']);
    rawGit(outer, ['add', '--', 'vendor/lib']);
    assert.equal(indexMode(outer, 'vendor/lib'), '160000');
    assert.throws(() => readState(outer, 'vendor/lib'), (err) => err instanceof UnsupportedPathError && err.code === 'GITLINK');
  });

  test('未合并索引（merge 冲突 stage 1/2/3）被拒绝', () => {
    const dir = tempRepoDir();
    rawGit(dir, ['init', '-q']);
    writeFileSync(join(dir, 'conflict.txt'), 'a\nb\nc\n');
    rawGit(dir, ['add', '--', 'conflict.txt']);
    rawGit(dir, ['commit', '-qm', 'base']);
    const baseBranch = rawGit(dir, ['rev-parse', '--abbrev-ref', 'HEAD'], { encoding: 'utf8' }).trim();
    rawGit(dir, ['branch', 'feature']);
    // base 分支先对同一行做另一种修改并提交，使两条分支真正分叉。
    writeFileSync(join(dir, 'conflict.txt'), 'a\nBASE-CHANGE\nc\n');
    rawGit(dir, ['add', '--', 'conflict.txt']);
    rawGit(dir, ['commit', '-qm', 'base branch change']);
    rawGit(dir, ['checkout', '-q', 'feature']);
    writeFileSync(join(dir, 'conflict.txt'), 'a\nFEATURE-CHANGE\nc\n');
    rawGit(dir, ['add', '--', 'conflict.txt']);
    rawGit(dir, ['commit', '-qm', 'feature change']);
    rawGit(dir, ['checkout', '-q', baseBranch]);
    try {
      rawGit(dir, ['merge', 'feature']);
    } catch (err) {
      assert.notEqual(err.status, 0); // 冲突预期非零退出
    }
    const unmerged = rawGit(dir, ['ls-files', '-u', '--', 'conflict.txt'], { encoding: 'utf8' });
    assert.ok(unmerged.split('\n').filter(Boolean).length >= 3);
    assert.throws(() => readState(dir, 'conflict.txt'), (err) => err.code === 'UNMERGED_INDEX');
  });

  test('rename（git mv 换位）对新路径与旧路径都拒绝', () => {
    const dir = tempRepoDir();
    rawGit(dir, ['init', '-q']);
    writeFileSync(join(dir, 'old-name.txt'), 'rename content\nline2\n');
    rawGit(dir, ['add', '--', 'old-name.txt']);
    rawGit(dir, ['commit', '-qm', 'before rename']);
    rawGit(dir, ['mv', 'old-name.txt', 'new-name.txt']);
    assert.equal(indexMode(dir, 'new-name.txt'), '100644');
    assert.throws(() => readState(dir, 'new-name.txt'), (err) => err.code === 'RENAME_DETECTED');
    assert.throws(() => readState(dir, 'old-name.txt'), (err) => err.code === 'RENAME_DETECTED');
  });
});

describe('server.mjs — HTTP handler 端到端（进程内 mock req/res）', () => {
  test('健康检查 / 状态 / stage / unstage / 静态资源', async () => {
    const dir = tempRepoDir();
    resetFixtureRepo(dir, FIXTURE);
    const app = createApp({ repoRoot: dir, path: FIXTURE.path, ensure: false });

    const health = await callHandler(app, 'GET', '/api/health');
    assert.equal(health.status, 200);
    assert.ok(health.json.ok);
    assert.match(health.json.gitVersion, /git version 2\./);

    const stateResp = await callHandler(app, 'GET', '/api/state');
    assert.equal(stateResp.status, 200);
    assert.equal(stateResp.json.state.head, FIXTURE.head);
    assert.equal(stateResp.json.state.staged.length, 1);
    assert.equal(stateResp.json.state.remaining.length, 2);
    const snapshot = stateResp.json.state.snapshot;

    const apply1 = await callHandler(app, 'POST', '/api/apply', {
      snapshot, direction: 'stage', selectedBlocks: [0],
    });
    assert.equal(apply1.status, 200, apply1.text);
    assert.equal(apply1.json.state.index, 'ALPHA\nstable\nbeta edited\ngamma\ndelta\n');
    assert.equal(gitBytes(dir, ['show', `:${FIXTURE.path}`]).toString('utf8'), 'ALPHA\nstable\nbeta edited\ngamma\ndelta\n');
    assert.deepEqual(readFileSync(join(dir, FIXTURE.path)), Buffer.from(FIXTURE.worktree));

    const state2 = await callHandler(app, 'GET', '/api/state');
    const apply2 = await callHandler(app, 'POST', '/api/apply', {
      snapshot: state2.json.state.snapshot, direction: 'unstage', selectedBlocks: [0],
    });
    assert.equal(apply2.status, 200, apply2.text);
    assert.equal(apply2.json.state.index, 'alpha\nstable\nbeta edited\ngamma\ndelta\n');

    const page = await callHandler(app, 'GET', '/');
    assert.equal(page.status, 200);
    assert.match(page.headers['content-type'], /text\/html/);
    assert.ok(page.text.includes('Git 部分暂存工作面'));

    const core = await callHandler(app, 'GET', '/core.mjs');
    assert.equal(core.status, 200);
    assert.match(core.headers['content-type'], /text\/javascript/);
    assert.ok(core.text.includes('makeStagePlan'));

    const appJs = await callHandler(app, 'GET', '/app.js');
    assert.equal(appJs.status, 200);
    assert.match(appJs.headers['content-type'], /text\/javascript/);
    assert.ok(appJs.text.includes('/api/apply') && appJs.text.includes('makeStagePlan'));

    const css = await callHandler(app, 'GET', '/styles.css');
    assert.equal(css.status, 200);
    assert.match(css.headers['content-type'], /text\/css/);
    assert.ok(css.text.includes('grid-template-columns'));

    const notFound = await callHandler(app, 'GET', '/nope');
    assert.equal(notFound.status, 404);
  });

  test('旧快照在另一进程改 index 后返回 409 且索引不变', async () => {
    const dir = tempRepoDir();
    resetFixtureRepo(dir, FIXTURE);
    const app = createApp({ repoRoot: dir, path: FIXTURE.path, ensure: false });
    const s1 = (await callHandler(app, 'GET', '/api/state')).json.state;

    // 另一进程改 index
    externalProcessIndexChange(dir, FIXTURE.path);
    const shaNow = indexBlobSha(dir, FIXTURE.path);

    const stale = await callHandler(app, 'POST', '/api/apply', {
      snapshot: s1.snapshot, direction: 'stage', selectedBlocks: [0],
    });
    assert.equal(stale.status, 409);
    assert.equal(stale.json.code, 'STALE_SNAPSHOT');
    assert.ok(stale.json.details.freshState);
    assert.equal(indexBlobSha(dir, FIXTURE.path), shaNow);

    // 外部 git add 已把全部未暂存块收进索引（remaining 归零）；重置演示仓后用新快照验证可继续操作。
    const resetResp = await callHandler(app, 'POST', '/api/demo/reset');
    assert.equal(resetResp.status, 200);
    const s2 = (await callHandler(app, 'GET', '/api/state')).json.state;
    assert.equal(s2.remaining.length, 2);
    const ok = await callHandler(app, 'POST', '/api/apply', {
      snapshot: s2.snapshot, direction: 'stage', selectedBlocks: [0],
    });
    assert.equal(ok.status, 200, ok.text);
  });

  test('重复/越界块编号返回 400 且不写索引', async () => {
    const dir = tempRepoDir();
    resetFixtureRepo(dir, FIXTURE);
    const app = createApp({ repoRoot: dir, path: FIXTURE.path, ensure: false });
    const s = (await callHandler(app, 'GET', '/api/state')).json.state;
    const shaBefore = indexBlobSha(dir, FIXTURE.path);

    const dup = await callHandler(app, 'POST', '/api/apply', { snapshot: s.snapshot, direction: 'stage', selectedBlocks: [0, 0] });
    assert.equal(dup.status, 400);
    assert.equal(dup.json.code, 'INVALID_PLAN');
    assert.ok(dup.json.details.errors.some((e) => e.startsWith('DUPLICATE_BLOCK')));

    const oor = await callHandler(app, 'POST', '/api/apply', { snapshot: s.snapshot, direction: 'stage', selectedBlocks: [7] });
    assert.equal(oor.status, 400);
    assert.ok(oor.json.details.errors.some((e) => e.startsWith('BLOCK_OUT_OF_RANGE')));
    assert.equal(indexBlobSha(dir, FIXTURE.path), shaBefore);
  });

  test('HTTP 层 index.lock 竞争返回 409 INDEX_LOCK_BUSY', async () => {
    const dir = tempRepoDir();
    resetFixtureRepo(dir, FIXTURE);
    const app = createApp({ repoRoot: dir, path: FIXTURE.path, ensure: false });
    const s = (await callHandler(app, 'GET', '/api/state')).json.state;
    const lockPath = join(dir, '.git', 'index.lock');
    const fd = openSync(lockPath, 'wx');
    try {
      const resp = await callHandler(app, 'POST', '/api/apply', { snapshot: s.snapshot, direction: 'stage', selectedBlocks: [0] });
      assert.equal(resp.status, 409);
      assert.equal(resp.json.code, 'INDEX_LOCK_BUSY');
      assert.ok(existsSync(lockPath));
    } finally {
      closeSync(fd);
      unlinkSync(lockPath);
    }
  });

  test('demo 端点：external-change 与 reset 可用', async () => {
    const dir = tempRepoDir();
    resetFixtureRepo(dir, FIXTURE);
    const app = createApp({ repoRoot: dir, path: FIXTURE.path, ensure: false });
    const ext = await callHandler(app, 'POST', '/api/demo/external-change');
    assert.equal(ext.status, 200);
    assert.equal(ext.json.state.worktree, FIXTURE.worktree);
    // external-change 后 index 等于 worktree（git add），remaining 为空。
    assert.equal(ext.json.state.remaining.length, 0);
    const reset = await callHandler(app, 'POST', '/api/demo/reset');
    assert.equal(reset.status, 200);
    assert.equal(reset.json.state.index, FIXTURE.index);
    assert.equal(reset.json.state.remaining.length, 2);
  });
});
