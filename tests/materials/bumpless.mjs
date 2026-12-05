// 材料二：手动 / 自动无扰切换
//
// 场景：自动运行一段后切手动，直接改变执行器输出，再切回自动。
// 切回瞬间按 I = u − Kp·e − D（此刻 D=0）反算积分状态，
// 断言切换前后执行器输出完全相等（无跳变），并与 fixtures/sample.json
// 的公开约定数值一致。
//
// 本模块同时运行于浏览器与 Node，fixture 对象由调用方注入
// （Node 侧读文件，浏览器侧 fetch /sample.json）。

import { Simulator } from '../../src/simulator.mjs';
import { DEFAULT_PID_A } from '../../src/defaults.mjs';

export const meta = {
  id: 'manual-auto-bumpless',
  title: '材料二 · 手自动切换',
  desc: '自动运行 → 手动直接改变输出 → 切回自动，检查切换拍输出连续性与积分反算。',
  checks: [
    '切手动当拍输出保持切换前的值',
    '手动期间输出可被直接指定，积分冻结',
    '切回自动当拍输出与手动输出完全相等（无跳变）',
    '反算积分满足 fixtures 公开约定：I = u − Kp·e − D',
  ],
};

export function run(fixture) {
  const sim = new Simulator({ ...DEFAULT_PID_A }, { sp: 50 });
  const events = [];

  // 1) 自动运行 20 拍
  for (let k = 0; k < 20; k++) sim.step();
  const autoBefore = sim.latest();

  // 2) 切手动：当拍输出应保持
  sim.enterManual();
  const manualEnter = sim.step();
  events.push({ t: sim.t, type: '切手动' });

  // 3) 手动把输出调到 fixture 约定值，保持 10 拍；期间积分冻结
  const frozenI = sim.pid.I;
  sim.setManualOutput(fixture.manualOutput);
  for (let k = 0; k < 10; k++) sim.step();
  const manualLast = sim.latest();

  // 4) 构造 fixture 约定工况：使比例项恰为 fixture.proportionalTerm。
  //    e = Pterm/Kp，于是 SP = PV + e，反算 I = u − Kp·e − D。
  const pvAtSwitch = sim.y;
  const eConstruct = fixture.proportionalTerm / sim.pid.params.kp;
  sim.setSp(pvAtSwitch + eConstruct);
  const spAtSwitch = sim.sp;
  const actualI = sim.pid.enterAuto(spAtSwitch, pvAtSwitch);
  const backAuto = sim.step();
  events.push({ t: sim.t, type: '切回自动' });

  // fixture 公开约定：I = u − Kp·e − D（切换瞬间 D=0）
  const eNow = spAtSwitch - pvAtSwitch;
  const pTerm = sim.pid.params.kp * eNow;
  const expectedI = fixture.manualOutput - pTerm - fixture.derivativeTerm;
  const fixtureCheck = {
    manualOutput: fixture.manualOutput,
    pTerm,
    dTerm: fixture.derivativeTerm,
    expectedIntegralOnAuto: fixture.expectedIntegralOnAuto,
    actualI,
    matchesFormula: Math.abs(expectedI - actualI) < 1e-12,
    matchesFixtureValue: Math.abs(actualI - fixture.expectedIntegralOnAuto) < 1e-12,
  };

  return {
    meta,
    events,
    points: sim.history,
    summary: [
      `切手动前 u=${fmt(autoBefore.u)}，切手动当拍 u=${fmt(manualEnter.u)}`,
      `手动末 u=${fmt(manualLast.u)}，切回自动当拍 u=${fmt(backAuto.u)}（跳变 ${fmt(Math.abs(backAuto.u - manualLast.u))}）`,
      `反算 I=${fmt(actualI)} = fixture 约定 ${fmt(fixture.expectedIntegralOnAuto)}；手动期间积分冻结于 ${fmt(frozenI)}`,
    ],
    metrics: {
      jumpOnEnterManual: Math.abs(manualEnter.u - autoBefore.u),
      jumpOnEnterAuto: Math.abs(backAuto.u - manualLast.u),
      outputBefore: autoBefore.u,
      manualOutput: manualLast.u,
      outputAfter: backAuto.u,
      integralBackCalc: actualI,
      integralFrozenValue: frozenI,
      // 手动区段（切手动到切回自动之间）所有历史点的积分分量
      manualIntegralValues: sim.history
        .filter((p) => p.mode === 'manual')
        .map((p) => p.i),
      fixtureCheck,
    },
  };
}

function fmt(v) {
  return Number(v).toFixed(4);
}
