/*!
 * selftest.js — 浏览器内核心规则自检（教员台“运行自检”按钮调用）
 * 与 tests/ 下的 Node 测试覆盖同一组不变量：参考值、边界截断、捕获、
 * 超时非答错、迟到按键归属、暂停重呈现、双阶梯独立、种子可复现。
 */
(function (root, factory) {
  'use strict';
  var Engine = (typeof require === 'function') ? require('./engine.js') : root.PsychDemo.Engine;
  var Texture = (typeof require === 'function') ? require('./texture.js') : root.PsychDemo.Texture;
  var api = factory(Engine, Texture);
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) { root.PsychDemo = root.PsychDemo || {}; root.PsychDemo.SelfTest = api; }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (Engine, Texture) {
  'use strict';

  function run() {
    var results = [];
    function check(name, fn) {
      try {
        var detail = fn() || '';
        results.push({ name: name, ok: true, detail: detail });
      } catch (e) {
        results.push({ name: name, ok: false, detail: String(e && e.message || e) });
      }
    }
    function assert(cond, msg) { if (!cond) throw new Error(msg || 'assertion failed'); }
    function eq(a, b, msg) { if (Math.abs(a - b) > 1e-9) throw new Error((msg || '相等') + '：期望 ' + b + '，实际 ' + a); }

    // 1. fixtures/sample.json 的公开参考值：0.1 + step 0.02，连对两次 → 0.08
    check('参考值：2-down 连对两次 0.10→0.08', function () {
      var s = new Engine.Staircase('X', { minDelta: 0, maxDelta: 1, step: 0.02, halveAfterReversals: 4 }, 0.1);
      s.answer('correct');
      var r2 = s.answer('correct');
      eq(s.level, 0.08, 'level');
      assert(r2.change && r2.change.actualDir === 'down');
      return 'level=' + s.level;
    });

    // 2. 下界截断不算反转
    check('边界截断：抵下界后数值不变，不计反转', function () {
      var s = new Engine.Staircase('A', { minDelta: 0.05, maxDelta: 0.9, step: 0.1, halveAfterReversals: 4 }, 0.05);
      var r1 = s.answer('correct'); // 连对第 1 次
      var r2 = s.answer('correct'); // 第 2 次 → 目标 -0.05 截断 0.05，数值未变
      assert(r2.change.clamped === true && r2.change.actualDir === null, '应截断且无实际方向');
      eq(s.level, 0.05, 'level');
      eq(s.reversals, 0, 'reversals');
      var r3 = s.answer('wrong');   // 0.05 → 0.15 实际向上（首次真实移动）
      assert(r3.change.actualDir === 'up' && s.reversals === 0, '首次真实移动无反转可计');
      var r4 = s.answer('correct'); // 连对1
      var r5 = s.answer('correct'); // 0.15→0.05 向下，与上次 up 相反 → 反转 1
      assert(r5.change.reversal === true && s.reversals === 1, '应计 1 次反转');
      return 'clamp level=' + s.level + ', reversals=' + s.reversals;
    });

    // 3. 4 次反转后步长减半
    check('四次真实反转后步长 0.06→0.03', function () {
      var s = new Engine.Staircase('B', { minDelta: 0, maxDelta: 1, step: 0.06, halveAfterReversals: 4 }, 0.5);
      // 构造方向交替的真实移动：wrong(up) 与 双correct(down) 交替
      function pairDown() { s.answer('correct'); return s.answer('correct'); }
      s.answer('wrong');        // 0.5→0.56 up（首方向）
      pairDown();              // →0.50 down 反转1
      s.answer('wrong');       // →0.56 up 反转2
      pairDown();              // →0.50 down 反转3
      s.answer('wrong');       // →0.56 up 反转4 → 步长减半 0.03
      assert(s.reversals === 4, 'reversals=4, got ' + s.reversals);
      assert(s.stepHalved && Math.abs(s.step - 0.03) < 1e-9, 'step=0.03, got ' + s.step);
      var before = s.level; // 0.56
      pairDown();            // 新步长：0.56-0.03=0.53
      eq(s.level, 0.53, '减半后移动使用新步长');
      return 'step=' + s.step + ', level=' + s.level;
    });

    // 4. 捕获试次不更新阶梯
    check('捕获试次：作答记录但阶梯状态不变', function () {
      var session = new Engine.Session({ seed: 'selftest', totalTrials: 4, catchEvery: 2, responseWindowMs: 5000, gapMs: 100 });
      session.start(0, { frame: 1 });
      var t1 = session.current; // T0001 A normal
      session.handleInput({ choice: t1.sideBright, eventTime: 100 }); // 正确（A streak1）
      session.tick(200, { frame: 2 }); // gap 结束 → T0002 B catch（第2试次）
      var t2 = session.current;
      assert(t2.kind === 'catch', 'T0002 应为捕获');
      var before = JSON.stringify(session.stairSnapshot());
      session.handleInput({ choice: t2.sideBright === 'L' ? 'R' : 'L', eventTime: 300 }); // 故意答错
      var after = JSON.stringify(session.stairSnapshot());
      assert(before === after, '两条阶梯快照必须完全不变');
      assert(t2.resolution.catch === true && t2.resolution.staircaseUpdated === false);
      return 'catch T0002 answered wrong, stairs unchanged';
    });

    // 5. 超时不是答错
    check('超时：独立结局，阶梯不动、不记 wrong', function () {
      var session = new Engine.Session({ seed: 'selftest', totalTrials: 2, responseWindowMs: 1000, gapMs: 100 });
      session.start(0, { frame: 1 });
      var t = session.current;
      var before = JSON.stringify(session.staircases[t.staircaseId].snapshot());
      session.tick(1000, { frame: 2 }); // 到期
      assert(t.status === 'timeout' && t.response === null, '超时状态且无 response');
      assert(t.resolution.outcome === 'timeout' && t.resolution.staircaseUpdated === false);
      assert(JSON.stringify(session.staircases[t.staircaseId].snapshot()) === before, '阶梯不变');
      assert(session.log.some(function (e) { return e.kind === 'timeout'; }), '有 timeout 日志');
      return t.id + ' timeout, stair ' + t.staircaseId + ' untouched';
    });

    // 6. 迟到按键归属
    check('迟到按键：不回答新试次，事件被拒绝留痕', function () {
      var session = new Engine.Session({ seed: 'selftest', totalTrials: 4, responseWindowMs: 2000, gapMs: 800 });
      session.start(0, { frame: 1 }); // T1 window [0,2000]
      var t1 = session.current;
      var rLate1 = session.handleInput({ choice: 'L', eventTime: 2050, source: 'key', key: 'ArrowLeft' });
      // 2050 泵送后 T1 已超时、进入 gap
      assert(rLate1.accepted === false && rLate1.code === 'late_for_previous_trial', '应判为上一试次迟到: ' + rLate1.code);
      assert(t1.status === 'timeout', 'T1 仍为超时');
      session.tick(2900, { frame: 2 }); // 间隙于 2850 结束 → T2 在 2900 呈现，窗口 [2900,4900]
      var t2 = session.current;
      assert(t2.id === 'T0002', '应进入 T2');
      var rStale = session.handleInput({ choice: 'R', eventTime: 2050, source: 'key', key: 'ArrowRight' });
      assert(rStale.accepted === false && rStale.code === 'event_before_window', '旧时间戳事件应被拒: ' + rStale.code);
      assert(t2.response === null, 'T2 未被旧事件作答');
      var rOk = session.handleInput({ choice: t2.sideBright, eventTime: 3000, source: 'key' });
      assert(rOk.accepted === true && rOk.trialId === 'T0002', '新窗口内有效事件应采纳');
      return 'rejected=' + rLate1.code + ',' + rStale.code + '; T2 answered at 3000';
    });

    // 7. 暂停恢复重新呈现
    check('暂停恢复：同刺激重新呈现 + 全新窗口', function () {
      var session = new Engine.Session({ seed: 'selftest', totalTrials: 3, responseWindowMs: 4000, gapMs: 500 });
      session.start(0, { frame: 1 });
      var t = session.current;
      var seedBefore = t.texture.seed;
      session.pause(1000);
      session.resume(1500, { frame: 42 });
      assert(t.presentations.length === 2, '应有两次呈现记录');
      assert(t.windows.length === 2, '应有两个窗口记录');
      assert(t.windows[0].status === 'superseded', '旧窗口作废');
      assert(t.windows[1].openedAt === 1500 && t.windows[1].endAt === 5500, '新窗口完整 4000ms');
      assert(t.presentations[1].frame === 42 && t.presentations[1].reason === 'pause_resume');
      assert(t.texture.seed === seedBefore, '刺激种子不变（同一块纹理）');
      var r = session.handleInput({ choice: t.sideBright, eventTime: 2000 });
      assert(r.accepted, '新窗口内作答应被采纳');
      return 'presentations=2 windows=2 newEnd=5500';
    });

    // 8. 双阶梯独立状态
    check('双阶梯独立：交替槽位 + 状态互不影响', function () {
      var session = new Engine.Session({ seed: 'selftest', totalTrials: 6, catchEvery: 0, responseWindowMs: 60000, gapMs: 1 });
      session.start(0); // T1 A
      session.handleInput({ choice: session.current.sideBright, eventTime: 1 });   // A correct 1/2
      session.tick(2, { frame: 2 }); // → T2 B
      session.handleInput({ choice: session.current.sideBright === 'L' ? 'R' : 'L', eventTime: 3 }); // B wrong → up
      session.tick(4, { frame: 3 }); // → T3 A
      session.handleInput({ choice: session.current.sideBright, eventTime: 5 });   // A correct 2 → down
      var a = session.staircases.A.snapshot(), b = session.staircases.B.snapshot();
      assert(a.level === Engine.round6(0.60 - 0.06), 'A 应下降到 0.54, got ' + a.level);
      assert(b.level === Engine.round6(0.12 + 0.06), 'B 应上升到 0.18, got ' + b.level);
      assert(a.correctStreak === 0 && b.correctStreak === 0, '计数各自归零');
      return 'A d=' + a.level + ' / B d=' + b.level;
    });

    // 9. 种子可复现
    check('种子可复现：同种子试次序列与纹理一致', function () {
      function runSeed(seed) {
        var s = new Engine.Session({ seed: seed, totalTrials: 8, catchEvery: 3, responseWindowMs: 1000, gapMs: 10 });
        var clock = 0;
        s.start(clock, { frame: 1 });
        var out = [];
        for (var i = 0; i < 8; i++) {
          var t = s.current;
          if (!t) break;
          out.push({ id: t.id, stair: t.staircaseId, bright: t.sideBright, seed: t.texture.seed, delta: t.delta, kind: t.kind });
          clock += 50; // 窗口内作答
          s.handleInput({ choice: t.sideBright, eventTime: clock });
          clock += 20; // 越过 gapEndsAt（作答时刻 + gapMs=10）
          s.tick(clock, { frame: i + 2 });
        }
        return out;
      }
      var x = JSON.stringify(runSeed('CLASS-2026'));
      var y = JSON.stringify(runSeed('CLASS-2026'));
      var z = JSON.stringify(runSeed('OTHER-SEED'));
      assert(x === y, '同种子必须完全一致');
      assert(x !== z, '不同种子序列应不同');
      var t0 = runSeed('CLASS-2026')[0];
      var tex = { seed: t0.seed, width: 64, height: 64, patternAmp: 20, meanBright: 150, meanDark: 106 };
      var pair1 = Texture.renderPair({ texture: tex, sideBright: 'L' });
      var pair2 = Texture.renderPair({ texture: tex, sideBright: 'L' });
      var same = true;
      for (var i = 0; i < pair1.left.data.length; i++) if (pair1.left.data[i] !== pair2.left.data[i]) { same = false; break; }
      assert(same, '同纹理种子像素必须一致');
      return '8 trials deterministic; texture pixels identical';
    });

    var passed = results.filter(function (r) { return r.ok; }).length;
    return { total: results.length, passed: passed, failed: results.length - passed, results: results };
  }

  return { run: run };
});
