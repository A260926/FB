// 项目模型：追加式事件日志。每个事件记录自己作用后的完整状态快照，
// 序列化后可重放（replay）以复现每一次扰动；撤销也是事件（截断到被撤销操作之前）。

import { SPECIES, amountsFromExtents, invariants } from './chemistry.js';
import { solveEquilibrium } from './solver.js';

export const PROJECT_VERSION = 1;

const isNum = (x) => typeof x === 'number' && Number.isFinite(x);

export function validateSetup(setup) {
  const errs = [];
  for (const s of SPECIES) {
    if (!isNum(setup?.n0?.[s]) || setup.n0[s] < 0) errs.push(`初始摩尔数 ${s} 必须是非负有限数`);
  }
  if (!isNum(setup?.V) || setup.V <= 0) errs.push('容积 V 必须为正');
  if (!isNum(setup?.K1) || setup.K1 <= 0) errs.push('K1 必须为正');
  if (!isNum(setup?.K2) || setup.K2 <= 0) errs.push('K2 必须为正');
  return errs;
}

// 由 (anchor, V, K1, K2, xi) 派生出完整状态（当前摩尔数、守恒量）。
export function deriveState(s) {
  const n = amountsFromExtents(s.anchor, s.xi);
  return { ...s, n, totals: invariants(n) };
}

function snapshotOf(s) {
  return {
    anchor: { ...s.anchor },
    V: s.V,
    K1: s.K1,
    K2: s.K2,
    xi: [...s.xi],
  };
}

export function createProject(setup, title = '未命名项目') {
  const errs = validateSetup(setup);
  if (errs.length) throw new Error('初始设定无效：' + errs.join('；'));
  const project = { version: PROJECT_VERSION, title, events: [] };
  const state = { anchor: { ...setup.n0 }, V: setup.V, K1: setup.K1, K2: setup.K2, xi: [0, 0] };
  project.events.push({ id: nextId(project), type: 'setup', setup: { n0: { ...setup.n0 }, V: setup.V, K1: setup.K1, K2: setup.K2 }, state: snapshotOf(state) });
  return project;
}

function nextId(project) {
  return 'e' + (project.events.length + 1);
}

// 折叠事件日志：undo 事件把目标事件及其后所有事件移出活动序列。
export function activeEvents(project) {
  const active = [];
  for (const ev of project.events) {
    if (ev.type === 'undo') {
      const idx = active.findIndex((e) => e.id === ev.target);
      if (idx === -1) throw new Error(`undo 事件指向不存在的目标 ${ev.target}`);
      active.splice(idx); // 目标及其后事件全部失效
    } else {
      active.push(ev);
    }
  }
  return active;
}

// 当前状态 = 活动序列最后一个事件记录的状态（重放验证保证其与重算一致）。
export function currentState(project) {
  const active = activeEvents(project);
  return deriveState(active[active.length - 1].state);
}

function pushEvent(project, ev) {
  ev.id = nextId(project);
  project.events.push(ev);
  return ev;
}

// 求解平衡：从当前真实物质量出发（xi 作为起点，若在可行域内部）。
// 只有 converged / boundary 才会写入事件；failed / degenerate 仅返回报告供界面展示。
export function applySolve(project, opts = {}) {
  const cur = currentState(project);
  const report = solveEquilibrium(cur.anchor, cur.V, cur.K1, cur.K2, { ...opts, startXi: cur.xi });
  if (report.status !== 'converged' && report.status !== 'boundary') {
    return { event: null, report };
  }
  const state = { anchor: cur.anchor, V: cur.V, K1: cur.K1, K2: cur.K2, xi: [...report.xi] };
  const event = pushEvent(project, {
    type: 'solve',
    state: snapshotOf(state),
    report: {
      status: report.status,
      iterations: report.iterations,
      residuals: report.residuals,
      nearBoundary: report.nearBoundary,
      message: report.message,
      steps: report.steps,
    },
  });
  return { event, report };
}

// 稀释：加入 deltaV 的溶剂，各物种物质的量不变，容积增大，锚点重置为当前真实物质量。
export function applyDilute(project, deltaV) {
  if (!isNum(deltaV) || deltaV <= 0) throw new Error('稀释体积必须是正数');
  const cur = currentState(project);
  const before = snapshotOf(cur);
  const state = { anchor: { ...cur.n }, V: cur.V + deltaV, K1: cur.K1, K2: cur.K2, xi: [0, 0] };
  const event = pushEvent(project, { type: 'dilute', deltaV, before, state: snapshotOf(state) });
  return { event };
}

// 补料：向体系补加 delta mol 的某个物种，锚点重置为补料后的真实物质量。
export function applyFeed(project, species, delta) {
  if (!SPECIES.includes(species)) throw new Error('未知物种 ' + species);
  if (!isNum(delta) || delta <= 0) throw new Error('补料量必须是正数');
  const cur = currentState(project);
  const before = snapshotOf(cur);
  const anchor = { ...cur.n };
  anchor[species] += delta;
  const state = { anchor, V: cur.V, K1: cur.K1, K2: cur.K2, xi: [0, 0] };
  const event = pushEvent(project, { type: 'feed', species, delta, before, state: snapshotOf(state) });
  return { event };
}

