// 核心算法单元测试：延时队列、FOPDT 对象、PID 抗饱和/无扰切换/微分作用、
// 采样周期变更与播放时钟。材料级端到端断言见 materials.test.mjs。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { DelayQueue } from '../src/delay-queue.mjs';
import { FopdtPlant } from '../src/plant.mjs';
import { PID } from '../src/pid.mjs';
import { Simulator } from '../src/simulator.mjs';
import { PlaybackClock } from '../src/clock.mjs';
import { MODEL, DEFAULT_PID_A, DEFAULT_PID_B } from '../src/defaults.mjs';

test('DelayQueue 按真实时间戳取回 θ 秒前的值，与写入节奏无关', () => {
  const q = new DelayQueue(2);
  q.push(0, 10);
  assert.equal(q.at(1, -1), -1, '滞后未填满时返回初始值');
  q.push(0.5, 11);
  q.push(1.5, 12);
  assert.equal(q.at(2.0, -1), 10, 't=2 生效 t=0 的值');
  assert.equal(q.at(2.4, -1), 10, 't=2.4 仍生效 t=0 的值');
  q.push(2.0, 13);
  assert.equal(q.at(2.5, -1), 11, 't=2.5 生效 t=0.5 的值');
  q.push(3.0, 14);
  q.push(4.25, 15);
  assert.equal(q.at(6.25, -1), 15, '不规则节奏下仍按时间取回');
  assert.throws(() => q.push(1.0, 9), /单调递增/);
});

test('FOPDT 稳态增益与采样周期无关（ZOH 精确离散）', () => {
  const settle = (dt) => {
    const plant = new FopdtPlant(MODEL);
    const n = Math.ceil(200 / dt); // 统一跑 200s = 20τ
    for (let k = 0; k < n; k++) plant.step(dt, 0.3);
    return plant.y;
  };
  for (const dt of [0.25, 0.5, 1]) {
    assert.ok(Math.abs(settle(dt) - (MODEL.y0 + MODEL.K * 0.3)) < 1e-6,
      `dt=${dt} 应收敛到 y0+K·u`);
  }
});

test('纯滞后时刻：阶跃输出在 θ 秒后才被对象感受到', () => {
  for (const dt of [0.25, 0.5, 1]) {
    const plant = new FopdtPlant(MODEL);
    // 先以 u=0 运行填满滞后
    for (let k = 0; k < Math.ceil(MODEL.theta / dt); k++) plant.step(dt, 0);
    const tStep = plant.t;
    plant.step(dt, 1); // 在 tStep 施加阶跃
    let firstFeel = plant.delayedInputNow() === 1 ? plant.t : null;
    while (firstFeel == null) {
      assert.equal(plant.delayedInputNow(), 0, `dt=${dt} 滞后内不应感受到阶跃`);
      plant.step(dt, 1);
      if (plant.delayedInputNow() === 1) firstFeel = plant.t;
    }
    // 首次感受到阶跃的采样时刻落在 [tStep+θ, tStep+θ+dt)
    assert.ok(firstFeel - tStep >= MODEL.theta - 1e-12);
    assert.ok(firstFeel - tStep < MODEL.theta + dt + 1e-9);
  }
});

test('微分作用于测量值：设定值阶跃不产生微分冲击', () => {
  const pid = new PID({ ...DEFAULT_PID_A });
  const c1 = pid.update(50, 20, 0.5);
  const c2 = pid.update(80, 20, 0.5); // SP 阶跃，PV 不变
  assert.equal(c1.d, 0);
  assert.equal(c2.d, 0, 'PV 未变则微分项恒为 0');
  const c3 = pid.update(80, 21, 0.5); // PV 上升 1°C
  assert.ok(Math.abs(c3.d - (-DEFAULT_PID_A.kd * 1 / 0.5)) < 1e-12,
    'D = −Kd·ΔPV/h');
});

test('手动→自动无扰切换并复现 fixtures/sample.json 约定数值', () => {
  const pid = new PID({ ...DEFAULT_PID_A });
  pid.enterManual(0.4);
  const pv = 30;
  // 构造比例项恰为 0.1：e = 0.1/Kp = 1.25
  const sp = pv + 0.1 / DEFAULT_PID_A.kp;
  const I = pid.enterAuto(sp, pv);
  assert.ok(Math.abs(I - 0.3) < 1e-12, '反算 I = u − Kp·e − D = 0.4 − 0.1 − 0');
  const c = pid.update(sp, pv, 0.5);
  assert.ok(Math.abs(c.u - 0.4) < 1e-12, '切回自动当拍输出保持 0.4，无跳变');
});

