// src/git-store.mjs
// 唯一的本机外部工具是 Git。这里负责：
//   - 从真实仓库读取 HEAD / index / worktree 三基底的原始字节与模式；
//   - 生成绑定 HEAD 对象身份、index 内容、worktree 摘要的选择快照；
//   - 拒绝 binary / symlink / gitlink / 未合并索引 / rename / 非 UTF-8 / 超行文件；
//   - 在真实 .git/index.lock 互斥保护下重验快照，用临时 GIT_INDEX_FILE 候选索引
//     + git plumbing 写入单个路径，再原子 rename 替换真实 index。
// 绝不写 HEAD、绝不改工作树、不运行 hooks、不调用 git diff/外部过滤器、不碰额外路径。

import { execFileSync } from 'node:child_process';
import {
  readFileSync,
  writeFileSync,
  mkdirSync,
  rmSync,
  existsSync,
  lstatSync,
  openSync,
  closeSync,
  writeSync,
  unlinkSync,
  renameSync,
  copyFileSync,
  chmodSync,
} from 'node:fs';
import { createHash, randomBytes } from 'node:crypto';
import { join, resolve, isAbsolute } from 'node:path';
import { makeStagePlan, computeBlocks, MAX_LINES } from './core.mjs';

export const GIT_VERSION_ARGS = ['--version'];

// 所有 git 子进程都使用硬化环境：全局/系统配置为空、禁用 hooks 路径、
// 关闭 autocrlf/fsmonitor、不允许交互提示、不申请可选锁。
const BASE_GIT_ARGS = [
  '-c', 'core.hooksPath=/dev/null',
  '-c', 'commit.gpgsign=false',
  '-c', 'core.autocrlf=false',
  '-c', 'core.fsmonitor=false',
  '-c', 'core.symlinks=true',
];

function hardenedEnv(extra = {}) {
  return {
    ...process.env,
    GIT_CONFIG_GLOBAL: '/dev/null',
    GIT_CONFIG_NOSYSTEM: '1',
    GIT_TERMINAL_PROMPT: '0',
    GIT_OPTIONAL_LOCKS: '0',
    ...extra,
  };
}

export function git(repoRoot, args, options = {}) {
  const { encoding = 'utf8', input, env, ...rest } = options;
  return execFileSync('git', [...BASE_GIT_ARGS, ...args], {
    cwd: repoRoot,
    encoding,
    input,
    env: hardenedEnv(env),
    maxBuffer: 64 * 1024 * 1024,
    ...rest,
  });
}

export class GitStoreError extends Error {
  constructor(code, message, details) {
    super(message);
    this.name = 'GitStoreError';
    this.code = code;
    if (details !== undefined) this.details = details;
  }
}
export class ConflictError extends GitStoreError {
  constructor(code, message, details) {
    super(code, message, details);
    this.name = 'ConflictError';
  }
}
export class LockBusyError extends GitStoreError {
  constructor(message, details) {
    super('INDEX_LOCK_BUSY', message, details);
    this.name = 'LockBusyError';
  }
}
export class UnsupportedPathError extends GitStoreError {
  constructor(code, message, details) {
    super(code, message, details);
    this.name = 'UnsupportedPathError';
  }
}
export class PlanValidationError extends GitStoreError {
  constructor(errors) {
    super('INVALID_PLAN', '所选块编号无效，计划被拒绝', { errors });
    this.name = 'PlanValidationError';
  }
}

const sha256 = (buf) => createHash('sha256').update(buf).digest('hex');
const gitBlobSha = (buf) => createHash('sha1').update(`blob ${buf.length}\0`).update(buf).digest('hex');

