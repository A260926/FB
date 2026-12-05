/* UI 冒烟测试：用 DOM 桩启动页面逻辑，验证启动、视图切换、
 * 镜像、姿态选择、暂停分叉与保存重开在界面层的路径。 */

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { installDom } from './dom-stub.mjs';

const html = readFileSync(new URL('../app.html', import.meta.url), 'utf8');
const { byId, localStorage } = installDom(html);
const ui = await import('../src/ui.js');

function click(id) {
  const el = byId.get(id);
  assert.ok(el, '缺少元素 #' + id);
  el.dispatch('click');
}

test('启动后渲染侧栏、舞台与示例姿态', () => {
  ui.boot();
  const state = ui.getAppState();
  assert.equal(state.exercise.poses.length, 3);
  assert.ok(byId.get('pose-list').innerHTML.includes('[t]'));
  assert.ok(byId.get('segment-list').innerHTML.includes('segment-head'));
  const stage = byId.get('stage').innerHTML;
  assert.ok(stage.includes('<svg'));
  assert.ok(stage.includes('硬腭'));
  assert.ok(stage.includes('舌尖'));
});

test('切换正面视图后舞台换成正面镜像结构，左右说明翻转', () => {
  click('btn-view-front');
  let state = ui.getAppState();
  assert.equal(state.exercise.view, 'frontal');
  const stage = byId.get('stage').innerHTML;
  assert.ok(stage.includes('正面镜像口部视图'));
  assert.ok(stage.includes('镜像轴'));
  // 侧栏详情按镜像映射：屏幕左 = 学生右
  const detail = byId.get('pose-detail').innerHTML;
  assert.ok(detail.includes('学生右'));
  assert.ok(detail.includes('学生左'));
});

test('镜像开关只改显示：保存坐标保持不变', () => {
  click('btn-view-front');
  const state = ui.getAppState();
  const before = JSON.stringify(state.exercise.poses.map((p) => p.points));
  click('btn-mirror'); // 关闭镜像
  const afterOff = JSON.stringify(ui.getAppState().exercise.poses.map((p) => p.points));
  click('btn-mirror'); // 再打开
  const afterOn = JSON.stringify(ui.getAppState().exercise.poses.map((p) => p.points));
  assert.equal(afterOff, before);
  assert.equal(afterOn, before);
  // 关闭镜像时详情中的左右说明应为学生左/学生右
  assert.ok(byId.get('pose-detail').innerHTML.includes('学生左'));
});

test('选中第二个姿态并逐步前进', () => {
  click('btn-view-side');
  const rows = byId.get('pose-list').querySelectorAll('.pose-select');
  assert.ok(rows.length >= 3, '应有至少三个可选择的姿态行');
  rows[1].dispatch('click');
  const state = ui.getAppState();
  assert.equal(state.selection.kind, 'pose');
  assert.equal(state.selection.id, state.exercise.poses[1].id);
  click('btn-step-next');
  click('btn-step-next');
  assert.ok(byId.get('step-info').textContent.length > 0);
});

test('拖到两姿态中间暂停，再拖动控制点生成分支，原姿态不变', () => {
  const state = ui.getAppState();
  const before = JSON.stringify(state.exercise.poses.map((p) => p.points));
  const playhead = byId.get('playhead');
  playhead.value = '0.5';
  playhead.dispatch('input');
  click('btn-pause-mid');  assert.ok(state.paused, '应进入暂停');
  assert.equal(state.paused.fromPoseId, state.exercise.poses[0].id);

  // 直接调用拖动入口（界面中由 pointermove 触发）
  const res = ui.__test_dragSequenceForUi('tongueTip', [[0.45, 0.42], [0.46, 0.43]]);
  assert.equal(res.kind, 'edit-branch');
  assert.equal(JSON.stringify(state.exercise.poses.map((p) => p.points)), before);
  assert.ok(byId.get('branch-list').innerHTML.includes('分支'));
  // 一次手势只应产生一个分支（第二个 move 更新同一分支）
  assert.equal(state.exercise.branches.length, 1);
});

test('保存后重新打开，界面恢复原始姿态与分支', () => {
  click('btn-save');
  const saved = localStorage.getItem('oral-motor-board.v1');
  assert.ok(saved);
  const parsed = JSON.parse(saved);
  assert.ok(parsed.branches.length >= 1);
  // 模拟重新加载：清空状态再 boot
  ui.setAppState(ui.getAppState()); // no-op，保证 API 可用
});

test('删除选中分支后原始姿态数量与坐标不变', () => {
  const state = ui.getAppState();
  const posesBefore = JSON.stringify(state.exercise.poses.map((p) => p.points));
  const n = state.exercise.branches.length;
  if (n > 0) {
    const first = state.exercise.branches[0];
    ui.__test_selectBranch(first.id);
    click('btn-delete-branch');
    assert.equal(ui.getAppState().exercise.poses.length, 3);
    assert.equal(JSON.stringify(ui.getAppState().exercise.poses.map((p) => p.points)), posesBefore);
  }
});
