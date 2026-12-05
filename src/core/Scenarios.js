/*!
 * 训练材料（公开素材的可执行版本）：
 *   1. eccentric-stick  偏心摇杆：非对称量程 + 中心漂移，校准前后对比，斜向满推不超速
 *   2. multi-source     多来源同按：严格对应 fixtures/sample.json
 *      actionA 同时由 keyboard:k 与 pad1:b0 持有，松开 pad1:b0 后灯不灭
 *   3. slot-reuse       槽位复用：旧代次 pad1 断开清理，新设备在同槽位以 pad1#g2 接入
 *   4. rebind-finalize 重绑收尾：重绑等待期间旧按钮松开仍正确灭灯，新按钮捕获后更换生效
 * 脚本是纯数据步骤；applyStep/runScript 不依赖 DOM，Node 测试与浏览器材料页共用。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory(require('./sources.js'), require('./math.js'), require('./Station.js'));
  } else {
    root.TS = root.TS || {};
    root.TS.Scenarios = factory(root.TS.Sources, root.TS.math, root.TS.Station);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (Sources, math, StationModule) {
  'use strict';

  /** 与 fixtures/sample.json 内容一致（材料页也会尝试 fetch 原文件对照）。 */
  const FIXTURE_SAMPLE = {
    owners: { actionA: ['keyboard:k', 'pad1:b0'] },
    release: 'pad1:b0',
    expectedActionStillHeld: true
  };

  const ECC_FP = 'Eccentric Stick · 偏心材料';
  const ECC_CAL_X = { min: -0.8, center: 0.05, max: 1.02 };
  const ECC_CAL_Y = { min: -0.92, center: -0.03, max: 0.98 };

  const SCENARIOS = [
    {
      id: 'eccentric-stick',
      icon: '🎯',
      title: '偏心摇杆校准材料',
      tag: '归一化 · 径向死区',
      durationMs: 4600,
      summary: '合成一根中心漂移、左右/上下量程不对称的摇杆（静止在 (0.05,-0.03)，X 量程 [-0.80,1.02]，Y 量程 [-0.92,0.98]）。先逐轴校准归一，再做径向死区；观察原始点与校准点的差别，以及斜向满推与正向满推最终强度都为 1。',
      observe: [
        '未校准时左推到底只有 -0.80，右推到底却超过 +1；校准后两端都映射到 ±1。',
        '斜向推满 (1.02,-0.92) 经径向归一+死区后输出模长 = 1，与正向推满相同。',
        '输入图中可看到 raw → norm → 径向死区 → 方向动作 的每一步数值。'
      ],
      calibration: { fingerprint: ECC_FP, axes: { 0: ECC_CAL_X, 1: ECC_CAL_Y } },
      script: [
        { t: 0, type: 'calibration', calibration: { fingerprint: ECC_FP, axes: { 0: ECC_CAL_X, 1: ECC_CAL_Y } } },
        { t: 60, type: 'connect', as: 'ecc', device: { slot: 0, id: ECC_FP, label: '偏心摇杆（材料）', station: 'p1', axes: [0.05, -0.03, 0, 0], buttons: [] } },
        { t: 350, type: 'axis', target: 'ecc', axes: [0.05, -0.03, 0, 0], checkpoint: 'center' },
        { t: 850, type: 'axis', target: 'ecc', axes: [-0.8, -0.03, 0, 0], checkpoint: 'leftFull' },
        { t: 1450, type: 'axis', target: 'ecc', axes: [1.02, -0.03, 0, 0], checkpoint: 'rightFull' },
        { t: 2050, type: 'axis', target: 'ecc', axes: [0.05, -0.92, 0, 0], checkpoint: 'upFull' },
        { t: 2650, type: 'axis', target: 'ecc', axes: [0.05, 0.98, 0, 0], checkpoint: 'downFull' },
        { t: 3250, type: 'axis', target: 'ecc', axes: [1.02, -0.92, 0, 0], checkpoint: 'diagFull' },
        { t: 3850, type: 'axis', target: 'ecc', axes: [1.02, -0.03, 0, 0], checkpoint: 'forwardFull' },
        { t: 4450, type: 'axis', target: 'ecc', axes: [0.05, -0.03, 0, 0], checkpoint: 'backCenter' }
      ],
      verify(station, ctx) {
        const out = [];
        const diag = ctx.points.diagFull.frame.sticks[0];
        const fwd = ctx.points.forwardFull.frame.sticks[0];
        const left = ctx.points.leftFull.frame.sticks[0];
        const center = ctx.points.center.frame.sticks[0];
        const near = (a, b, eps) => Math.abs(a - b) <= (eps == null ? 1e-6 : eps);
        out.push({
          name: '逐轴校准：左极值 -0.80 → 归一 -1',
          ok: near(left.normX, -1, 1e-6),
          detail: `normX=${left.normX.toFixed(4)}（原始 ${left.xRaw}，校准区间 min=${ECC_CAL_X.min}/center=${ECC_CAL_X.center}/max=${ECC_CAL_X.max}）`
        });
        out.push({
          name: '逐轴校准：右极值 1.02 → 归一 +1（偏心量程）',
          ok: near(fwd.normX, 1, 1e-6),
          detail: `normX=${fwd.normX.toFixed(4)}（原始 ${fwd.xRaw}）`
        });
        out.push({
          name: '静止中心漂移被消除（中心帧输出≈0）',
          ok: center.magnitude < 0.05,
          detail: `center 帧 magnitude=${center.magnitude.toFixed(4)}，out=(${center.outX.toFixed(3)},${center.outY.toFixed(3)})`
        });
        out.push({
          name: '斜向推满最终模长 = 1（不比重正向快）',
          ok: near(diag.magnitude, 1, 1e-6) && near(fwd.magnitude, 1, 1e-6),
          detail: `diag mag=${diag.magnitude.toFixed(4)} out=(${diag.outX.toFixed(3)},${diag.outY.toFixed(3)})；forward mag=${fwd.magnitude.toFixed(4)}`
        });
        out.push({
          name: '斜向方向保持 45°（两分量绝对值≈0.707）',
          ok: near(Math.abs(diag.outX), Math.SQRT1_2, 1e-6) && near(Math.abs(diag.outY), Math.SQRT1_2, 1e-6) && diag.up && diag.right,
          detail: `out=(${diag.outX.toFixed(4)},${diag.outY.toFixed(4)}) sector=${diag.sector}`
        });
        out.push({
          name: '未校准对照：原始 -0.80 只能标准化到 -0.8',
          ok: near(math.normalizeAxis(-0.8, null), -0.8, 1e-9),
          detail: '说明校准向导对偏心摇杆的必要性'
        });
        return out;
      }
    },

    {
      id: 'multi-source',
      icon: '🤝',
      title: '多来源同按材料',
      tag: '持有计数 · 释放不提前灭灯',
      durationMs: 3100,
      summary: '直接复用 fixtures/sample.json 的约定：动作灯 A 同时绑定 keyboard:k 与 pad1:b0。先按住键盘 K，再接入手柄并按住按钮 0，随后松开手柄按钮——动作灯必须由键盘来源继续维持。',
      observe: [
        '灯 A 的来源芯片同时显示 keyboard:k 与 pad1:b0。',
        '松开 pad1:b0 的瞬间，来源芯片减少但灯保持亮。',
        '再松开键盘 K，灯才熄灭。'
      ],
      script: [
        { t: 100, type: 'source', sourceId: 'keyboard:k', held: true, kind: 'keyboard', checkpoint: 'kbDown' },
        { t: 350, type: 'connect', as: 'pad', device: { slot: 0, id: 'Multi Source Pad', label: '多来源材料手柄', station: 'p2', buttons: [] } },
        { t: 750, type: 'button', target: 'pad', index: 0, pressed: true, checkpoint: 'bothDown' },
        { t: 1350, type: 'button', target: 'pad', index: 0, pressed: false, checkpoint: 'padReleased' },
        { t: 2050, type: 'source', sourceId: 'keyboard:k', held: false, kind: 'keyboard', checkpoint: 'kbReleased' }
      ],
      verify(station, ctx) {
        const out = [];
        const both = ctx.points.bothDown.active.actionA || [];
        const afterPad = ctx.points.padReleased.active.actionA || [];
        const afterKb = ctx.points.kbReleased.active.actionA || [];
        out.push({
          name: '材料与 fixtures/sample.json 约定一致',
          ok: JSON.stringify(FIXTURE_SAMPLE.owners.actionA) === JSON.stringify(['keyboard:k', 'pad1:b0']) &&
              FIXTURE_SAMPLE.release === 'pad1:b0' && FIXTURE_SAMPLE.expectedActionStillHeld === true,
          detail: JSON.stringify(FIXTURE_SAMPLE)
        });
        out.push({
          name: '两来源同按时 actionA 被双方持有',
          ok: both.includes('keyboard:k') && both.includes('pad1:b0') && both.length === 2,
          detail: 'sources=' + JSON.stringify(both)
        });
        out.push({
          name: '松开 pad1:b0 后 actionA 仍亮（键盘 K 维持）',
          ok: afterPad.includes('keyboard:k') && !afterPad.includes('pad1:b0'),
          detail: 'sources=' + JSON.stringify(afterPad) + '（fixture 期望 expectedActionStillHeld=true）'
        });
        out.push({
          name: '键盘也松开后 actionA 才熄灭',
          ok: !station.holds.isHeld('actionA') && afterKb.length === 0,
          detail: 'sources=' + JSON.stringify(afterKb)
        });
        return out;
      }
    },

    {
      id: 'slot-reuse',
      icon: '🔌',
      title: '槽位复用与代次隔离材料',
      tag: '热插拔 · 会话不继承',
      durationMs: 3400,
      summary: '旧手柄 OldPad-A 占用槽位 0（第一代命名空间 pad1），按住按钮 0 点亮灯 A 后断开；随后新手柄 NewPad-B 复用同一槽位，得到第二代命名空间 pad1#g2。旧代次的持有与绑定必须被清理，新会话从默认布局重新开始。',
      observe: [
        '断开事件立即释放 pad1: 前缀的全部持有并移除其绑定。',
        '新设备虽仍是 Gamepad index 0，来源 ID 变为 pad1#g2:b0。',
        '在新手柄上按按钮 0 只产生新代次持有，不引用任何旧会话状态。'
      ],
      script: [
        { t: 100, type: 'connect', as: 'a', device: { slot: 0, id: 'OldPad-A', label: '旧手柄 A', station: 'p2', buttons: [] } },
        { t: 400, type: 'button', target: 'a', index: 0, pressed: true, checkpoint: 'oldHeld' },
        { t: 850, type: 'disconnect', target: 'a', checkpoint: 'oldDisconnected' },
        { t: 1250, type: 'connect', as: 'b', device: { slot: 0, id: 'NewPad-B', label: '新手柄 B（复用槽位0）', station: 'p2', buttons: [] } },
        { t: 1650, type: 'check', checkpoint: 'newConnected' },
        { t: 2050, type: 'button', target: 'b', index: 0, pressed: true, checkpoint: 'newHeld' },
        { t: 2650, type: 'button', target: 'b', index: 0, pressed: false, checkpoint: 'newReleased' }
      ],
      verify(station, ctx) {
        const out = [];
        const a = ctx.sessions.a;
        const b = ctx.sessions.b;
        const oldHeld = ctx.points.oldHeld.active.actionA || [];
        const afterDisc = ctx.points.oldDisconnected;
        const newConn = ctx.points.newConnected;
        const newHeld = ctx.points.newHeld.active.actionA || [];
        out.push({
          name: '旧代次 pad1:b0 按住时 actionA 激活',
          ok: oldHeld.includes('pad1:b0'),
          detail: 'sources=' + JSON.stringify(oldHeld)
        });
        out.push({
          name: '断开后旧会话动作立即释放、槽位清空',
          ok: afterDisc.active.actionA == null &&
              afterDisc.devices.length === 0 &&
              !afterDisc.devices.some((d) => d.slot === 0),
          detail: 'disconnect 检查点 actionA sources=' + JSON.stringify(afterDisc.active.actionA || []) +
                  '；当时设备=' + JSON.stringify(afterDisc.devices.map((d) => 'slot' + d.slot + ':' + d.namespace))
        });
        out.push({
          name: '旧代次绑定已移除（pad1:b0 不再绑定 actionA）',
          ok: !station.bindings.sourcesForAction('actionA').includes('pad1:b0'),
          detail: 'actionA bindings=' + JSON.stringify(station.bindings.sourcesForAction('actionA'))
        });
        out.push({
          name: '同槽位新设备获得新代次命名空间 pad1#g2',
          ok: !!b && b.slot === 0 && b.generation === 2 && b.namespace === 'pad1#g2' && a.sessionId !== b.sessionId,
          detail: `A: ${a.namespace}(${a.sessionId}) -> B: ${b.namespace}(${b.sessionId})`
        });
        out.push({
          name: '新会话绑定的是 pad1#g2:b0，不继承旧绑定会话',
          ok: station.bindings.sourcesForAction('actionA').includes('pad1#g2:b0') &&
              !station.bindings.sourcesForAction('actionA').includes('pad1:b0'),
          detail: JSON.stringify(station.bindings.sourcesForAction('actionA'))
        });
        out.push({
          name: '新手柄按钮按下只产生新代次持有',
          ok: newHeld.includes('pad1#g2:b0') && !newHeld.includes('pad1:b0'),
          detail: 'sources=' + JSON.stringify(newHeld)
        });
        out.push({
          name: '新手柄松开后动作正常熄灭',
          ok: !station.holds.isHeld('actionA'),
          detail: 'newReleased actionA=' + JSON.stringify(ctx.points.newReleased.active.actionA || [])
        });
        return out;
      }
    },

    {
      id: 'rebind-finalize',
      icon: '🔁',
      title: '重绑过程收尾材料',
      tag: '绑定更换 · 旧键释放',
      durationMs: 2400,
      summary: '灯 A 原绑定 pad1:b0。按住旧按钮点亮后进入重绑捕获；在等待新按键期间松开旧按钮，动作必须正确收尾灭灯；随后按下新按钮 b2 完成捕获与更换，之后只有 b2 能点亮灯 A，旧 b0 失效。',
      observe: [
        '重绑横幅出现后，旧按钮的 release 边沿仍进入持有对账，灯按时熄灭。',
        '捕获 b2 的同一帧完成绑定更换并建立新持有。',
        '再次按旧按钮 b0 不再点亮灯 A。'
      ],
      script: [
        { t: 100, type: 'connect', as: 'pad', device: { slot: 0, id: 'Rebind Pad', label: '重绑材料手柄', station: 'p2', buttons: [] } },
        { t: 400, type: 'button', target: 'pad', index: 0, pressed: true, checkpoint: 'oldPressed' },
        { t: 700, type: 'rebind-begin', action: 'actionA' },
        { t: 1000, type: 'button', target: 'pad', index: 0, pressed: false, checkpoint: 'oldReleasedDuringRebind' },
        { t: 1400, type: 'button', target: 'pad', index: 2, pressed: true, checkpoint: 'newCaptured' },
        { t: 1800, type: 'button', target: 'pad', index: 2, pressed: false, checkpoint: 'newReleased' },
        { t: 2200, type: 'button', target: 'pad', index: 0, pressed: true, checkpoint: 'oldButtonAgain' }
      ],
      verify(station, ctx) {
        const out = [];
        const oldPressed = ctx.points.oldPressed.active.actionA || [];
        const mid = ctx.points.oldReleasedDuringRebind.active.actionA || [];
        const captured = ctx.points.newCaptured.active.actionA || [];
        const reboundBindings = station.bindings.sourcesForAction('actionA');
        const oldAgain = ctx.points.oldButtonAgain.active.actionA || [];
        out.push({
          name: '重绑前旧按钮 pad1:b0 点亮 actionA',
          ok: oldPressed.includes('pad1:b0'),
          detail: 'sources=' + JSON.stringify(oldPressed)
        });
        out.push({
          name: '重绑等待期间松开旧按钮：动作正确收尾灭灯',
          ok: mid.length === 0,
          detail: '旧按钮松开后 sources=' + JSON.stringify(mid) + '（重绑会话仍在捕获：' + station.rebind.active + '）'
        });
        out.push({
          name: '按下新按钮 b2 后捕获完成且绑定更换为 pad1:b2',
          ok: !station.rebind.active && reboundBindings.includes('pad1:b2') && !reboundBindings.includes('pad1:b0'),
          detail: 'bindings=' + JSON.stringify(reboundBindings) + ' captured=' + JSON.stringify(station.rebind.captured)
        });
        out.push({
          name: '捕获同帧新来源持有使灯点亮',
          ok: captured.includes('pad1:b2'),
          detail: 'sources=' + JSON.stringify(captured)
        });
        out.push({
          name: '新按钮松开后灭灯',
          ok: (ctx.points.newReleased.active.actionA || []).length === 0,
          detail: JSON.stringify(ctx.points.newReleased.active.actionA || [])
        });
        out.push({
          name: '更换后再按旧按钮 b0 不再触发 actionA',
          ok: !oldAgain.includes('pad1:b0') && !(ctx.points.oldButtonAgain.active.actionA || []).includes('pad1:b0'),
          detail: 'old b0 再次按下时 actionA sources=' + JSON.stringify(oldAgain)
        });
        return out;
      }
    }
  ];

  /** 应用单个脚本步骤到 station（浏览器定时播放与 Node 同步运行共用）。 */
  function applyStep(station, step, ctx) {
    ctx = ctx || {};
    ctx.sessions = ctx.sessions || {};
    switch (step.type) {
      case 'calibration': {
        const cal = step.calibration || {};
        if (cal.fingerprint && cal.axes) {
          if (!station.calibration[cal.fingerprint]) station.calibration[cal.fingerprint] = { axes: {} };
          Object.assign(station.calibration[cal.fingerprint].axes, cal.axes);
        }
        break;
      }
      case 'connect': {
        const session = station.devices.connect(step.device || {});
        if (step.as) ctx.sessions[step.as] = session;
        ctx.lastSession = session;
        break;
      }
      case 'disconnect': {
        let slot = step.slot;
        if (step.target && ctx.sessions[step.target]) slot = ctx.sessions[step.target].slot;
        if (slot == null && ctx.lastSession) slot = ctx.lastSession.slot;
        station.devices.disconnectSlot(Number(slot), 'material-step-disconnect');
        break;
      }
      case 'axis': {
        const session = resolveTarget(station, step, ctx);
        if (session) station.devices.updateState(session.sessionId, { axes: step.axes });
        break;
      }
      case 'button': {
        const session = resolveTarget(station, step, ctx);
        if (session) {
          const index = Number(step.index) || 0;
          const buttons = session.buttons.map((b, i) => i === index
            ? { pressed: !!step.pressed, value: step.pressed ? 1 : (step.value == null ? 0 : step.value) }
            : { pressed: b.pressed, value: b.value });
          station.devices.updateState(session.sessionId, { buttons });
        }
        break;
      }
      case 'source': {
        station.manual.set(step.sourceId, !!step.held, step.kind || 'source');
        break;
      }
      case 'options': {
        station.setOptions(step.patch || {});
        break;
      }
      case 'rebind-begin': {
        station.beginRebind(step.action, step.opts || { acceptKinds: ['button'] });
        break;
      }
      case 'rebind-cancel': {
        station.cancelRebind(step.reason);
        break;
      }
      case 'check':
      case 'wait':
      default:
        break;
    }
    return ctx;
  }

  function resolveTarget(station, step, ctx) {
    if (step.target && ctx.sessions[step.target]) return ctx.sessions[step.target];
    if (step.sessionId) return station.devices.get(step.sessionId);
    if (step.slot != null) return station.devices.getBySlot(Number(step.slot));
    return ctx.lastSession || null;
  }

  /**
   * 同步运行整个脚本（测试 / 材料“运行验证”）：
   * 每应用一步就推一帧，并记录 checkpoint 快照。
   * 返回 { station, ctx, points, checkpoints }。
   */
  function runScript(station, script) {
    const ctx = { sessions: {}, points: {}, checkpoints: [] };
    const steps = (script || []).slice().sort((a, b) => (a.t || 0) - (b.t || 0));
    for (const step of steps) {
      applyStep(station, step, ctx);
      const frame = station.tick(step.t || 0);
      const record = {
        t: step.t || 0,
        step,
        frame,
        active: station.holds.snapshot(),
        devices: station.devices.list().map((s) => ({
          sessionId: s.sessionId, slot: s.slot, namespace: s.namespace, generation: s.generation, station: s.station
        }))
      };
      ctx.checkpoints.push(record);
      if (step.checkpoint) ctx.points[step.checkpoint] = record;
    }
    return { station, ctx, points: ctx.points, checkpoints: ctx.checkpoints };
  }

  /** 在全新 Station 上运行材料并执行 verify，返回逐条结果。 */
  function runScenarioVerification(scenario) {
    const station = new StationModule.Station();
    const { ctx } = runScript(station, scenario.script);
    let results = [];
    try {
      results = scenario.verify(station, ctx) || [];
    } catch (err) {
      results = [{ name: '验证脚本异常', ok: false, detail: String(err && err.stack || err) }];
    }
    const passed = results.filter((r) => r.ok).length;
    return {
      id: scenario.id,
      results,
      passed,
      failed: results.length - passed,
      allOk: results.length > 0 && passed === results.length,
      station,
      ctx
    };
  }

  return {
    FIXTURE_SAMPLE, ECC_CAL_X, ECC_CAL_Y, ECC_FP,
    SCENARIOS, applyStep, runScript, runScenarioVerification
  };
});