/** 只允许仓库内的干净相对路径（同一路径工作面）。 */
export function assertSafePath(p) {
  if (typeof p !== 'string' || p.length === 0 || p.includes('\0')) {
    throw new GitStoreError('INVALID_PATH', `非法路径: ${JSON.stringify(p)}`);
  }
  if (isAbsolute(p) || p.startsWith('/') || p.startsWith('~')) {
    throw new GitStoreError('INVALID_PATH', `不支持绝对路径: ${p}`);
  }
  if (/[\x00-\x1f\x7f]/.test(p)) {
    throw new GitStoreError('INVALID_PATH', `路径含控制字符: ${JSON.stringify(p)}`);
  }
  const segments = p.split('/');
  if (segments.some((seg) => seg === '' || seg === '.' || seg === '..')) {
    throw new GitStoreError('INVALID_PATH', `路径必须是不含 . / .. 的干净相对路径: ${p}`);
  }
  return p;
}

function decodeUtf8Strict(buf, label) {
  try {
    return new TextDecoder('utf-8', { fatal: true }).decode(buf);
  } catch {
    throw new UnsupportedPathError('INVALID_UTF8', `${label} 不是合法 UTF-8 文本，第一版只支持 UTF-8 普通文本文件`);
  }
}

function assertTextBuffer(buf, label) {
  if (buf.includes(0)) {
    throw new UnsupportedPathError('BINARY_FILE', `${label} 含 NUL 字节，判定为二进制文件，明确拒绝`);
  }
  const text = decodeUtf8Strict(buf, label);
  if (splitLineCount(text) > MAX_LINES) {
    throw new UnsupportedPathError('LINE_LIMIT_EXCEEDED', `${label} 超过 ${MAX_LINES} 行上限`);
  }
  return text;
}

function splitLineCount(text) {
  let count = 0;
  for (let i = 0; i < text.length; i += 1) if (text.charCodeAt(i) === 10) count += 1;
  if (text.length > 0 && text[text.length - 1] !== '\n') count += 1;
  return count;
}

// 解析 `git ls-tree` / `git ls-files -s` 的行：`<mode> <type|sha> <sha>\t<path>`（ls-files 多一个 stage）。
function parseTabLines(output) {
  const rows = [];
  for (const line of output.split('\n')) {
    if (!line) continue;
    const tab = line.indexOf('\t');
    const meta = tab === -1 ? line : line.slice(0, tab);
    const path = tab === -1 ? '' : line.slice(tab + 1);
    const parts = meta.split(' ').filter(Boolean);
    rows.push({ parts, path, raw: line });
  }
  return rows;
}

function getGitDir(repoRoot) {
  const out = git(repoRoot, ['rev-parse', '--absolute-git-dir']).trim();
  return resolve(out);
}

function readHeadCommit(repoRoot) {
  try {
    return git(repoRoot, ['rev-parse', 'HEAD']).trim();
  } catch {
    return null; // 未出生的 HEAD（夹具构造保证有提交，这里仅作稳健处理）
  }
}

function readHeadEntry(repoRoot, path) {
  let out;
  try {
    out = git(repoRoot, ['ls-tree', 'HEAD', '--', path]);
  } catch {
    return null;
  }
  const rows = parseTabLines(out).filter((r) => r.path === path);
  if (rows.length === 0) return null;
  const [mode, type, sha] = rows[0].parts;
  return { mode, type, sha };
}

function readIndexEntries(repoRoot, path) {
  const out = git(repoRoot, ['ls-files', '-s', '--', path]);
  const rows = parseTabLines(out).filter((r) => r.path === path);
  const entries = rows.map((r) => ({ mode: r.parts[0], sha: r.parts[1], stage: Number(r.parts[2] ?? 0) }));
  const unmergedOut = git(repoRoot, ['ls-files', '-u', '--', path]);
  const unmerged = parseTabLines(unmergedOut).filter((r) => r.path === path)
    .map((r) => ({ mode: r.parts[0], sha: r.parts[1], stage: Number(r.parts[2] ?? 0) }));
  return { entries, unmerged };
}

