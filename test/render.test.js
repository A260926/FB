// 渲染层冒烟：对三份材料的每一个播放位置生成讲解/表格 HTML，
// 保证模板没有 undefined/[object Object]，且 max 折点步骤确实展示双分支。
import test from 'node:test';
import assert from 'node:assert/strict';
import { computeRun, fmt, TIE_POLICIES } from '../src/ad.js';
import { PRESETS, buildPreset } from '../src/presets.js';
import { renderExplain, renderAdjTable, currentStep } from '../src/explain.js';

const BAD = ['undefined', '[object Object]', 'NaN'];

function assertCleanHtml(html, context) {
  for (const bad of BAD) {
    assert.ok(!html.includes(bad), `${context} 的 HTML 含非法片段 "${bad}"`);
  }
}

for (const preset of PRESETS) {
  test(`渲染冒烟：${preset.id} 全部步骤与游标位置`, () => {
    for (const policy of TIE_POLICIES.map((p) => p.id)) {
      const run = computeRun(buildPreset(preset.id), { tiePolicy: policy });
      // 初始介绍页
      let html = renderExplain(run, { pos: 0, bpos: 0 });
      assertCleanHtml(html, `${preset.id}/${policy}/intro`);
      assert.ok(html.includes('单步'));

      // 每个前向位置
      for (let pos = 1; pos <= run.fsteps.length; pos += 1) {
        html = renderExplain(run, { pos, bpos: 0 });
        assertCleanHtml(html, `${preset.id}/${policy}/f${pos}`);
        const cur = currentStep(run, { pos, bpos: 0 });
        assert.equal(cur.phase, 'forward');
        assert.ok(html.includes('前向'));
      }
      // 每个反向位置（先走完前向）
      for (let bpos = 1; bpos <= run.bsteps.length; bpos += 1) {
        const cursor = { pos: run.fsteps.length, bpos };
        html = renderExplain(run, cursor);
        assertCleanHtml(html, `${preset.id}/${policy}/b${bpos}`);
        const cur = currentStep(run, cursor);
        assert.equal(cur.phase, 'backward');
        assert.ok(html.includes('反向'), '反向卡应有阶段标识');
        assert.ok(html.includes('到达伴随'), '反向卡应展示上游伴随 g');
      }

      const table = renderAdjTable(run, null);
      assertCleanHtml(table, `${preset.id}/${policy}/table`);
      assert.ok(table.includes('伴随'));
    }
  });
}

test('分段函数折点反向步骤的讲解包含不可导、左右分支与策略', () => {
  const run = computeRun(buildPreset('piecewise'), { tiePolicy: 'average' });
  const tieStepIndex = run.bsteps.findIndex((s) => s.tie);
  assert.ok(tieStepIndex >= 0, '应存在带 tie 的反向步');
  const html = renderExplain(run, { pos: run.fsteps.length, bpos: tieStepIndex + 1 });
  assert.ok(html.includes('不可导'));
  assert.ok(html.includes('左分支'));
  assert.ok(html.includes('右分支'));
  assert.ok(html.includes('次梯度'));
  assert.ok(html.includes('0.5'));
  // 伴随表也带折点标记
  const table = renderAdjTable(run, 'p_pw_m');
  assert.ok(table.includes('max 折点·不可导'));
});

test('共享材料的反传讲解包含累加提示', () => {
  const run = computeRun(buildPreset('shared'));
  // f 是最后一个拓扑节点，对应反向第一步
  const html = renderExplain(run, { pos: run.fsteps.length, bpos: 1 });
  assert.ok(html.includes('共享节点累加'));
  assert.ok(html.includes('2 条边'));
});

test('双输出材料的介绍页展示两个权重种子与 L', () => {
  const run = computeRun(buildPreset('dual'));
  const html = renderExplain(run, { pos: 0, bpos: 0 });
  // 目标卡按 L = 1·y₁ + 2·y₂ 渲染两个加权项与 L 数值
  assert.ok(html.includes('>1</span>·'), '应包含权重 1 的加权项');
  assert.ok(html.includes('>2</span>·'), '应包含权重 2 的加权项');
  assert.ok(html.includes('y₁'));
  assert.ok(html.includes('y₂'));
  assert.ok(html.includes(fmt(run.L)), '应展示 L 的数值');
  assert.ok(html.includes('向量-雅可比积'));
});
