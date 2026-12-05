/*!
 * 核心语义测试用例（Node 与浏览器共用）。
 * Node: tests/core.test.js 用 node:test 逐个注册；
 * 浏览器: 页面“自检”标签 / tests/browser-tests.html 调用 runCoreTests()。
 * 覆盖：逐轴校准归一化、径向死区斜向不超速、多来源释放、断开/槽位代次隔离、
 *       重绑捕获与绑定更换、重绑中旧键释放收尾、记录回放、三份材料验证。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory({
      math: require('../src/core/math.js'),
      Sources: require('../src/core/sources.js'),
      HoldRegistry: require('../src/core/HoldRegistry.js'),
      BindingMap: require('../src/core/BindingMap.js'),
      Actions: require('../src/core/Actions.js'),
      DeviceManager: require('../src/core/DeviceManager.js'),
      InputPipeline: require('../src/core/InputPipeline.js'),
      Recorder: require('../src/core/Recorder.js'),
      Station: require('../src/core/Station.js'),
      Scenarios: require('../src/core/Scenarios.js')
    }, require('../fixtures/sample.json'));
  } else {
    root.TS = root.TS || {};
    root.TS.CoreCases = factory(root.TS, null);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (TS, fixture) {
  'use strict';

  fixture = fixture || (TS.Scenarios && TS.Scenarios.FIXTURE_SAMPLE) || {
    owners: { actionA: ['keyboard:k', 'pad1:b0'] },
    release: 'pad1:b0',
    expectedActionStillHeld: true
  };

  const math = TS.math;
  const { HoldRegistry } = TS.HoldRegistry;
  const { BindingMap, RebindSession } = TS.BindingMap;
  const { Station } = TS.Station;
  const Scenarios = TS.Scenarios;

  function assert(cond, message) {
    if (!cond) throw new Error(message || '断言失败：期望真值');
  }
  function eq(actual, expected, message) {
    if (!Object.is(actual, expected)) {
      throw new Error((message || '相等断言失败') + `：期望 ${JSON.stringify(expected)}，实际 ${JSON.stringify(actual)}`);
    }
  }
  function approx(actual, expected, eps, message) {
    const e = eps == null ? 1e-6 : eps;
    if (!Number.isFinite(actual) || Math.abs(actual - expected) > e) {
      throw new Error((message || '近似相等断言失败') + `：期望 ${expected} ± ${e}，实际 ${actual}`);
    }
  }

  const TEST_CASES = [
    {
      name: '归一化：无校准时按标准 [-1,1] 钳制',
      fn() {
        eq(math.normalizeAxis(0.5, null), 0.5);
        eq(math.normalizeAxis(1.4, null), 1);
        eq(math.normalizeAxis(-1.4, null), -1);
        eq(math.normalizeAxis('x', null), 0);
      }
    },
    {
      name: '归一化：偏心轴逐轴区间校准（中心漂移+非对称量程）',
      fn() {
        const calX = { min: -0.8, center: 0.05, max: 1.02 };
        eq(math.normalizeAxis(0.05, calX), 0, '静止中心应归一为 0');
        approx(math.normalizeAxis(-0.8, calX), -1, 1e-9, '左极值映射 -1');
        approx(math.normalizeAxis(1.02, calX), 1, 1e-9, '右极值映射 +1');
        // 未校准的同一原始值明显偏短，校准后才有完整行程
        assert(math.normalizeAxis(-0.8, null) === -0.8, '未校准左极值只到 -0.8');
        const calY = { min: -0.92, center: -0.03, max: 0.98 };
        approx(math.normalizeAxis(-0.92, calY), -1, 1e-9);
        approx(math.normalizeAxis(0.98, calY), 1, 1e-9);
        eq(math.normalizeAxis(-0.03, calY), 0);
        // 半程位置大致线性
        approx(math.normalizeAxis(0.535, calX), 0.5, 1e-9); // (0.535-0.05)/(1.02-0.05)=0.5
      }
    },
    {
      name: '径向死区：斜向推满模长不超过正向推满（斜向不更快）',
      fn() {
        const diag0 = math.radialDeadzone(1, 1, 0);
        approx(diag0.magnitude, 1, 1e-9, '斜向满推模长归一到 1');
        approx(Math.abs(diag0.x), Math.SQRT1_2, 1e-9);
        approx(Math.abs(diag0.y), Math.SQRT1_2, 1e-9);
        const fwd0 = math.radialDeadzone(1, 0, 0);
        approx(fwd0.magnitude, 1, 1e-9, '正向满推模长 1');
        // 带 18% 死区后，两个“满推”仍都回到强度 1
        const diagDz = math.radialDeadzone(1, 1, 0.18);
        const fwdDz = math.radialDeadzone(1, 0, 0.18);
        approx(diagDz.magnitude, 1, 1e-9);
        approx(fwdDz.magnitude, 1, 1e-9);
        assert(diagDz.magnitude <= fwdDz.magnitude + 1e-9, '斜向不得快于正向');
        // 死区内归零
        const inside = math.radialDeadzone(0.1, 0.05, 0.18);
        eq(inside.active, false);
        eq(inside.x, 0);
        eq(inside.y, 0);
        // 死区外重映射单调、连续
        const a = math.radialDeadzone(0.5, 0, 0.18).magnitude;
        const b = math.radialDeadzone(0.9, 0, 0.18).magnitude;
        assert(a > 0 && a < b && b <= 1, `强度应单调且≤1：${a} -> ${b}`);
      }
    },
    {
      name: '摇杆链：偏心材料斜向满推 → 8 方位 NE 且双方向动作成立',
      fn() {
        const r = math.processStick({
          xRaw: 1.02, yRaw: -0.92,
          calibX: { min: -0.8, center: 0.05, max: 1.02 },
          calibY: { min: -0.92, center: -0.03, max: 0.98 },
          deadzone: 0.18, dirThreshold: 0.4
        });
        approx(r.normX, 1, 1e-9);
        approx(r.normY, -1, 1e-9);
        approx(r.magnitude, 1, 1e-6);
        eq(r.sector, 'NE');
        assert(r.up && r.right && !r.down && !r.left, '斜向右上应同时触发 up/right');
        // 轴交换与反转生效
        const swapped = math.processStick({ xRaw: 1, yRaw: 0, deadzone: 0, swapXY: true });
        approx(swapped.outY, -1, 1e-9, 'swapXY 后原 X 正方向变成屏幕 Y 负（下）');
        const invX = math.processStick({ xRaw: 1, yRaw: 0, deadzone: 0, invertX: true });
        approx(invX.outX, -1, 1e-9);
      }
    },
    {
      name: '动作释放：同一动作多来源持有，松开一个不提前灭灯（fixture 原样）',
      fn() {
        const reg = new HoldRegistry();
        const { owners, release, expectedActionStillHeld } = fixture;
        const action = Object.keys(owners)[0]; // actionA
        eq(action, 'actionA');
        eq(release, 'pad1:b0');
        eq(expectedActionStillHeld, true);
        for (const source of owners[action]) reg.press(source, action);
        eq(reg.sourceCount(action), 2);
        assert(reg.isHeld(action), '两来源按住时动作激活');
        const r = reg.release(release, action);
        assert(r.changed && !r.deactivated, '释放 pad1:b0 不应使动作失效');
        assert(reg.isHeld(action), '键盘 keyboard:k 仍按住，灯必须保持');
        eq(reg.sourcesOf(action).join(','), 'keyboard:k');
        reg.release('keyboard:k', action);
        assert(!reg.isHeld(action), '最后一个来源松开后才灭灯');
        // 幂等：重复释放不报错、不产生负状态
        reg.release('keyboard:k', action);
        eq(reg.sourceCount(action), 0);
      }
    },
    {
      name: 'HoldRegistry：releaseSource 与前缀整代清理',
      fn() {
        const reg = new HoldRegistry();
        reg.press('pad1:b0', 'actionA');
        reg.press('pad1:b1', 'actionB');
        reg.press('keyboard:k', 'actionA');
        const released = reg.releaseSource('pad1:b0');
        assert(released.some((r) => r.actionId === 'actionA' && r.deactivated === false), '释放 b0 但 A 仍有键盘');
        assert(reg.isHeld('actionA'));
        assert(reg.isHeld('actionB'));
        // 断开第一代 pad1：清掉 pad1:b1（actionB 唯一来源）与任何 pad1 前缀
        const out = reg.releaseSourcePrefix('pad1');
        assert(out.length >= 1);
        assert(!reg.isHeld('actionB'), 'pad1 代次断开后 actionB 释放');
        assert(reg.isHeld('actionA'), 'keyboard:k 不受 pad1 前缀清理影响');
        // 前缀严格按冒号边界，pad1 不清 pad1#g2
        reg.press('pad1#g2:b0', 'actionA');
        reg.releaseSourcePrefix('pad1');
        assert(reg.sourcesOf('actionA').includes('pad1#g2:b0'), '不同代次命名空间互不误伤');
        reg.release('keyboard:k', 'actionA');
        reg.releaseSourcePrefix('pad1#g2');
        assert(!reg.isHeld('actionA'));
      }
    },
    {
      name: '绑定更换：rebind 同代次替换并保留键盘/虚拟等其它来源',
      fn() {
        const map = new BindingMap();
        map.bind('actionA', 'keyboard:k');
        map.bind('actionA', 'virtual:p2-actionA');
        map.bind('actionA', 'pad1:b0');
        map.rebind('actionA', 'pad1:b2', { replacePrefix: 'pad1' });
        const sources = map.sourcesForAction('actionA');
        assert(sources.includes('pad1:b2'), '新按钮 b2 已绑定');
        assert(!sources.includes('pad1:b0'), '旧按钮 b0 已被同代次替换');
        assert(sources.includes('keyboard:k') && sources.includes('virtual:p2-actionA'), '非本设备来源保留');
        // 精确替换 API
        map.replaceExact('actionB', 'pad1:b0', 'pad1:b3');
        eq(map.sourcesForAction('actionB')[0], 'pad1:b3');
        // 前缀移除不跨代次
        map.bind('actionC', 'pad1#g2:b0');
        map.unbindSourcePrefix('pad1');
        assert(map.has('actionC', 'pad1#g2:b0'), 'pad1 前缀移除不影响 pad1#g2');
      }
    },
    {
      name: '重绑会话：只捕获按下沿，release 被忽略且可取消',
      fn() {
        const session = new RebindSession();
        eq(session.active, false);
        session.begin('actionA');
        assert(session.active && session.actionId === 'actionA');
        const ignoredRelease = session.handleEdge({ type: 'release', sourceId: 'pad1:b0', kind: 'button' });
        eq(ignoredRelease.status, 'ignored');
        assert(session.active, '旧按钮松开不应结束捕获');
        const captured = session.handleEdge({ type: 'press', sourceId: 'pad1:b2', kind: 'button' });
        eq(captured.status, 'captured');
        eq(captured.sourceId, 'pad1:b2');
        assert(!session.active, '捕获一次后会话结束');
        eq(session.handleEdge({ type: 'press', sourceId: 'pad1:b3', kind: 'button' }), null, '结束后不再捕获');
        const s2 = new RebindSession();
        s2.begin('actionB');
        const desc = s2.cancel('esc');
        eq(desc.cancelled, 'esc');
        assert(!s2.active);
      }
    },
    {
      name: '来源标识约定与 fixture 风格一致',
      fn() {
        const S = TS.Sources;
        eq(S.keyboardSource('k', 'KeyK'), 'keyboard:k');
        eq(S.keyboardSource('ArrowUp', 'ArrowUp'), 'keyboard:arrowup');
        eq(S.padButtonSource({ slot: 0, generation: 1 }, 0), 'pad1:b0');
        eq(S.padButtonSource({ slot: 0, generation: 2 }, 0), 'pad1#g2:b0');
        eq(S.padStickDirSource('pad2', 1, 'up'), 'pad2:stick1:dir:up');
        const p1 = S.parseSourceId('pad1:b0');
        eq(p1.family, 'pad'); eq(p1.generation, 1); eq(p1.kind, 'button'); eq(p1.index, 0);
        const p2 = S.parseSourceId('pad1#g2:stick0:dir:right');
        eq(p2.generation, 2); eq(p2.kind, 'stickDir'); eq(p2.dir, 'right');
        eq(S.parseSourceId('keyboard:k').family, 'keyboard');
      }
    },
    {
      name: 'DeviceManager：同槽位复用按连接代次隔离',
      fn() {
        const dm = new TS.DeviceManager.DeviceManager();
        const a = dm.connect({ slot: 0, id: 'OldPad-A', station: 'p2', buttons: [] });
        eq(a.namespace, 'pad1');
        eq(a.generation, 1);
        dm.disconnectSlot(0);
        eq(dm.getBySlot(0), null);
        const b = dm.connect({ slot: 0, id: 'NewPad-B', station: 'p2', buttons: [] });
        eq(b.generation, 2);
        eq(b.namespace, 'pad1#g2');
        assert(a.sessionId !== b.sessionId, '会话 ID 不同');
        assert(dm.list().length === 1);
        // 状态更新
        assert(dm.updateSlot(0, { buttons: [{ pressed: true }] }));
        assert(dm.getBySlot(0).buttons[0].pressed === true);
      }
    },
    {
      name: '管线集成：键盘与虚拟来源同按 actionA，逐帧对账正确',
      fn() {
        const st = new Station();
        // 默认布局已包含 keyboard:k 与 virtual:p2-actionA
        st.process([
          { id: 'kb-test', kind: 'keyboard', sources: [{ sourceId: 'keyboard:k', held: true, kind: 'keyboard' }] }
        ], 0);
        assert(st.isActionHeld('actionA'), '键盘 K 点亮 A');
        st.process([
          { id: 'kb-test', kind: 'keyboard', sources: [{ sourceId: 'keyboard:k', held: true, kind: 'keyboard' }] },
          { id: 'virt-test', kind: 'virtual', buttons: [{ sourceId: 'virtual:p2-actionA', pressed: true }] }
        ], 16);
        eq(st.actionSources('actionA').length, 2, '两来源同按');
        // 松开虚拟按钮
        st.process([
          { id: 'kb-test', kind: 'keyboard', sources: [{ sourceId: 'keyboard:k', held: true, kind: 'keyboard' }] },
          { id: 'virt-test', kind: 'virtual', buttons: [{ sourceId: 'virtual:p2-actionA', pressed: false }] }
        ], 32);
        assert(st.isActionHeld('actionA'), '虚拟来源松开后键盘维持');
        eq(st.actionSources('actionA').join(','), 'keyboard:k');
        // 全部松开
        st.process([
          { id: 'kb-test', kind: 'keyboard', sources: [{ sourceId: 'keyboard:k', held: false, kind: 'keyboard' }] },
          { id: 'virt-test', kind: 'virtual', buttons: [{ sourceId: 'virtual:p2-actionA', pressed: false }] }
        ], 48);
        assert(!st.isActionHeld('actionA'));
      }
    },
    {
      name: 'Station 热插拔：断开立即释放该代次动作并移除绑定',
      fn() {
        const st = new Station();
        const session = st.devices.connect({ slot: 0, id: 'HotPad', station: 'p2', buttons: [] });
        st.devices.updateState(session.sessionId, { buttons: [{ pressed: true }] });
        st.tick(0);
        assert(st.isActionHeld('actionA'), 'pad1:b0 按住点亮 A');
        assert(st.actionSources('actionA').includes('pad1:b0'));
        const events = [];
        st.onEvent((type, payload) => { if (type === 'device-disconnect') events.push(payload); });
        st.devices.disconnectSlot(0);
        assert(!st.isActionHeld('actionA'), '断开后动作立即释放（不等下一帧）');
        assert(!st.bindings.sourcesForAction('actionA').includes('pad1:b0'), '旧代次绑定已移除');
        eq(events.length, 1);
        assert(events[0].released.some((r) => r.actionId === 'actionA'));
        // 新设备复用槽位：新代次默认布局可用且不继承旧状态
        const next = st.devices.connect({ slot: 0, id: 'HotPad2', station: 'p2', buttons: [] });
        eq(next.namespace, 'pad1#g2');
        st.devices.updateState(next.sessionId, { buttons: [{ pressed: true }] });
        st.tick(100);
        assert(st.actionSources('actionA').includes('pad1#g2:b0'));
        assert(!st.actionSources('actionA').includes('pad1:b0'));
      }
    },
    {
      name: '重绑端到端：捕获更换 + 旧键松开收尾（材料脚本）',
      fn() {
        const result = Scenarios.runScenarioVerification(
          Scenarios.SCENARIOS.find((s) => s.id === 'rebind-finalize')
        );
        eq(result.failed, 0, result.results.filter((r) => !r.ok).map((r) => r.name + ' :: ' + r.detail).join('\n'));
        eq(result.passed, result.results.length);
      }
    },
    {
      name: '训练材料：偏心摇杆 / 多来源同按 / 槽位复用全部验证通过',
      fn() {
        for (const id of ['eccentric-stick', 'multi-source', 'slot-reuse']) {
          const scenario = Scenarios.SCENARIOS.find((s) => s.id === id);
          const result = Scenarios.runScenarioVerification(scenario);
          const failures = result.results.filter((r) => !r.ok).map((r) => `[${id}] ${r.name} :: ${r.detail}`);
          eq(result.failed, 0, failures.join('\n'));
        }
        // 材料中的 fixture 与仓库 fixtures/sample.json 同构
        eq(JSON.stringify(Scenarios.FIXTURE_SAMPLE), JSON.stringify(fixture));
      }
    },
    {
      name: '记录回放：原始快照重流过管线，动作时间线可复现且可 JSON 往返',
      fn() {
        const st = new Station();
        const rec = st.recorder;
        rec.start({ note: 'test' });
        const pattern = [
          { k: true, v: false },
          { k: true, v: true },
          { k: true, v: true },
          { k: false, v: true },
          { k: false, v: false }
        ];
        for (let i = 0; i < pattern.length; i++) {
          const p = pattern[i];
          st.manual.set('keyboard:k', p.k, 'keyboard');
          st.manual.set('virtual:p2-actionA', p.v, 'virtual');
          st.process([st.manual.snapshot()], i * 100);
          st.recordFrame(i * 100); // 传入毫秒时间基，Recorder 内部归一为秒
        }
        const trace = rec.stop();
        eq(trace.frames.length, 5);
        approx(trace.duration, 0.4, 1e-9, 'trace 时长单位为秒');
        // 记录的动作摘要符合预期（帧时间 t = 0,0.1,0.2,0.3,0.4s）
        assert(trace.frames[1].actions.actionA.length === 2, '第2帧两来源');
        assert(trace.frames[3].actions.actionA.includes('virtual:p2-actionA'), '第4帧只剩虚拟');
        // JSON 导出/导入往返
        const json = rec.exportJSON();
        const rec2 = new TS.Recorder.Recorder();
        const loaded = rec2.loadJSON(json);
        eq(loaded.frames.length, 5);
        // 回放：用 ReplayPlayer 取原始快照，在全新 Station 上重放
        const player = new TS.Recorder.ReplayPlayer(loaded);
        player.seek(0.25); // 落在第3帧(t=0.2s)
        const replayed = new Station();
        const frame = replayed.process(player.snapshotsAt(0.25), 0.25);
        assert(frame.active.actionA && frame.active.actionA.length === 2, '回放第3帧应恢复双来源');
        player.seek(0.35); // 第4帧(t=0.3s)
        const frame2 = replayed.process(player.snapshotsAt(0.35), 0.35);
        eq(frame2.active.actionA.length, 1);
        assert(frame2.active.actionA.includes('virtual:p2-actionA'));
        // buildTimeline 能产出轴/动作行
        const timeline = TS.Recorder.buildTimeline(loaded);
        eq(timeline.length, 5);
        assert('actions' in timeline[0]);
      }
    },
    {
      name: '输入图帧结构：边沿与 heldSources 完整可观察',
      fn() {
        const st = new Station();
        const edges = [];
        st.pipeline.on('edge', (e) => edges.push(e));
        st.process([{
          id: 'x',
          buttons: [{ sourceId: 'virtual:p2-actionA', pressed: true }]
        }], 0);
        st.process([{
          id: 'x',
          buttons: [{ sourceId: 'virtual:p2-actionA', pressed: false }]
        }], 16);
        eq(edges.length, 2);
        eq(edges[0].type, 'press');
        eq(edges[0].sourceId, 'virtual:p2-actionA');
        eq(edges[1].type, 'release');
      }
    }
  ];

  function runCoreTests() {
    const results = TEST_CASES.map((c) => {
      const started = Date.now();
      try {
        c.fn();
        return { name: c.name, ok: true, error: null, ms: Date.now() - started };
      } catch (err) {
        return {
          name: c.name,
          ok: false,
          error: err && err.message ? err.message : String(err),
          stack: err && err.stack ? String(err.stack).split('\n').slice(0, 4).join('\n') : null,
          ms: Date.now() - started
        };
      }
    });
    return {
      total: results.length,
      passed: results.filter((r) => r.ok).length,
      failed: results.filter((r) => !r.ok).length,
      results
    };
  }

  return { TEST_CASES, runCoreTests, assert, eq, approx, FIXTURE: fixture };
});