function readAllHeadTree(repoRoot) {
  const map = new Map();
  let out = '';
  try {
    out = git(repoRoot, ['ls-tree', '-r', 'HEAD']);
  } catch {
    return map;
  }
  for (const row of parseTabLines(out)) {
    const [mode, type, sha] = row.parts;
    map.set(row.path, { mode, type, sha });
  }
  return map;
}

function readAllIndex(repoRoot) {
  const map = new Map();
  const out = git(repoRoot, ['ls-files', '-s']);
  for (const row of parseTabLines(out)) {
    const [mode, sha, stageText] = row.parts;
    map.set(row.path, { mode, sha, stage: Number(stageText ?? 0) });
  }
  return map;
}

/**
 * 用 blob 身份做精确 rename 检测（不调用 git diff -M）：
 * 目标路径与另一条路径在 HEAD/index/worktree 之间以完全相同的 blob 身份换位时拒绝。
 */
function detectRename(path, { headTree, indexAll, targetIndex, headTarget, worktreeBlobSha }) {
  const idxSha = targetIndex?.stage === 0 ? targetIndex.sha : null;

  // 情况 A：`git mv old -> path` 已暂存：path 在 index 中持有 HEAD 里另一条路径的 blob，
  // 且原路径已不在 index（或 blob 已变）。
  if (idxSha && (!headTarget || headTarget.sha !== idxSha)) {
    for (const [other, headEntry] of headTree) {
      if (other === path || headEntry.sha !== idxSha) continue;
      const otherIndex = indexAll.get(other);
      if (!otherIndex || otherIndex.sha !== idxSha) {
        return { code: 'RENAME_DETECTED', from: other, to: path, basis: 'staged-rename' };
      }
    }
  }

  // 情况 B：操作的是 rename 的旧路径：HEAD 中该路径的 blob 出现在 index 的另一条新路径上。
  if (headTarget && (!targetIndex || targetIndex.sha !== headTarget.sha)) {
    for (const [other, indexEntry] of indexAll) {
      if (other === path || indexEntry.sha !== headTarget.sha) continue;
      const otherHead = headTree.get(other);
      if (!otherHead || otherHead.sha !== headTarget.sha) {
        return { code: 'RENAME_DETECTED', from: path, to: other, basis: 'staged-rename-away' };
      }
    }
  }

  // 情况 C：工作树里 `mv old new`（尚未暂存）：目标工作树字节的 git blob 与 HEAD 中另一条路径相同。
  if (worktreeBlobSha) {
    for (const [other, headEntry] of headTree) {
      if (other === path || headEntry.sha !== worktreeBlobSha) continue;
      return { code: 'RENAME_DETECTED', from: other, to: path, basis: 'worktree-move' };
    }
  }
  return null;
}

function checkEntryKind(entry, label) {
  if (!entry) return;
  if (entry.mode === '120000') {
    throw new UnsupportedPathError('SYMLINK', `${label} 是符号链接(mode 120000)，第一版明确拒绝`);
  }
  if (entry.mode === '160000' || entry.type === 'commit') {
    throw new UnsupportedPathError('GITLINK', `${label} 是 gitlink/子模块(mode 160000)，第一版明确拒绝`);
  }
  if (entry.mode !== '100644' && entry.mode !== '100755') {
    throw new UnsupportedPathError('UNSUPPORTED_MODE', `${label} 使用不支持的模式 ${entry.mode}（仅支持 100644/100755）`);
  }
}

/**
 * 读取并校验一个路径的完整三基底状态。
 * 返回可直接序列化给页面的 state（含 snapshot token）。
 */
