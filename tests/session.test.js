import test from 'node:test';
import assert from 'node:assert/strict';
import {
  DEFAULT_SESSION_PARAMS,
  createSession,
  currentStageSummary,
  hasNext,
  resetSweep,
  showAll,
  start,
  stepBack,
  stepForward,
  updateDraft,
} from '../src/session.js';
import { solve } from '../src/core.js';

test('默认会话可直接开始，展示第一级', () => {
  const session = createSession();
  assert.equal(session.running, true);
  assert.equal(session.stage, 1);
  assert.equal(session.plan.status, 'completed');
});

test('无效组成顺序阻止启动且不产生方案', () => {
  const session = createSession({ ...DEFAULT_SESSION_PARAMS, xD: 0.35 });
  assert.equal(session.running, false);
  assert.equal(session.plan, null);
  assert.match(session.message, /校验/);
});

test('拖动参数保留上一组已启动方案作对照', () => {
  let session = createSession();
  const firstPlan = session.plan;
  const firstStages = firstPlan.points.length;
  session = updateDraft(session, { R: 2.4 });
  assert.equal(session.plan, firstPlan, '未启动前仍显示旧方案');
  assert.equal(session.previous, null);
  session = start(session);
  assert.equal(session.previous, firstPlan);
  assert.equal(session.previous.points.length, firstStages);
  assert.notEqual(session.previous, session.plan);
  assert.equal(session.stage, 1);
  assert.ok(session.plan.points.length >= 1);
});

test('无效顺序的编辑不覆盖正在展示的方案', () => {
  let session = createSession();
  const previousPlan = session.plan;
  session = updateDraft(session, { xD: 0.3 });
  assert.equal(session.plan, previousPlan);
  assert.equal(session.running, true);
  assert.match(session.message, /无效/);
  assert.equal(session.validation.valid, false);
});

test('前进与回退逐级移动，不越过两端', () => {
  let session = createSession();
  assert.equal(session.stage, 1);
  session = stepForward(session);
  assert.equal(session.stage, 2);
  session = stepBack(session);
  assert.equal(session.stage, 1);
  session = stepBack(session);
  assert.equal(session.stage, 1);
  session = showAll(session);
  assert.equal(session.stage, session.plan.points.length);
  assert.equal(hasNext(session), false);
  const stillLast = session;
  session = stepForward(stillLast);
  assert.equal(session.stage, stillLast.plan.points.length);
  session = resetSweep(session);
  assert.equal(session.stage, 1);
});

test('最后一级才附带终止原因，中间级没有', () => {
  let session = createSession();
  assert.equal(currentStageSummary(session).isLast, false);
  session = showAll(session);
  const last = currentStageSummary(session);
  assert.equal(last.isLast, true);
  assert.equal(last.termination.code, 'completed');
  assert.match(last.termination.title, /理论级/);
});

test('夹点方案展示到夹点，并明确不给出板数', () => {
  const probe = solve(DEFAULT_SESSION_PARAMS);
  const session = createSession({ ...DEFAULT_SESSION_PARAMS, R: probe.rMin * 0.999 });
  assert.equal(session.running, true);
  assert.equal(session.plan.status, 'pinch');
  assert.equal(session.plan.stageCount, null);
  const all = showAll(session);
  const summary = currentStageSummary(all);
  assert.equal(summary.termination.code, 'pinch');
  assert.match(summary.termination.title, /有限级/);
  assert.ok(summary.stage < 600, '夹点应在循环上限前识别');
});

test('参数拖动过程中的中间更正可以重新启动', () => {
  let session = createSession();
  session = updateDraft(session, { xB: 0.55, xF: 0.4 });
  assert.equal(session.validation.valid, false);
  session = updateDraft(session, { xB: 0.08, xF: 0.4 });
  assert.equal(session.validation.valid, true);
  const restarted = start(session);
  assert.equal(restarted.running, true);
  assert.equal(restarted.previous.points.length, session.plan.points.length);
});

test('无效顺序时调用 start 不会破坏上一方案', () => {
  let session = createSession();
  const plan = session.plan;
  session = updateDraft(session, { xD: 0.35 });
  const attempted = start(session);
  assert.equal(attempted.running, true);
  assert.equal(attempted.plan, plan);
  assert.match(attempted.message, /阻止启动/);
  assert.equal(attempted.validation.valid, false);
});

test('参数不变时重新启动不重置进度也不生成对照', () => {
  let session = createSession();
  session = { ...session, stage: 3 };
  const before = session.plan;
  session = updateDraft(session, {});
  const restarted = start(session);
  assert.equal(restarted.stage, 3);
  assert.equal(restarted.plan, before);
  assert.equal(restarted.previous, null);
});