test('手动模式输出可直接指定且积分冻结', () => {
  const pid = new PID({ ...DEFAULT_PID_A });
  pid.update(60, 20, 0.5);
  const frozen = pid.I;
  pid.enterManual(0.55);
  for (let k = 0; k < 5; k++) {
    const c = pid.update(60, 20 + k, 0.5);
    assert.equal(c.u, 0.55);
    assert.equal(pid.I, frozen, '手动期间积分状态不变');
  }
  pid.setManualOutput(0.9);
  assert.equal(pid.update(60, 25, 0.5).u, 0.9);
  assert.throws(() => new PID(DEFAULT_PID_A).setManualOutput(0.5), /手动模式/);
});

test('回算抗积分饱和：积分有界且解除饱和后不贴边', () => {
  const mk = (kb) => {
    const sim = new Simulator({ ...DEFAULT_PID_B, kb }, { sp: 45 });
    for (let k = 0; k < 200; k++) sim.step();
    return sim;
  };
  const back = mk(null);
  const noBack = mk(0);
  assert.equal(noBack.latest().saturated, true, '无回算回路结束时仍贴边');
  assert.equal(back.latest().saturated, false, '回算回路结束时已脱离饱和');
  assert.ok(Math.abs(back.latest().u - back.latest().unsat) < 1e-12,
    '脱离饱和后输出等于未限幅算值');
  const backMaxI = Math.max(...back.history.map((p) => p.i));
  const noBackMaxI = Math.max(...noBack.history.map((p) => p.i));
  assert.ok(backMaxI < 1, '回算积分分量保持有界');
  assert.ok(noBackMaxI > 5, '无回算发生显著积分累积');
  assert.ok(backMaxI < noBackMaxI / 5);
});

test('setDt 只改变后续区间长度，物理状态逐字节保留', () => {
  const sim = new Simulator({ ...DEFAULT_PID_A }, { sp: 50, dt: 0.5 });
  for (let k = 0; k < 30; k++) sim.step();
  const before = { t: sim.t, y: sim.y, I: sim.pid.I, oldest: sim.plant.delay.firstTime() };
  sim.setDt(1.25);
  assert.equal(sim.t, before.t);
  assert.equal(sim.y, before.y);
  assert.equal(sim.pid.I, before.I);
  assert.equal(sim.plant.delay.firstTime(), before.oldest, '滞后队列不重建、时间戳保留');
  sim.step();
  assert.equal(sim.t, before.t + 1.25, '下一拍按新周期推进');
});

test('PlaybackClock：倍率只影响墙钟耗时，仿真历史逐点一致', () => {
  const run = (speed) => {
    const sim = new Simulator({ ...DEFAULT_PID_A }, { sp: 52, dt: 0.5 });
    const clock = new PlaybackClock(sim, speed);
    let frame = 0;
    while (sim.t < 30 - 1e-9) clock.advance(0.016 + (frame++ % 3) * 0.0017);
    return sim;
  };
  const ref = new Simulator({ ...DEFAULT_PID_A }, { sp: 52, dt: 0.5 });
  while (ref.t < 30 - 1e-9) ref.step();
  for (const speed of [1, 2, 4, 8]) {
    const sim = run(speed);
    assert.equal(sim.history.length, ref.history.length);
    for (let k = 0; k < ref.history.length; k++) {
      assert.deepEqual(
        { t: sim.history[k].t, y: sim.history[k].y, u: sim.history[k].u, i: sim.history[k].i },
        { t: ref.history[k].t, y: ref.history[k].y, u: ref.history[k].u, i: ref.history[k].i },
        `${speed}× 第 ${k} 点与单步参考一致`,
      );
    }
  }
  const sim = new Simulator({ ...DEFAULT_PID_A });
  const clock = new PlaybackClock(sim, 0);
  assert.equal(clock.advance(10), 0, '暂停时不推进');
  const t0 = sim.t;
  clock.singleStep();
  assert.equal(sim.t, t0 + sim.dt, '单步恰好推进一个采样周期');
});