export function readState(repoRoot, path) {
  assertSafePath(path);
  const root = resolve(repoRoot);
  const gitDir = getGitDir(root);
  const headCommit = readHeadCommit(root);
  const headEntry = readHeadEntry(root, path);
  const { entries, unmerged } = readIndexEntries(root, path);
  if (unmerged.length > 0 || entries.some((e) => e.stage !== 0)) {
    throw new UnsupportedPathError('UNMERGED_INDEX', `路径 ${path} 存在未合并索引(stage 1/2/3)，请先在仓库中解决冲突`, { unmerged });
  }
  const indexEntry = entries[0] ?? null;
  checkEntryKind(headEntry, 'HEAD 版本');
  checkEntryKind(indexEntry, 'index 版本');

  const worktreePath = join(root, path);
  let worktreeStat = null;
  let worktreeBytes = null;
  let worktreeExists = false;
  try {
    worktreeStat = lstatSync(worktreePath);
    worktreeExists = true;
  } catch (err) {
    if (err.code !== 'ENOENT') throw err;
  }
  if (worktreeExists) {
    if (worktreeStat.isSymbolicLink()) {
      throw new UnsupportedPathError('SYMLINK', `工作树路径 ${path} 是符号链接，第一版明确拒绝`);
    }
    if (!worktreeStat.isFile()) {
      throw new UnsupportedPathError('UNSUPPORTED_PATH_KIND', `工作树路径 ${path} 不是普通文件`);
    }
    worktreeBytes = readFileSync(worktreePath);
  }

  const headBytes = headEntry ? git(root, ['cat-file', 'blob', headEntry.sha], { encoding: 'buffer' }) : null;
  const indexBytes = indexEntry ? git(root, ['cat-file', 'blob', indexEntry.sha], { encoding: 'buffer' }) : null;

  const headText = headBytes ? assertTextBuffer(headBytes, `HEAD:${path}`) : null;
  const indexText = indexBytes ? assertTextBuffer(indexBytes, `index:${path}`) : null;
  const worktreeText = worktreeBytes ? assertTextBuffer(worktreeBytes, `worktree:${path}`) : null;

  const worktreeBlobSha = worktreeBytes ? git(root, ['hash-object', '--no-filters', '--stdin'], {
    encoding: 'utf8', input: worktreeBytes,
  }).trim() : null;

  // rename 拒绝需要全量树/索引身份对照。
  const headTree = readAllHeadTree(root);
  const indexAll = readAllIndex(root);
  const rename = detectRename(path, {
    headTree,
    indexAll,
    targetIndex: indexEntry,
    headTarget: headEntry,
    worktreeBlobSha,
  });
  if (rename) {
    throw new UnsupportedPathError('RENAME_DETECTED',
      `路径 ${path} 疑似 rename（${rename.from} -> ${rename.to}，依据 ${rename.basis}），第一版明确拒绝`, rename);
  }

  const fingerprints = {
    v: 1,
    repo: root,
    gitDir,
    path,
    // HEAD 对象身份（提交 SHA）以及该路径在 HEAD 树中的 blob/模式。
    headCommit,
    headBlob: headEntry?.sha ?? null,
    headMode: headEntry?.mode ?? null,
    // 原 index 内容身份：索引条目 blob SHA + 模式 + 原始字节摘要。
    indexBlob: indexEntry?.sha ?? null,
    indexMode: indexEntry?.mode ?? null,
    indexSha256: indexBytes ? sha256(indexBytes) : null,
    // 工作树内容摘要（磁盘原始字节）。
    worktreeSha256: worktreeBytes ? sha256(worktreeBytes) : null,
    worktreeBlob: worktreeBlobSha,
    worktreeMode: worktreeExists ? (worktreeStat.mode & 0o111 ? '100755' : '100644') : null,
  };

  const snapshot = encodeSnapshot(fingerprints);

  return {
    repoRoot: root,
    gitDir,
    path,
    head: headText,
    index: indexText,
    worktree: worktreeText,
    modes: {
      head: fingerprints.headMode,
      index: fingerprints.indexMode,
      worktree: fingerprints.worktreeMode,
    },
    fingerprints,
    snapshot,
    staged: computeBlocks(headText, indexText),
    remaining: computeBlocks(indexText, worktreeText),
  };
}

export function encodeSnapshot(fp) {
  return Buffer.from(JSON.stringify(fp), 'utf8').toString('base64url');
}

