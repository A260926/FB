/*!
 * engine.js — 自适应双阶梯核心（纯逻辑，无 DOM / 无定时器依赖）
 *
 * 规则（课程固定，不可由页面改写）：
 *   1. 每条阶梯各自维护状态；试次按 A,B,A,B 严格交替分配给两条阶梯。
 *   2. 同一阶梯上：连续答对 2 次 → 差异降低 1 个步长；答错 1 次 → 差异升高 1 个步长。
 *   3. 反转按“真正的强度变化方向”计数：移动被上下界截住、数值未变时，
 *      既不产生方向，也不计反转，且不更新 lastMoveDir。
 *   4. 累计 4 次反转后，步长减半（仅一次），之后按新步长继续。
 *   5. 捕获试次（catch）照常呈现与记录作答，但完全不调用阶梯更新。
 *   6. 超时是独立结局，绝不等同于答错，不触发任何阶梯移动。
 *   7. 所有输入按“当前开放回答窗口 + 事件时间戳”归属；上一试次的迟到按键
 *      要么落在无窗口间隙被拒绝，要么因时间戳早于新窗口开启被拒绝。
 *
 * 时间全部由调用方以单调毫秒（浏览器 performance.now() / 事件 timeStamp）注入，
 * 因此 Node 测试可以用虚拟时钟完整复现页面事件序列。
 */
