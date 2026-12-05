// 端到端流程冒烟：模拟前端 app.mjs 的完整交互序列——
// 两方案同步推进 → 切手动直接改输出 → 切回自动 → 在线改采样周期，
// 断言全程无 NaN、切换零跳变、两方案时刻对齐。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Simulator } from '../src/simulator.mjs';
import { DEFAULT_PID_A, DEFAULT_PID_B } from '../src/defaults.mjs';

test('完整交互流程：同步推进 / 手自动切换 / 周期变更，全程连续且无 NaN', () => {
  const A = new Simulator({ ...DEFAULT_PID_A }, { sp: 45 });
  const B = new Simulator({ ...DEFAULT_PID_B }, { sp: 45 });

  for (let k = 0; k < 40; k++) { A.step(); B.step(); }
  assert.equal(A.t, B.t, '两方案仿真时刻对齐');

  // 切手动并直接指定输出
  A.enterManual();
  B.enterManual();
  A.setManualOutput(0.3);
  B.setManualOutput(0.3);
  for (let k = 0; k < 8; k++) { A.step(); B.step(); }
  const uBeforeA = A.latest().u;
  const uBeforeB = B.latest().u;
  assert.equal(uBeforeA, 0.3);
  assert.equal(uBeforeB, 0.3);

  // 切回自动：两方案均零跳变
  A.enterAuto();
  B.enterAuto();
  const cA = A.step();
  const cB = B.step();
  assert.equal(Math.abs(cA.u - uBeforeA), 0);
  assert.equal(Math.abs(cB.u - uBeforeB), 0);

  // 在线改采样周期（不重置状态），继续推进
  A.setDt(1);
  B.setDt(1);
  for (let k = 0; k < 20; k++) { A.step(); B.step(); }

  for (const p of [...A.history, ...B.history]) {
    assert.ok(
      Number.isFinite(p.t) && Number.isFinite(p.y) && Number.isFinite(p.u)
      && Number.isFinite(p.i) && Number.isFinite(p.p) && Number.isFinite(p.d),
      '历史点全部为有限数',
    );
  }
  assert.equal(A.t, B.t);
  assert.ok(A.y > 20 && B.y > 20, '对象持续响应');
});
