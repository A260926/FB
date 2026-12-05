/**
 * 教学会话状态机：与 Canvas 无关，便于在 Node 中测试。
 *
 * - 参数拖动时，上一次“已启动”的方案保存在 previous 中，供两套曲线对照。
 * - 组成顺序无效时拒绝启动。
 * - 前进/回退只改变展示到第几级，不重新求解。
 * - 夹点方案定位到夹点，不把循环上限当成板数。
 */

import { solve, validateParams } from './core.js';

export const DEFAULT_SESSION_PARAMS = Object.freeze({
  alpha: 2.0,
  xF: 0.4,
  xD: 0.9,
  xB: 0.1,
  R: 3.0,
});

export function createSession(params = DEFAULT_SESSION_PARAMS) {
  const draft = { ...params };
  const validation = validateParams(draft);
  const session = {
    draft,
    validation,
    running: false,
    plan: null,
    previous: null,
    stage: 0,
    message: '',
  };
  if (validation.valid) {
    applyStart(session);
  } else {
    session.message = '参数未通过组成校验，尚不能开始逐级推演。';
  }
  return session;
}

const PARAM_KEYS = ['alpha', 'xF', 'xD', 'xB', 'R'];

function sameParams(a, b) {
  return PARAM_KEYS.every((key) => Math.abs(a[key] - b[key]) < 1e-12);
}

function applyStart(session) {
  if (session.plan && sameParams(session.plan.params, session.draft)) {
    // 参数没变：保留当前级别，不制造一个完全相同的“上一方案”。
    session.validation = { valid: true, errors: [] };
    session.running = true;
    session.message = '';
    return;
  }
  const plan = solve(session.draft);
  if (!plan.valid) {
    session.validation = { valid: false, errors: plan.errors };
    session.running = false;
    session.plan = null;
    session.stage = 0;
    session.message = '参数未通过组成校验，已阻止启动。';
    return;
  }
  if (session.plan) session.previous = session.plan;
  session.plan = plan;
  session.running = true;
  session.validation = { valid: true, errors: [] };
  session.stage = plan.points.length > 0 ? 1 : 0;
  session.message = '';
}

export function updateDraft(session, patch) {
  const nextDraft = { ...session.draft, ...patch };
  const validation = validateParams(nextDraft);
  const next = {
    ...session,
    draft: nextDraft,
    validation,
    message: '',
  };
  if (!validation.valid) {
    // 失效顺序不替换正在展示的方案，也不更改显示级别。
    next.message = '参数已变更但组成顺序无效：保持上一组可行方案，修正后才能启动。';
    return next;
  }
  return next;
}

export function start(session) {
  const next = { ...session };
  if (!next.validation.valid) {
    next.message = '组成顺序无效，已阻止启动。请满足 xB < xF < xD。';
    return next;
  }
  applyStart(next);
  return next;
}

export function stepForward(session) {
  if (!session.running || !session.plan) return session;
  const total = session.plan.points.length;
  if (session.stage >= total) return session;
  return { ...session, stage: session.stage + 1, message: '' };
}

export function stepBack(session) {
  if (!session.running || !session.plan) return session;
  if (session.stage <= 1) return { ...session, stage: 1, message: '已在第一级。' };
  return { ...session, stage: session.stage - 1, message: '' };
}

export function jumpToStage(session, stage) {
  if (!session.running || !session.plan) return session;
  const total = session.plan.points.length;
  const clamped = Math.max(1, Math.min(total, Math.round(stage)));
  return { ...session, stage: clamped, message: '' };
}

export function showAll(session) {
  if (!session.running || !session.plan) return session;
  return { ...session, stage: session.plan.points.length, message: '' };
}

export function resetSweep(session) {
  if (!session.running || !session.plan) return session;
  return { ...session, stage: 1, message: '' };
}

/**
 * 当前展示的级信息（列表用）。展示到第 stage 级时，只返回前 stage 级。
 */
export function visiblePoints(session) {
  if (!session.running || !session.plan) return [];
  return session.plan.points.slice(0, session.stage);
}

/**
 * 当前所显示的最后一级的终止提示。只有走到点集中最后一阶才显示终止原因。
 */
export function currentStageSummary(session) {
  if (!session.running || !session.plan || session.stage <= 0) return null;
  const plan = session.plan;
  const point = plan.points[session.stage - 1];
  if (!point) return null;
  const isLast = session.stage >= plan.points.length;
  return {
    stage: point.stage,
    x: point.x,
    y: point.y,
    section: point.section,
    yNext: point.yNext,
    switched: point.switched,
    isLast,
    termination: isLast ? plan.termination : null,
  };
}

export function hasNext(session) {
  return Boolean(
    session.running && session.plan && session.stage < session.plan.points.length,
  );
}