// 撤销最近一次扰动（补料或稀释）：追加 undo 事件，恢复那次操作前的总量与状态。
// 返回 undo 事件；若没有可撤销的扰动则返回 null。
export function undoLastPerturbation(project) {
  const active = activeEvents(project);
  for (let i = active.length - 1; i >= 0; i--) {
    if (active[i].type === 'feed' || active[i].type === 'dilute') {
      const target = active[i];
      // 恢复"那次操作前"的总量：活动序列中目标事件的前一个事件所记录的状态。
      const restored = active[i - 1].state;
      return pushEvent(project, {
        type: 'undo',
        target: target.id,
        removedCount: active.length - i,
        restoredState: snapshotOf(restored),
      });
    }
  }
  return null;
}

export function serializeProject(project) {
  return JSON.stringify(project, null, 2);
}

// 解析并校验项目文件；不重新计算，只保证结构完整（重放验证由 replayProject 负责）。
export function parseProject(json) {
  const p = typeof json === 'string' ? JSON.parse(json) : json;
  if (!p || p.version !== PROJECT_VERSION) throw new Error('项目版本不受支持');
  if (!Array.isArray(p.events) || p.events.length === 0) throw new Error('项目缺少事件日志');
  if (p.events[0].type !== 'setup') throw new Error('事件日志必须以 setup 开始');
  const ids = new Set();
  for (const ev of p.events) {
    if (!ev.id || ids.has(ev.id)) throw new Error('事件 id 缺失或重复');
    ids.add(ev.id);
    if (!ev.state && ev.type !== 'undo') throw new Error(`事件 ${ev.id} 缺少状态快照`);
  }
  for (const ev of p.events) {
    if (ev.type === 'undo' && !ids.has(ev.target)) throw new Error(`undo 事件 ${ev.id} 指向未知目标`);
  }
  return p;
}

const closeEnough = (a, b, tol = 1e-9) =>
  Math.abs(a - b) <= tol * Math.max(1, Math.abs(a), Math.abs(b));

function statesEqual(s1, s2) {
  for (const sp of SPECIES) {
    if (!closeEnough(s1.anchor[sp], s2.anchor[sp])) return false;
    if (!closeEnough(s1.n[sp], s2.n[sp])) return false;
  }
  if (!closeEnough(s1.V, s2.V) || !closeEnough(s1.K1, s2.K1) || !closeEnough(s1.K2, s2.K2)) return false;
  if (!closeEnough(s1.xi[0], s2.xi[0]) || !closeEnough(s1.xi[1], s2.xi[1])) return false;
  if (!closeEnough(s1.totals.T1, s2.totals.T1) || !closeEnough(s1.totals.T2, s2.totals.T2)) return false;
  return true;
}

// 重放：从 setup 出发重新执行每个事件（solve 事件会重新调用求解器），
// 并与事件里记录的快照逐一比对——保存的项目因此能复现每一次扰动。
export function replayProject(project, { verify = true } = {}) {
  const states = new Map(); // 事件 id → 重算状态
  const mismatches = [];
  const active = [];
  let cur = null;

  const check = (ev) => {
    states.set(ev.id, cur);
    if (verify && ev.state && !statesEqual(deriveState(ev.state), cur)) {
      mismatches.push({ eventId: ev.id, type: ev.type, recorded: deriveState(ev.state), recomputed: cur });
    }
  };

  for (const ev of project.events) {
    if (ev.type === 'undo') {
      const idx = active.findIndex((e) => e.id === ev.target);
      if (idx === -1) throw new Error(`undo 事件指向不存在的目标 ${ev.target}`);
      active.splice(idx);
      const last = active[active.length - 1];
      cur = states.get(last.id);
      if (verify && ev.restoredState && !statesEqual(deriveState(ev.restoredState), cur)) {
        mismatches.push({ eventId: ev.id, type: 'undo', recorded: deriveState(ev.restoredState), recomputed: cur });
      }
      continue;
    }
    if (ev.type === 'setup') {
      cur = deriveState({ anchor: { ...ev.setup.n0 }, V: ev.setup.V, K1: ev.setup.K1, K2: ev.setup.K2, xi: [0, 0] });
    } else if (ev.type === 'solve') {
      const report = solveEquilibrium(cur.anchor, cur.V, cur.K1, cur.K2, { startXi: cur.xi });
      if (report.status !== 'converged' && report.status !== 'boundary') {
        throw new Error(`重放 solve 事件 ${ev.id} 时求解失败（${report.status}）`);
      }
      cur = deriveState({ anchor: cur.anchor, V: cur.V, K1: cur.K1, K2: cur.K2, xi: [...report.xi] });
    } else if (ev.type === 'dilute') {
      cur = deriveState({ anchor: { ...cur.n }, V: cur.V + ev.deltaV, K1: cur.K1, K2: cur.K2, xi: [0, 0] });
    } else if (ev.type === 'feed') {
      const anchor = { ...cur.n };
      anchor[ev.species] += ev.delta;
      cur = deriveState({ anchor, V: cur.V, K1: cur.K1, K2: cur.K2, xi: [0, 0] });
    } else {
      throw new Error('未知事件类型 ' + ev.type);
    }
    active.push(ev);
    check(ev);
  }
  return { ok: mismatches.length === 0, mismatches, states, final: cur };
}