export function decodeSnapshot(token) {
  if (typeof token !== 'string' || token.length === 0) {
    throw new ConflictError('STALE_SNAPSHOT', '缺少选择快照，请重新加载状态');
  }
  let fp;
  try {
    fp = JSON.parse(Buffer.from(token, 'base64url').toString('utf8'));
  } catch {
    throw new ConflictError('STALE_SNAPSHOT', '选择快照无法解析，请重新加载状态');
  }
  if (!fp || fp.v !== 1 || typeof fp.path !== 'string') {
    throw new ConflictError('STALE_SNAPSHOT', '选择快照格式不受支持，请重新加载状态');
  }
  return fp;
}

export function assertSnapshotCurrent(claimed, current) {
  const keys = ['v', 'repo', 'path', 'headCommit', 'headBlob', 'headMode', 'indexBlob', 'indexMode', 'indexSha256', 'worktreeSha256', 'worktreeBlob', 'worktreeMode'];
  for (const key of keys) {
    if (claimed[key] !== current[key]) {
      throw new ConflictError('STALE_SNAPSHOT',
        `选择快照已过期：${key} 已变化（HEAD 对象、原 index 内容或工作树摘要不再匹配），请求被拒绝且索引保持不变`,
        { changedKey: key, claimed: claimed[key], current: current[key] });
    }
  }
}

function resolveNewMode({ direction, state, planIndex }) {
  if (planIndex === null) return null; // 条目将被删除
  if (direction === 'stage') {
    if (state.index !== null) return state.fingerprints.indexMode; // 保留既有 100644/100755
    // index 中原本没有条目（新纳入的文件）：按磁盘可执行位决定模式。
    const st = lstatSync(join(state.repoRoot, state.path));
    if (st.isSymbolicLink()) throw new UnsupportedPathError('SYMLINK', '工作树路径是符号链接');
    return st.mode & 0o111 ? '100755' : '100644';
  }
  // unstage：当前 index 一定持有该条目（除非在撤回“已暂存删除”）。
  if (state.index !== null) return state.fingerprints.indexMode;
  if (state.fingerprints.headMode) return state.fingerprints.headMode; // 撤回暂存删除 -> 恢复 HEAD 模式
  throw new GitStoreError('MODE_UNKNOWN', '无法确定新索引条目的模式');
}

/**
 * 应用一次选择计划：快照重验 -> 真实 index.lock -> 锁内再重验 ->
 * 临时 GIT_INDEX_FILE 候选索引写入单路径 -> 原子 rename 替换。
 */