(function (root, factory) {
  'use strict';
  var Rng = (typeof require === 'function') ? require('./rng.js') : root.PsychDemo.Rng;
  var api = factory(Rng);
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) {
    root.PsychDemo = root.PsychDemo || {};
    root.PsychDemo.Engine = api;
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (Rng) {
  'use strict';

  var VERSION = '1.0.0';

  /** 会话阶段：idle 未开始 / responding 刺激呈现且窗口开放 / gap 反馈-间隙 / paused 暂停 / finished 结束 */
  var PHASE = {
    IDLE: 'idle',
    RESPONDING: 'responding',
    GAP: 'gap',
    PAUSED: 'paused',
    FINISHED: 'finished'
  };

  var STAIR_IDS = ['A', 'B'];
  var DIR_ZH = { up: '升高（差异变大）', down: '降低（差异变小）' };
  var CHOICE_ZH = { L: '左', R: '右' };

  var DEFAULT_CONFIG = {
    seed: 'PSY-METHOD-2026',
    totalTrials: 32,          // 总试次数（含捕获）
    responseWindowMs: 4000,   // 每试次回答窗口时长
    gapMs: 1100,              // 作答/超时后的反馈 + 试次间隙
    minDelta: 0.03,           // 差异下界（归一化 0..1）
    maxDelta: 0.90,           // 差异上界
    startA: 0.60,             // 阶梯 A 初值：高差异（容易）
    startB: 0.12,             // 阶梯 B 初值：低差异（困难）
    step: 0.06,               // 初始步长（归一化单位；fixtures/sample.json 的约定同构）
    halveAfterReversals: 4,   // 固定规则：4 次反转后步长减半
    catchEvery: 6,            // 每 6 个试次（第 6,12,18…）为捕获试次；0 = 关闭
    catchDelta: 0.85,         // 捕获试次使用的高差异（探针，用于观察失误）
    grayScale: 200,           // 归一化差异 → 灰度级差的换算系数
    baseGray: 128,            // 纹理平均灰度中心
    textureSize: 256,         // 纹理画布内部分辨率（正方形边长）
    texturePatternAmp: 20     // 纹理图案相对平均灰度的幅度（灰度级）
  };

  function clamp(v, lo, hi) { return v < lo ? lo : (v > hi ? hi : v); }
  function round6(v) { return Math.round(v * 1e6) / 1e6; }
  function fmtNum(v, digits) {
    if (typeof v !== 'number' || !isFinite(v)) return String(v);
    return v.toFixed(digits == null ? 3 : digits).replace(/\.?0+$/, '');
  }
  function fmtMs(v) { return typeof v === 'number' && isFinite(v) ? (Math.round(v * 10) / 10).toString() + 'ms' : '—'; }
  function esc(s) {
    return String(s == null ? '' : s).replace(/[&<>"']/g, function (c) {
      return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c];
    });
  }

  function normalizeConfig(input) {
    var cfg = Object.assign({}, DEFAULT_CONFIG, input || {});
    ['totalTrials', 'responseWindowMs', 'gapMs', 'halveAfterReversals', 'catchEvery',
     'grayScale', 'baseGray', 'textureSize', 'texturePatternAmp'].forEach(function (k) {
      cfg[k] = Number(cfg[k]);
      if (!isFinite(cfg[k])) throw new Error('配置项 ' + k + ' 必须是数字');
    });
    ['minDelta', 'maxDelta', 'startA', 'startB', 'step', 'catchDelta'].forEach(function (k) {
      cfg[k] = Number(cfg[k]);
      if (!isFinite(cfg[k])) throw new Error('配置项 ' + k + ' 必须是数字');
    });
    if (cfg.minDelta >= cfg.maxDelta) throw new Error('minDelta 必须小于 maxDelta');
    if (cfg.step <= 0) throw new Error('步长 step 必须为正数');
    if (cfg.totalTrials < 1 || cfg.totalTrials > 200) throw new Error('总试次数需在 1..200 之间');
    if (cfg.responseWindowMs < 200 || cfg.responseWindowMs > 60000) throw new Error('回答窗口时长需在 200..60000ms');
    if (cfg.gapMs < 0 || cfg.gapMs > 20000) throw new Error('间隙时长不合理');
    if (cfg.halveAfterReversals < 1) throw new Error('反转减半阈值至少为 1');
    if (cfg.catchEvery < 0) throw new Error('catchEvery 不能为负（0 表示关闭）');
    [['startA'], ['startB'], ['catchDelta']].forEach(function (pair) {
      var k = pair[0];
      if (cfg[k] < cfg.minDelta - 1e-9 || cfg[k] > cfg.maxDelta + 1e-9) {
        throw new Error(k + '=' + cfg[k] + ' 超出边界 [' + cfg.minDelta + ',' + cfg.maxDelta + ']');
      }
    });
    cfg.seed = String(cfg.seed == null || cfg.seed === '' ? DEFAULT_CONFIG.seed : cfg.seed);
    cfg.textureSize = Math.max(64, Math.min(512, Math.round(cfg.textureSize)));
    return cfg;
  }

  /* ------------------------------------------------------------------ */
  /* Staircase：单条阶梯的独立状态机                                     */
  /* ------------------------------------------------------------------ */

  class Staircase {
    constructor(id, config, initialLevel) {
      this.id = id;
      this.min = config.minDelta;
      this.max = config.maxDelta;
      this.halveAfter = config.halveAfterReversals;
      this.initialLevel = round6(initialLevel);
      this.level = this.initialLevel;
      this.step = round6(config.step);
      this.reversals = 0;
      this.stepHalved = false;
      this.lastMoveDir = null; // 上一次“真正发生”的强度变化方向
      this.correctStreak = 0;   // 本阶梯上连续答对次数（仅计有效作答）
      this.moveAttempts = 0;
      this.effectiveMoves = 0;
      this.history = [];        // 每次规则移动（含被截断）的结构化记录
    }

    snapshot() {
      return {
        id: this.id,
        level: this.level,
        initialLevel: this.initialLevel,
        step: this.step,
        reversals: this.reversals,
        stepHalved: this.stepHalved,
        halveAfter: this.halveAfter,
        lastMoveDir: this.lastMoveDir,
        correctStreak: this.correctStreak,
        moveAttempts: this.moveAttempts,
        effectiveMoves: this.effectiveMoves
      };
    }

    toJSON() { return { snapshot: this.snapshot(), history: this.history }; }

    static restore(data, config) {
      var d = data && data.snapshot ? data.snapshot : data;
      var s = new Staircase(d.id || 'A', config, d.initialLevel != null ? d.initialLevel : config.startA);
      s.level = d.level;
      s.step = d.step;
      s.reversals = d.reversals || 0;
      s.stepHalved = !!d.stepHalved;
      s.lastMoveDir = d.lastMoveDir || null;
      s.correctStreak = d.correctStreak || 0;
      s.moveAttempts = d.moveAttempts || 0;
      s.effectiveMoves = d.effectiveMoves || 0;
      s.history = Array.isArray(data && data.history) ? data.history : [];
      return s;
    }

    /**
     * 应用一次有效作答（correct / wrong）。
     * 超时与捕获试次不得调用本方法。
     * 返回 { moved, change, reason, streak }。
     */
    answer(outcome, meta) {
      meta = meta || {};
      if (outcome === 'correct') {
        this.correctStreak += 1;
        if (this.correctStreak < 2) {
          return {
            moved: false, change: null, streak: this.correctStreak,
            reason: '阶梯 ' + this.id + '：连续答对 ' + this.correctStreak + '/2，' +
              '尚未达到“两次连对”，差异保持 ' + fmtNum(this.level) + '（不调整）。'
          };
        }
        this.correctStreak = 0;
        return this._move('down', meta);
      }
      if (outcome === 'wrong') {
        this.correctStreak = 0;
        return this._move('up', meta);
      }
      throw new Error('Staircase.answer 只接受 correct/wrong；超时必须走独立超时路径');
    }

    /** 尝试沿 intentDir 移动一个步长，并按“实际方向”处理截断与反转。 */
    _move(intentDir, meta) {
      var before = this.level;
      var stepBefore = this.step;
      var requested = round6(before + (intentDir === 'up' ? stepBefore : -stepBefore));
      var after = round6(clamp(requested, this.min, this.max));
      var clamped = requested !== after;
      var bound = clamped ? (requested > this.max ? 'max' : 'min') : null;
      var actualDir = after > before + 1e-12 ? 'up' : (after < before - 1e-12 ? 'down' : null);

      this.moveAttempts += 1;
      var reversal = false;
      var halved = false;
      var reversalIndex = this.reversals;
      var prevActualDir = this.lastMoveDir;

      if (actualDir) {
        this.effectiveMoves += 1;
        if (this.lastMoveDir && this.lastMoveDir !== actualDir) {
          reversal = true;
          this.reversals += 1;
          reversalIndex = this.reversals;
          if (!this.stepHalved && this.reversals >= this.halveAfter) {
            this.step = round6(this.step / 2);
            this.stepHalved = true;
            halved = true;
          }
        }
        // 只有真正发生的方向变化才成为“上一次方向”；截断未变时保留旧方向。
        this.lastMoveDir = actualDir;
      }
      this.level = after;

      var reason = this._buildReason({
        id: this.id,
        intentDir: intentDir, before: before, after: after, requested: requested,
        clamped: clamped, bound: bound, actualDir: actualDir,
        prevActualDir: prevActualDir,
        reversal: reversal, reversalIndex: reversalIndex,
        halveAfter: this.halveAfter,
        stepBefore: stepBefore, stepAfter: this.step, halved: halved
      });

      var change = {
        seq: this.history.length + 1,
        staircaseId: this.id,
        at: meta.at == null ? null : meta.at,
        trialId: meta.trialId || null,
        intentDir: intentDir,
        before: before, after: after, requested: requested,
        stepBefore: stepBefore, stepAfter: this.step,
        clamped: clamped, bound: bound,
        actualDir: actualDir,
        reversal: reversal,
        reversalsAfter: this.reversals,
        stepHalved: halved,
        reason: reason
      };
      this.history.push(change);
      return { moved: !!actualDir, change: change, reason: reason, streak: this.correctStreak };
    }

    _buildReason(c) {
      var id = c.id;
      var parts = [];
      var rule = c.intentDir === 'down'
        ? '连续答对 2 次 → 尝试降低差异'
        : '答错 1 次 → 尝试升高差异';
      parts.push('阶梯 ' + id + '：' + rule + '，步长 ' + fmtNum(c.stepBefore) +
        '，目标值 ' + fmtNum(c.requested) + '。');

      if (c.clamped) {
        var boundZh = c.bound === 'max' ? '上界 ' + fmtNum(this.max) : '下界 ' + fmtNum(this.min);
        if (c.actualDir) {
          // 请求目标超出边界被拉回，但当前值与移动前不同 → 仍是一次真实（部分）移动
          parts.push('目标值 ' + fmtNum(c.requested) + ' 超出' + (c.bound === 'max' ? '上界' : '下界') +
            '，被截断为 ' + fmtNum(c.after) + '（' + boundZh + '）；相对当前值 ' + fmtNum(c.before) +
            ' 仍发生真实' + DIR_ZH[c.actualDir] + '变化，按真实方向参与反转计数。');
        } else {
          parts.push('目标被' + (c.bound === 'max' ? '上界' : '下界') + '截断到 ' + fmtNum(c.after) +
            '（' + boundZh + '），强度数值未变。');
          parts.push('没有真正的强度变化方向，不计反转，阶梯维持 ' + fmtNum(c.before) + '。');
        }
      } else {
        parts.push('差异 ' + fmtNum(c.before) + ' → ' + fmtNum(c.after) +
          '（实际方向：' + DIR_ZH[c.actualDir] + '）。');
      }

      if (c.reversal) {
        parts.push('实际变化方向由「' + DIR_ZH[c.prevActualDir] + '」反转为「' + DIR_ZH[c.actualDir] +
          '」，按真实强度方向计为第 ' + c.reversalIndex + ' 次反转。');
      }
      if (c.halved) {
        parts.push('已累计 ' + c.halveAfter + ' 次反转，步长减半：' +
          fmtNum(c.stepBefore) + ' → ' + fmtNum(c.stepAfter) + '（后续移动使用新步长）。');
      }
      return parts.join('');
    }
  }

  /* ------------------------------------------------------------------ */
  /* Session：试次编排、记录、输入归属、暂停恢复、序列化                 */
  /* ------------------------------------------------------------------ */

  class Session {
    constructor(config, options) {
      options = options || {};
      this.config = normalizeConfig(config);
      this.version = VERSION;
      this.sessionId = options.sessionId || ('S-' + Rng.hashSeed(this.config.seed + '@' + Date.now()));
      this.rng = Rng.mulberry32(Rng.seedFromText(this.config.seed + '::session-rng'));

      this.staircases = {
        A: new Staircase('A', this.config, this.config.startA),
        B: new Staircase('B', this.config, this.config.startB)
      };

      this.phase = PHASE.IDLE;
      this.pausedFrom = null;
      this.pausedAt = null;
      this.trials = [];
      this.log = [];
      this.inputTrace = [];
      this.current = null;
      this.gapEndsAt = null;
      this.catchNext = false;
      this.lastFrameInfo = null;
      this._listeners = new Set();

      if (!options.silent) {
        this._addLog({
          kind: 'session_created', at: null,
          title: '会话已创建',
          detail: '种子「' + this.config.seed + '」；A 初值 ' + fmtNum(this.config.startA) +
            '、B 初值 ' + fmtNum(this.config.startB) + '；步长 ' + fmtNum(this.config.step) +
            '；每 ' + this.config.catchEvery + ' 试次一个捕获（' + (this.config.catchEvery ? '开启' : '关闭') + '）。'
        });
      }
    }

    /* ---------------- 事件订阅 ---------------- */
    on(listener) {
      this._listeners.add(listener);
      return () => this._listeners.delete(listener);
    }
    _emit(event) {
      var payload = Object.assign({ type: 'state', at: null }, event);
      this._listeners.forEach(function (fn) { try { fn(payload); } catch (e) { /* 监听器异常不影响引擎 */ } });
    }

    _addLog(entry) {
      entry.seq = this.log.length + 1;
      if (entry.at == null) entry.at = null;
      this.log.push(entry);
      this._emit({ type: 'log', entry: entry });
      return entry;
    }

    /* ---------------- 配置 / 状态查询 ---------------- */
    get totalPlanned() { return this.config.totalTrials; }
    get completedCount() { return this.trials.filter(function (t) { return t.status !== 'presented'; }).length; }
    get lastClosedTrial() { return this.trials[this.trials.length - 1] || null; }

    activeWindow(trial) {
      var t = trial || this.current;
      if (!t || !t.windows.length) return null;
      for (var i = t.windows.length - 1; i >= 0; i--) {
        if (t.windows[i].status === 'open') return t.windows[i];
      }
      return t.windows[t.windows.length - 1] || null;
    }

    stairSnapshot() {
      return { A: this.staircases.A.snapshot(), B: this.staircases.B.snapshot() };
    }

    markNextCatch() {
      this.catchNext = true;
      this._addLog({
        kind: 'catch_armed', at: null,
        title: '已标记下一试次为捕获试次',
        detail: '下一试次仍占用交替阶梯槽位并完整记录呈现帧/窗口/阶梯，但作答不更新任何阶梯。'
      });
      this._emit({ type: 'state' });
    }

    /* ---------------- 生命周期 ---------------- */

    /** 从 idle（或载入后的待继续状态）开始；paused 时等价于 resume。 */
    start(now, frameInfo) {
      if (this.phase === PHASE.FINISHED) return { started: false, reason: 'finished' };
      if (this.phase === PHASE.RESPONDING || this.phase === PHASE.GAP) return { started: false, reason: 'running' };
      if (this.phase === PHASE.PAUSED) return this.resume(now, frameInfo);
      this.lastFrameInfo = frameInfo || null;
      this._addLog({
        kind: 'session_start', at: now,
        title: '演示开始',
        detail: 'A/B 两条阶梯按试次严格交替（第 1、3、5… 试次归 A，第 2、4、6… 归 B）；' +
          '规则：连对 2 次降差异、错 1 次升差异；第 ' + this.config.halveAfterReversals +
          ' 次真实反转后步长减半。所有纹理与左右位置由种子可复现生成。'
      });
      this.beginTrial(now, frameInfo);
      this._emit({ type: 'state' });
      return { started: true };
    }

    /** 时钟泵：浏览器 rAF 每帧调用；测试用虚拟时钟调用。 */
    tick(now, frameInfo) {
      if (frameInfo) this.lastFrameInfo = frameInfo;
      if (this.phase === PHASE.RESPONDING) {
        var w = this.activeWindow();
        if (w && now >= w.endAt) this._resolveTimeout(now);
      } else if (this.phase === PHASE.GAP) {
        if (now >= this.gapEndsAt) {
          if (this.trials.length >= this.config.totalTrials) this.finish(now);
          else this.beginTrial(now, this.lastFrameInfo);
        }
      }
      return this.phase;
    }

    pause(now) {
      if (this.phase === PHASE.IDLE || this.phase === PHASE.FINISHED || this.phase === PHASE.PAUSED) {
        return { paused: false, phase: this.phase };
      }
      // 先泵送时钟：若窗口恰好在暂停前到期，应按超时落账，而不是被暂停吞掉。
      this.tick(now, this.lastFrameInfo);
      if (this.phase !== PHASE.RESPONDING && this.phase !== PHASE.GAP) {
        return { paused: false, phase: this.phase };
      }
      this.pausedFrom = this.phase;
      this.pausedAt = now;
      this.phase = PHASE.PAUSED;
      var detail = this.pausedFrom === PHASE.RESPONDING
        ? '回答窗口计时冻结。恢复时不会沿用旧窗口：当前未完成刺激将按相同种子重新呈现，' +
          '并开启一个完整的新回答窗口（旧窗口标记为 superseded，仍独立保留在记录中）。'
        : '当前处于反馈/试次间隙。恢复后重新开始完整间隙计时，再进入下一试次。';
      this._addLog({ kind: 'paused', at: now, title: '已暂停', detail: detail });
      this._emit({ type: 'state' });
      return { paused: true, pausedFrom: this.pausedFrom };
    }

    resume(now, frameInfo) {
      if (this.phase !== PHASE.PAUSED) return { resumed: false, phase: this.phase };
      this.lastFrameInfo = frameInfo || this.lastFrameInfo;
      var from = this.pausedFrom;
      this.phase = from || PHASE.GAP;

      if (from === PHASE.RESPONDING && this.current) {
        var t = this.current;
        var oldW = this.activeWindow(t);
        if (oldW && oldW.status === 'open') {
          oldW.status = 'superseded';
          oldW.closedAt = now;
          oldW.closeReason = 'pause_resume_represent';
        }
        var opened = this._openPresentation(t, now, this.lastFrameInfo, 'pause_resume');
        this._addLog({
          kind: 'presentation_restart', at: now, trialId: t.id, staircaseId: t.staircaseId,
          title: '恢复后重新呈现 ' + t.id + '（阶梯 ' + t.staircaseId + '）',
          detail: '刺激参数与纹理种子不变（' + t.texture.seed + '），因此是同一块合成纹理的重新呈现；' +
            '旧回答窗口 #' + (oldW ? oldW.seq : '?') + '（截止 ' + fmtMs(oldW && oldW.endAt) +
            '）作废，新呈现帧 #' + (opened.p.frame == null ? '?' : opened.p.frame) +
            '，新窗口 #' + opened.w.seq + ' 时长 ' + this.config.responseWindowMs +
            'ms，截止 ' + fmtMs(opened.w.endAt) + '。'
        });
      } else {
        this.gapEndsAt = now + this.config.gapMs;
        this._addLog({
          kind: 'resumed', at: now,
          title: '已恢复（间隙）',
          detail: '重新开始 ' + this.config.gapMs + 'ms 反馈/间隙计时，随后呈现下一试次。'
        });
      }
      this.pausedFrom = null;
      this.pausedAt = null;
      this._emit({ type: 'state' });
      return { resumed: true };
    }

    finish(now) {
      if (this.phase === PHASE.FINISHED) return;
      this.phase = PHASE.FINISHED;
      this.gapEndsAt = null;
      var s = this.stairSnapshot();
      this._addLog({
        kind: 'session_finished', at: now,
        title: '演示结束',
        detail: '共记录 ' + this.trials.length + ' 个试次；阶梯 A：差异 ' + fmtNum(s.A.level) +
          '、反转 ' + s.A.reversals + ' 次、步长 ' + fmtNum(s.A.step) +
          (s.A.stepHalved ? '（已减半）' : '') + '；阶梯 B：差异 ' + fmtNum(s.B.level) +
          '、反转 ' + s.B.reversals + ' 次、步长 ' + fmtNum(s.B.step) +
          (s.B.stepHalved ? '（已减半）' : '') + '。可保存会话 JSON 后继续演示。'
      });
      this._emit({ type: 'finished' });
    }

    /* ---------------- 试次构建 ---------------- */

    beginTrial(now, frameInfo) {
      if (this.trials.length >= this.config.totalTrials) { this.finish(now); return null; }
      var index = this.trials.length;
      var stairId = STAIR_IDS[index % 2]; // 严格交错：偶数序 A，奇数序 B
      var stair = this.staircases[stairId];

      var isCatch = this.catchNext ||
        (this.config.catchEvery > 0 && (index + 1) % this.config.catchEvery === 0);
      this.catchNext = false;
      var kind = isCatch ? 'catch' : 'normal';

      var delta = kind === 'catch' ? this.config.catchDelta : stair.level;
      var tSeed = Rng.trialSeed(this.config.seed, index, stairId);
      var trnd = Rng.mulberry32(tSeed);
      var sideBright = trnd() < 0.5 ? 'L' : 'R';
      var patternSeed = Rng.mix32(tSeed, Rng.seedFromText('texture-pattern'));

      var grayDelta = Math.round(delta * this.config.grayScale);
      var base = this.config.baseGray;
      var meanBright = clamp(Math.round(base + grayDelta / 2), 0, 255);
      var meanDark = clamp(Math.round(base - grayDelta / 2), 0, 255);

      var trial = {
        id: 'T' + String(index + 1).padStart(4, '0'),
        index: index,
        staircaseId: stairId,
        assignedBy: 'alternating-A-B',
        kind: kind,
        status: 'presented', // presented | answered_correct | answered_wrong | timeout
        sideBright: sideBright,
        delta: round6(delta),
        deltaSource: kind === 'catch' ? 'catchDelta' : 'staircaseLevel',
        texture: {
          seed: patternSeed,
          trialSeed: tSeed,
          width: this.config.textureSize,
          height: this.config.textureSize,
          grayDelta: grayDelta,
          meanBright: meanBright,
          meanDark: meanDark,
          baseGray: base,
          patternAmp: this.config.texturePatternAmp
        },
        presentations: [],
        windows: [],
        response: null,
        resolution: null,
        createdAt: now
      };

      this.trials.push(trial);
      this.current = trial;
      this.phase = PHASE.RESPONDING;
      this._openPresentation(trial, now, frameInfo, 'initial');

      this._addLog({
        kind: 'trial_presented', at: now, trialId: trial.id, staircaseId: stairId,
        title: '呈现 ' + trial.id + ' · 阶梯 ' + stairId + (kind === 'catch' ? ' · 捕获试次' : ''),
        detail: '交错槽位 ' + (index % 2 === 0 ? 'A（第 ' + (Math.floor(index / 2) + 1) + ' 个 A 试次）' : 'B（第 ' + (Math.floor(index / 2) + 1) + ' 个 B 试次）') +
          '；真实亮侧：' + CHOICE_ZH[sideBright] + '；差异 d=' + fmtNum(delta) +
          '（灰度级差 ' + grayDelta + '，亮均值 ' + meanBright + '/暗均值 ' + meanDark + '）；' +
          '纹理种子 ' + patternSeed + '；回答窗口 ' + this.config.responseWindowMs + 'ms。'
      });
      this._emit({ type: 'trial-started', trial: trial });
      return trial;
    }

    _openPresentation(trial, now, frameInfo, reason) {
      var pres = {
        seq: trial.presentations.length + 1,
        at: now,
        frame: frameInfo && frameInfo.frame != null ? frameInfo.frame : null,
        frameSource: 'requestAnimationFrame 序号（首次绘制该帧时记录）',
        reason: reason
      };
      trial.presentations.push(pres);
      var win = {
        seq: trial.windows.length + 1,
        token: trial.id + '#W' + (trial.windows.length + 1),
        openedAt: now,
        durationMs: this.config.responseWindowMs,
        endAt: now + this.config.responseWindowMs,
        closedAt: null,
        closeReason: null,
        status: 'open' // open | closed | superseded
      };
      trial.windows.push(win);
      return { p: pres, w: win };
    }

    /* ---------------- 输入归属（页面事件的唯一入口） ---------------- */

    /**
     * 处理一次页面作答事件。
     * raw: { choice:'L'|'R', eventTime?:number, at?:number, source?:'key'|'pointer',
     *        key?:string, frame?:number }
     * 判定顺序：泵送时钟 → 阶段/窗口归属 → 时间戳落在窗口内 → 采纳或拒绝并留痕。
     */
    handleInput(raw) {
      raw = raw || {};
      var choice = raw.choice;
      if (choice !== 'L' && choice !== 'R') {
        throw new Error('handleInput: choice 必须是 L 或 R');
      }
      var now = typeof raw.at === 'number' ? raw.at
        : (typeof raw.eventTime === 'number' ? raw.eventTime : null);
      if (now == null) now = (typeof performance !== 'undefined' && performance.now) ? performance.now() : Date.now();
      var eventTime = typeof raw.eventTime === 'number' ? raw.eventTime : now;

      var trace = {
        seq: this.inputTrace.length + 1,
        at: now, eventTime: eventTime, choice: choice,
        source: raw.source || 'unknown', key: raw.key || null,
        frame: raw.frame != null ? raw.frame : null,
        result: null
      };
      this.inputTrace.push(trace);

      // 先按事件时刻泵送时钟：到期窗口先落超时账，再判断归属。
      this.tick(now, raw.frame != null ? { frame: raw.frame } : this.lastFrameInfo);

      var attr = this._attribute(now);
      trace.attribution = attr;

      if (!attr.ok) {
        var entry = this._addLog({
          kind: 'input_rejected', at: now,
          trialId: attr.trialId || (this.current && this.current.id) || null,
          staircaseId: attr.staircaseId || (this.current && this.current.staircaseId) || null,
          title: '输入被拒绝：' + attr.code,
          detail: attr.message
        });
        trace.result = 'rejected:' + attr.code;
        trace.logSeq = entry.seq;
        this._emit({ type: 'input-rejected', trace: trace, attribution: attr });
        return { accepted: false, code: attr.code, attribution: attr, trace: trace };
      }

      var t = this.current;
      var w = this.activeWindow(t);
      var correct = choice === t.sideBright;

      var response = {
        choice: choice,
        correct: correct,
        at: now,
        eventTime: eventTime,
        source: raw.source || 'unknown',
        key: raw.key || null,
        frame: raw.frame != null ? raw.frame : null,
        windowToken: w.token,
        trialId: t.id
      };
      t.response = response;
      t.status = correct ? 'answered_correct' : 'answered_wrong';
      w.closedAt = now;
      w.closeReason = 'answer';
      w.status = 'closed';

      var resolution = this._resolveTrial(t, correct ? 'correct' : 'wrong', now);
      t.resolution = resolution;

      this.phase = PHASE.GAP;
      this.gapEndsAt = now + this.config.gapMs;

      this._addLog({
        kind: 'response', at: now, trialId: t.id, staircaseId: t.staircaseId,
        title: t.id + ' 作答：选择' + CHOICE_ZH[choice] + '侧 → ' + (correct ? '正确 ✓' : '错误 ✗'),
        detail: '事件时间 ' + fmtMs(eventTime) + '，归属窗口 ' + w.token +
          '（' + fmtMs(w.openedAt) + '–' + fmtMs(w.endAt) + '），输入来源 ' + response.source +
          (response.key ? '（键 ' + response.key + '）' : '') + '；亮侧实为' + CHOICE_ZH[t.sideBright] + '。'
      });
      this._emit({ type: 'trial-resolved', trial: t, response: response });
      this._emit({ type: 'state' });
      return { accepted: true, trialId: t.id, correct: correct, resolution: resolution, trace: trace };
    }

    _attribute(now) {
      if (this.phase === PHASE.PAUSED) {
        return {
          ok: false, code: 'paused', trialId: this.current && this.current.id,
          staircaseId: this.current && this.current.staircaseId,
          message: '会话处于暂停状态，所有按键/点击忽略；恢复后会重新呈现当前刺激并开启新窗口，请对新窗口作答。'
        };
      }
      if (this.phase === PHASE.FINISHED) {
        return { ok: false, code: 'finished', message: '会话已结束，输入不再归属任何试次。' };
      }
      var t = this.current;
      if (this.phase !== PHASE.RESPONDING || !t) {
        var last = t || this.trials[this.trials.length - 1];
        var lw = last ? (last.windows[last.windows.length - 1] || null) : null;
        var why = '当前没有开放的回答窗口（处于反馈/试次间隙或尚未开始）。';
        if (last && lw && lw.closedAt != null && now >= lw.endAt) {
          why = '上一试次 ' + last.id + '（阶梯 ' + last.staircaseId + '）的回答窗口 #' + lw.seq +
            ' 已于 ' + fmtMs(lw.endAt) + ' 关闭（' + (lw.closeReason === 'timeout' ? '超时' : '已作答') +
            '）；事件时间 ' + fmtMs(now) + ' 的迟到输入不会回答任何新试次，已拒绝并留痕。';
          return { ok: false, code: 'late_for_previous_trial', trialId: last.id, staircaseId: last.staircaseId, message: why };
        }
        return {
          ok: false, code: 'input_during_gap', trialId: last && last.id, staircaseId: last && last.staircaseId,
          message: why + ' 该输入不归属任何试次。'
        };
      }
      var w = this.activeWindow(t);
      if (!w || w.status !== 'open') {
        return { ok: false, code: 'no_open_window', trialId: t.id, staircaseId: t.staircaseId, message: t.id + ' 没有开放窗口。' };
      }
      if (now < w.openedAt) {
        return {
          ok: false, code: 'event_before_window', trialId: t.id, staircaseId: t.staircaseId, windowToken: w.token,
          message: '事件时间 ' + fmtMs(now) + ' 早于 ' + t.id + ' 当前窗口 #' + w.seq +
            ' 的开启时刻 ' + fmtMs(w.openedAt) + '；这是属于更早试次/旧窗口的迟到事件，' +
            '不得回答新试次，已拒绝。新窗口截止 ' + fmtMs(w.endAt) + '。'
        };
      }
      if (now > w.endAt) {
        return {
          ok: false, code: 'event_after_window_deadline', trialId: t.id, staircaseId: t.staircaseId, windowToken: w.token,
          message: '事件时间 ' + fmtMs(now) + ' 晚于 ' + t.id + ' 窗口截止 ' + fmtMs(w.endAt) +
            '；该输入按迟到处理，不计作答（超时将独立落账，不会伪装成答错）。'
        };
      }
      return { ok: true, code: 'attributed', trialId: t.id, staircaseId: t.staircaseId, windowToken: w.token, window: w };
    }

    _resolveTrial(t, outcome, now) {
      var stair = this.staircases[t.staircaseId];

      if (t.kind === 'catch') {
        var snap = stair.snapshot();
        var reason = '捕获试次 ' + t.id + ' 占用阶梯 ' + t.staircaseId + ' 的交错槽位；本次作答为' +
          (outcome === 'correct' ? '正确' : '错误') + '，但按教学规则捕获试次不更新阶梯——' +
          'level=' + fmtNum(snap.level) + '、step=' + fmtNum(snap.step) + '、reversals=' + snap.reversals +
          '、streak=' + snap.correctStreak + ' 全部保持不变。';
        this._addLog({
          kind: 'catch_skip', at: now, trialId: t.id, staircaseId: t.staircaseId,
          title: '捕获试次：不更新阶梯',
          detail: reason, stairSnapshot: snap
        });
        return { outcome: outcome, catch: true, staircaseUpdated: false, change: null, reason: reason };
      }

      var r = stair.answer(outcome, { at: now, trialId: t.id });
      var change = r.change || null;
      this._addLog({
        kind: 'stair_change', at: now, trialId: t.id, staircaseId: t.staircaseId,
        title: change
          ? ('阶梯 ' + t.staircaseId + ' ' + (change.actualDir ? DIR_ZH[change.actualDir] : '尝试被截断·数值未变'))
          : ('阶梯 ' + t.staircaseId + ' 连续正确计数 ' + r.streak + '/2，维持差异'),
        detail: r.reason, change: change
      });
      return {
        outcome: outcome, catch: false,
        staircaseUpdated: !!change && !!change.actualDir,
        moved: r.moved, change: change, reason: r.reason
      };
    }

    _resolveTimeout(now) {
      var t = this.current;
      if (!t) return;
      var w = this.activeWindow(t);
      if (w) {
        w.closedAt = w.endAt;
        w.closeReason = 'timeout';
        w.status = 'closed';
      }
      t.status = 'timeout';
      t.response = null; // 超时没有作答，绝不构造 {correct:false}
      var snap = this.staircases[t.staircaseId].snapshot();
      var reason = '回答窗口 #' + (w ? w.seq : '?') + ' 于 ' + fmtMs(w ? w.endAt : now) +
        ' 关闭且无有效输入；超时作为独立结局记录，不计为答错、不升高/降低阶梯、' +
        '不改变反转计数。阶梯 ' + t.staircaseId + ' 状态保持：d=' + fmtNum(snap.level) +
        '，step=' + fmtNum(snap.step) + '，reversals=' + snap.reversals + '。';
      t.resolution = { outcome: 'timeout', catch: t.kind === 'catch', staircaseUpdated: false, change: null, reason: reason };
      this._addLog({
        kind: 'timeout', at: now, trialId: t.id, staircaseId: t.staircaseId,
        title: t.id + ' 超时（独立记录，非答错）',
        detail: reason, stairSnapshot: snap
      });
      this.phase = PHASE.GAP;
      this.gapEndsAt = now + this.config.gapMs;
      this._emit({ type: 'timeout', trial: t });
      this._emit({ type: 'state' });
    }

    /* ---------------- 序列化 / 反序列化（保存会话继续演示） ---------------- */

    toJSON() {
      return {
        app: 'adaptive-staircase-demo',
        formatVersion: VERSION,
        sessionId: this.sessionId,
        savedAt: new Date().toISOString(),
        seed: this.config.seed,
        config: this.config,
        phase: this.phase,
        pausedFrom: this.pausedFrom,
        pausedAt: this.pausedAt,
        catchNext: this.catchNext,
        gapEndsAt: this.gapEndsAt,
        currentId: this.current ? this.current.id : null,
        trials: this.trials,
        log: this.log,
        inputTrace: this.inputTrace,
        staircases: {
          A: this.staircases.A.toJSON(),
          B: this.staircases.B.toJSON()
        },
        rngState: this.rng.getState()
      };
    }

    static fromJSON(data) {
      if (!data || data.app !== 'adaptive-staircase-demo' || !data.config) {
        throw new Error('不是本演示的会话文件（缺少 app/config 标识）');
      }
      var s = new Session(data.config, { silent: true, sessionId: data.sessionId });
      s.log = Array.isArray(data.log) ? data.log : [];
      s.trials = Array.isArray(data.trials) ? data.trials : [];
      s.inputTrace = Array.isArray(data.inputTrace) ? data.inputTrace : [];
      s.staircases.A = Staircase.restore(data.staircases && data.staircases.A, s.config);
      s.staircases.B = Staircase.restore(data.staircases && data.staircases.B, s.config);
      s.catchNext = !!data.catchNext;
      s.gapEndsAt = data.gapEndsAt == null ? null : data.gapEndsAt;
      s.current = data.currentId ? (s.trials.filter(function (t) { return t.id === data.currentId; })[0] || null) : null;
      if (data.rngState != null && typeof s.rng.setState === 'function') s.rng.setState(data.rngState);

      // 载入时把“进行中”的会话统一落到 paused：用户点继续后按暂停-恢复语义
      // 重新呈现未完成刺激并开新窗口，绝不沿用旧页面的过期窗口。
      if (data.phase === PHASE.FINISHED) {
        s.phase = PHASE.FINISHED;
        s.pausedFrom = null;
      } else if (data.phase === PHASE.GAP) {
        s.phase = PHASE.PAUSED;
        s.pausedFrom = PHASE.GAP;
      } else {
        s.phase = PHASE.PAUSED;
        s.pausedFrom = data.pausedFrom === PHASE.GAP ? PHASE.GAP : PHASE.RESPONDING;
      }
      s._addLog({
        kind: 'session_loaded', at: null,
        title: '会话已从文件载入',
        detail: '已恢复 ' + s.trials.length + ' 个试次与两条阶梯状态；点击“继续演示”后，' +
          (s.pausedFrom === PHASE.RESPONDING ? '当前未完成刺激将重新呈现并开启全新回答窗口。' : '将重新开始间隙计时。')
      });
      return s;
    }
  }

  return {
    VERSION: VERSION,
    PHASE: PHASE,
    STAIR_IDS: STAIR_IDS,
    DEFAULT_CONFIG: DEFAULT_CONFIG,
    DIR_ZH: DIR_ZH,
    CHOICE_ZH: CHOICE_ZH,
    clamp: clamp,
    round6: round6,
    fmtNum: fmtNum,
    fmtMs: fmtMs,
    esc: esc,
    normalizeConfig: normalizeConfig,
    Staircase: Staircase,
    Session: Session,
    createSession: function (config, options) { return new Session(config, options); },
    deserialize: function (json) { return Session.fromJSON(typeof json === 'string' ? JSON.parse(json) : json); }
  };
});