export function applySelection(repoRoot, path, payload) {
  assertSafePath(path);
  const token = payload?.snapshot ?? payload?.snapshotToken ?? payload?.token;
  const direction = payload?.direction;
  const selectedBlocks = payload?.selectedBlocks ?? payload?.blocks;

  // 1) 无锁读取当前三基底（同时完成全部类型拒绝）。
  const before = readState(repoRoot, path);
  let claimed;
  try {
    claimed = decodeSnapshot(token);
  } catch (err) {
    if (err instanceof ConflictError) err.details = { ...(err.details || {}), freshState: publicState(before) };
    throw err;
  }
  try {
    assertSnapshotCurrent(claimed, before.fingerprints);
  } catch (err) {
    err.details = { ...(err.details || {}), freshState: publicState(before) };
    throw err;
  }

  // 2) 纯函数构造计划（编号针对刚读到的差异，天然与快照同源）。
  const plan = makeStagePlan({
    head: before.head,
    index: before.index,
    worktree: before.worktree,
    direction,
    selectedBlocks,
  });
  if (plan.errors.length > 0) throw new PlanValidationError(plan.errors);

  // 3) 真实索引锁互斥。O_EXCL 创建；已存在说明别的 Git 进程持锁——绝不删除/强抢。
  const gitDir = before.gitDir;
  const indexPath = join(gitDir, 'index');
  const lockPath = join(gitDir, 'index.lock');
  let lockFd = null;
  let lockAcquired = false;
  try {
    try {
      lockFd = openSync(lockPath, 'wx', 0o644);
      lockAcquired = true;
      writeSync(lockFd, `stage-workspace lock pid=${process.pid} at=${new Date().toISOString()}\n`);
    } catch (err) {
      if (err.code === 'EEXIST' || err.code === 'EACCES') {
        throw new LockBusyError(`真实索引锁 ${lockPath} 已存在（另一个 Git 进程可能正在操作）；拒绝强抢或删除该锁`, { lockPath });
      }
      throw err;
    }

    // 4) 锁保护下重验三基底：持锁期间任何合规 Git 索引写者都无法修改 index。
    const underLock = readState(repoRoot, path);
    try {
      assertSnapshotCurrent(claimed, underLock.fingerprints);
    } catch (err) {
      err.details = { ...(err.details || {}), freshState: publicState(underLock) };
      throw err;
    }

    // 5) 准备候选索引（临时 GIT_INDEX_FILE），只改这一个路径。
    const candidate = join(gitDir, `index.stage-${process.pid}-${randomBytes(6).toString('hex')}`);
    try {
      if (existsSync(indexPath)) {
        copyFileSync(indexPath, candidate);
      } else {
        git(repoRoot, ['read-tree', '--empty'], { env: { GIT_INDEX_FILE: candidate } });
      }

      if (plan.index === null) {
        // mode 0 + 全零 SHA：update-index --index-info 删除该路径条目（不碰工作树）。
        const zero = '0000000000000000000000000000000000000000';
        const line = `0 ${zero} 0\t${path}\n`;
        git(repoRoot, ['update-index', '--index-info'], { input: line, env: { GIT_INDEX_FILE: candidate } });
      } else {
        const mode = resolveNewMode({ direction, state: underLock, planIndex: plan.index });
        const blobBuf = Buffer.from(plan.index, 'utf8');
        // --no-filters：原样写入对象，不经过任何 clean filter。
        const blobSha = git(repoRoot, ['hash-object', '-w', '--no-filters', '--stdin'], {
          encoding: 'utf8', input: blobBuf, env: { GIT_INDEX_FILE: candidate },
        }).trim();
        const line = `${mode} ${blobSha} 0\t${path}\n`;
        git(repoRoot, ['update-index', '--index-info'], { input: line, env: { GIT_INDEX_FILE: candidate } });
      }

      // 6) 同目录原子替换真实 index（POSIX rename 原子）。锁文件仍在，临界区结束后由我们释放。
      renameSync(candidate, indexPath);
    } finally {
      rmSync(candidate, { force: true });
      rmSync(`${candidate}.lock`, { force: true });
    }
  } finally {
    if (lockAcquired) {
      if (lockFd !== null) {
        try { closeSync(lockFd); } catch { /* ignore */ }
      }
      try { unlinkSync(lockPath); } catch { /* 只释放自己创建的锁 */ }
    }
  }

  // 7) 从新 index 重新读回全部状态（页面两侧据此重算）。
  const after = readState(repoRoot, path);
  return {
    state: publicState(after),
    applied: {
      direction,
      selectedBlocks,
      index: plan.index,
      stagedCount: plan.staged.length,
      remainingCount: plan.remaining.length,
    },
  };
}

/** 去掉内部字段，返回可序列化的页面状态。 */
export function publicState(state) {
  return {
    repoRoot: state.repoRoot,
    path: state.path,
    head: state.head,
    index: state.index,
    worktree: state.worktree,
    modes: state.modes,
    snapshot: state.snapshot,
    fingerprints: state.fingerprints,
    staged: state.staged,
    remaining: state.remaining,
  };
}

// ---- 夹具仓构建与演示辅助（仅作用于专用演示仓 / 测试自建仓） ----

export function fixtureFromJson(fixture) {
  return {
    path: fixture.path,
    head: fixture.head ?? null,
    index: fixture.index ?? null,
    worktree: fixture.worktree ?? null,
    mode: fixture.mode ?? '100644',
  };
}

function writeSnapshotFile(repoRoot, path, value, mode) {
  const target = join(repoRoot, path);
  if (value === null) {
    rmSync(target, { force: true });
    return;
  }
  writeFileSync(target, Buffer.from(value, 'utf8'));
  if (mode === '100755') chmodSync(target, 0o755);
}

const FIXTURE_GIT_IDENTITY = ['-c', 'user.name=Fixture Workspace', '-c', 'user.email=fixture@example.invalid'];

/**
 * 从 fixtures/staging.json 构造（或重建）演示小仓：
 * HEAD=head 提交；index=index（git add）；磁盘=worktree（不 add）。
 * 返回 true 表示本次新建/重建。
 */
export function resetFixtureRepo(repoRoot, fixture) {
  const spec = fixtureFromJson(fixture);
  rmSync(repoRoot, { recursive: true, force: true });
  mkdirSync(repoRoot, { recursive: true });
  git(repoRoot, ['init', '-q']);

  writeSnapshotFile(repoRoot, spec.path, spec.head, spec.mode);
  if (spec.head !== null) {
    git(repoRoot, ['add', '--', spec.path]);
    git(repoRoot, [...FIXTURE_GIT_IDENTITY, 'commit', '-qm', 'fixture: HEAD snapshot']);
  } else {
    git(repoRoot, [...FIXTURE_GIT_IDENTITY, 'commit', '-qm', 'fixture: empty HEAD', '--allow-empty']);
  }

  writeSnapshotFile(repoRoot, spec.path, spec.index, spec.mode);
  if (spec.index !== null) {
    git(repoRoot, ['add', '--', spec.path]);
  }

  writeSnapshotFile(repoRoot, spec.path, spec.worktree, spec.mode);
  return true;
}

export function ensureFixtureRepo(repoRoot, fixture) {
  if (existsSync(join(repoRoot, '.git'))) return false;
  return resetFixtureRepo(repoRoot, fixture);
}

/**
 * 演示用：模拟“另一个进程”通过真实 git 改变 index（把当前工作树内容 add 进索引）。
 * 与 applySelection 完全独立，走 git 自己的锁。
 */
export function externalProcessIndexChange(repoRoot, path) {
  assertSafePath(path);
  git(repoRoot, ['add', '--', path]);
  return readState(repoRoot, path);
}

// 服务进程内持有 index.lock 的演示锁（模拟另一个持锁进程），30 秒自动释放。
const heldLocks = new Map();
export function holdIndexLock(repoRoot) {
  const gitDir = getGitDir(resolve(repoRoot));
  const lockPath = join(gitDir, 'index.lock');
  let fd;
  try {
    fd = openSync(lockPath, 'wx', 0o644);
  } catch (err) {
    if (err.code === 'EEXIST') throw new LockBusyError('index.lock 已被持有', { lockPath });
    throw err;
  }
  writeSync(fd, `demo holder pid=${process.pid}\n`);
  const timer = setTimeout(() => releaseIndexLock(repoRoot), 30_000);
  if (typeof timer.unref === 'function') timer.unref();
  heldLocks.set(resolve(repoRoot), { fd, lockPath, timer });
  return { lockPath, autoReleaseMs: 30_000 };
}

export function releaseIndexLock(repoRoot) {
  const key = resolve(repoRoot);
  const held = heldLocks.get(key);
  if (!held) return false;
  clearTimeout(held.timer);
  try { closeSync(held.fd); } catch { /* ignore */ }
  try { unlinkSync(held.lockPath); } catch { /* ignore */ }
  heldLocks.delete(key);
  return true;
}

export function gitVersion(repoRoot) {
  try {
    return git(repoRoot || process.cwd(), ['--version']).trim();
  } catch {
    return null;
  }
}

export { gitBlobSha };
