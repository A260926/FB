/*!
 * participant.js — 受试页控制器
 *
 * 职责：
 *   - 用 requestAnimationFrame 帧循环驱动 Session.tick（窗口到期、间隙推进），
 *     每帧递增 frameCount，并把“首次绘制该刺激的帧号”写入试次呈现记录；
 *   - 把键盘（←/→、A/D）与两块纹理的点击事件统一交给 Session.handleInput，
 *     事件归属完全由引擎按时间戳 + 开放窗口判定；忽略 e.repeat 自动重复；
 *   - 渲染纹理、倒计时条、反馈、阶梯状态卡、事件原因流、各类覆盖层；
 *   - 保存/载入会话 JSON、localStorage 自动保存、通过 DemoBus 向教员台广播快照。
 *
 * createParticipantController 不直接访问 document，DOM 元素与时钟/定时器均由
 * bootParticipant 注入；Node 测试可传入假元素与虚拟事件，直接调用 keyHandler
 * 验证“页面事件归属”。
 */
(function (root, factory) {
  'use strict';
  var Engine = (typeof require === 'function') ? require('./engine.js') : root.PsychDemo.Engine;
  var Texture = (typeof require === 'function') ? require('./texture.js') : root.PsychDemo.Texture;
  var BusMod = (typeof require === 'function') ? require('./bus.js') : root.PsychDemo.Bus;
  var api = factory(Engine, Texture, BusMod);
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) {
    root.PsychDemo = root.PsychDemo || {};
    root.PsychDemo.Participant = api;
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (Engine, Texture, BusMod) {
  'use strict';

  var KEYS = (BusMod && BusMod.KEYS) || {
    CONFIG: 'psychdemo:config:v1', SNAPSHOT: 'psychdemo:snapshot:v1',
    COMMAND: 'psychdemo:command:v1', AUTOSAVE: 'psychdemo:autosave:v1'
  };

  function elText(el, text) { if (el) el.textContent = text; }
  function elHtml(el, html) { if (el) el.innerHTML = html; }
  function elShow(el, show) { if (el && el.classList) el.classList.toggle('hidden', !show); }

  function createParticipantController(options) {
    options = options || {};
    var session = options.session;
    if (!session) throw new Error('createParticipantController 需要 session');
    var els = options.els || {};
    var env = Object.assign({
      now: function () {
        if (typeof performance !== 'undefined' && typeof performance.now === 'function') return performance.now();
        return Date.now();
      },
      raf: function (cb) { return typeof requestAnimationFrame !== 'undefined' ? requestAnimationFrame(cb) : 0; },
      cancelRaf: function (id) { if (typeof cancelAnimationFrame !== 'undefined') cancelAnimationFrame(id); },
      storage: null, // 浏览器引导时注入 localStorage；测试注入 null 即可完全隔离
      bus: options.bus || null
    }, options.env || {});

    var frameCount = 0;
    var rafId = 0;
    var loopRunning = false;
    var lastPaintedKey = null;
    var lastFeedSeq = 0;
    var lastStairSig = '';
    var snapshotTimer = null;

    /* ---------------- 渲染 ---------------- */

    function paintCurrentTrial(trial) {
      try {
        var pair = Texture.renderPair(trial);
        Texture.paintToCanvas(els.canvasL, pair.left);
        Texture.paintToCanvas(els.canvasR, pair.right);
        if (els.patchL) {
          els.patchL.setAttribute && els.patchL.setAttribute('aria-label', '左侧合成灰度纹理，按左箭头或点击选择：左侧更亮');
        }
        if (els.patchR) {
          els.patchR.setAttribute && els.patchR.setAttribute('aria-label', '右侧合成灰度纹理，按右箭头或点击选择：右侧更亮');
        }
      } catch (e) {
        // 渲染失败不应打断状态机；错误进入事件流便于课堂排查
        session._addLog && session._addLog({ kind: 'render_error', at: env.now(), title: '纹理渲染异常', detail: String(e && e.message || e) });
      }
    }

    function renderStairCards(force) {
      var snap = session.stairSnapshot();
      var sig = JSON.stringify(snap);
      if (!force && sig === lastStairSig) return; // 状态未变不重建 DOM
      lastStairSig = sig;
      ['A', 'B'].forEach(function (id) {
        var s = snap[id];
        var node = els['stairCard' + id];
        if (!node) return;
        var grayDelta = Math.round(s.level * session.config.grayScale);
        elHtml(node,
          '<div class="stair-head"><span class="stair-badge stair-' + id.toLowerCase() + '">阶梯 ' + id + '</span>' +
          '<span class="stair-dir">' + (s.lastMoveDir ? Engine.DIR_ZH[s.lastMoveDir] : '尚未移动') + '</span></div>' +
          '<div class="stair-grid">' +
          cell('当前差异 d', Engine.fmtNum(s.level)) +
          cell('灰度级差', String(grayDelta)) +
          cell('步长', Engine.fmtNum(s.step) + (s.stepHalved ? '（已减半）' : '')) +
          cell('反转次数', s.reversals + ' / ' + session.config.halveAfterReversals) +
          cell('连对计数', s.correctStreak + ' / 2') +
          cell('有效移动', String(s.effectiveMoves)) +
          '</div>' +
          '<div class="reversal-dots">' + reversalDots(s.reversals, session.config.halveAfterReversals) + '</div>');
      });
    }

    function cell(label, value) {
      return '<div class="stair-cell"><span class="stair-label">' + Engine.esc(label) + '</span><span class="stair-value">' + Engine.esc(value) + '</span></div>';
    }
    function reversalDots(n, target) {
      var out = '';
      for (var i = 1; i <= Math.max(target, n); i++) {
        out += '<span class="rdot ' + (i <= n ? 'on' : '') + (i === target ? ' half-mark' : '') + '" title="第 ' + i + ' 次反转' + (i === target ? '：步长减半' : '') + '"></span>';
      }
      return out;
    }

    function renderFeed(force) {
      if (!els.feed) return;
      var logs = session.log;
      if (!force && logs.length === lastFeedSeq) return;
      lastFeedSeq = logs.length;
      var items = logs.slice(-60).reverse();
      elHtml(els.feed, items.map(function (e) {
        return '<div class="feed-item kind-' + Engine.esc(e.kind) + '">' +
          '<div class="feed-title"><span class="feed-seq">#' + e.seq + '</span>' +
          '<span class="feed-kind">' + kindLabel(e.kind) + '</span>' +
          '<span class="feed-text">' + Engine.esc(e.title) + '</span></div>' +
          (e.detail ? '<div class="feed-detail">' + Engine.esc(e.detail) + '</div>' : '') +
          '</div>';
      }).join(''));
    }

    function kindLabel(kind) {
      return ({
        session_created: '创建', session_start: '开始', session_loaded: '载入',
        trial_presented: '呈现', response: '作答', stair_change: '阶梯变化',
        catch_skip: '捕获', catch_armed: '捕获标记', timeout: '超时',
        input_rejected: '输入归属', paused: '暂停', presentation_restart: '重新呈现',
        resumed: '恢复', session_finished: '结束', render_error: '渲染错误'
      })[kind] || kind;
    }

    function renderHud(now) {
      var cfg = session.config;
      var n = session.trials.length;
      elText(els.trialCounter, '试次 ' + Math.min(n + (session.phase === Engine.PHASE.RESPONDING || session.phase === Engine.PHASE.PAUSED ? 0 : 1), cfg.totalTrials) + ' / ' + cfg.totalTrials);
      // 更直观：当前试次序号（1-based）
      if (session.current) {
        elText(els.trialCounter, '试次 ' + (session.current.index + 1) + ' / ' + cfg.totalTrials);
      } else if (session.phase === Engine.PHASE.FINISHED) {
        elText(els.trialCounter, '已完成 ' + cfg.totalTrials + ' / ' + cfg.totalTrials);
      } else {
        elText(els.trialCounter, '待开始 · 共 ' + cfg.totalTrials + ' 试次');
      }

      var t = session.current;
      if (t) {
        var badge = els.stairBadge;
        if (badge) {
          badge.textContent = '阶梯 ' + t.staircaseId + (t.kind === 'catch' ? ' · 捕获试次（不更新阶梯）' : ' · 正式试次');
          badge.className = 'stair-badge stair-' + t.staircaseId.toLowerCase() + (t.kind === 'catch' ? ' is-catch' : '');
        }
        elText(els.phaseHint, phaseHint(t, session.phase, now));
      } else {
        elText(els.stairBadge, '未分配阶梯');
        elText(els.phaseHint, '点击“开始演示”');
      }

      // 窗口倒计时条
      var bar = els.windowBarFill;
      var wrap = els.windowWrap;
      var w = session.activeWindow();
      if (bar && t && w && w.status === 'open' && (session.phase === Engine.PHASE.RESPONDING || session.phase === Engine.PHASE.PAUSED)) {
        var remain = session.phase === Engine.PHASE.PAUSED ? Math.max(0, w.endAt - session.pausedAt) : Math.max(0, w.endAt - now);
        var frac = Math.max(0, Math.min(1, remain / w.durationMs));
        bar.style.width = (frac * 100).toFixed(1) + '%';
        bar.classList.toggle('urgent', frac < 0.25);
        if (wrap) wrap.classList.remove('hidden');
        elText(els.windowTime, session.phase === Engine.PHASE.PAUSED ? '已暂停（窗口冻结）' : '剩余 ' + (remain / 1000).toFixed(1) + 's');
      } else if (wrap) {
        wrap.classList.add('hidden');
      }

      // 反馈条
      var fb = els.feedback;
      if (fb) {
        if (session.phase === Engine.PHASE.GAP && t && t.resolution) {
          var r = t.resolution;
          var cls = 'feedback feedback-' + r.outcome;
          fb.className = cls;
          elHtml(fb, feedbackHtml(t, r));
          elShow(fb, true);
        } else {
          elShow(fb, false);
        }
      }

      // 覆盖层
      elShow(els.startOverlay, session.phase === Engine.PHASE.IDLE);
      var pauseOverlay = els.pauseOverlay;
      if (pauseOverlay) {
        if (session.phase === Engine.PHASE.PAUSED) {
          elShow(pauseOverlay, true);
          var loaded = session.log.some(function (e) { return e.kind === 'session_loaded'; });
          elText(els.pauseTitle, loaded ? '会话已载入' : '已暂停');
          elHtml(els.pauseText, session.pausedFrom === Engine.PHASE.RESPONDING && session.current
            ? '当前试次 <b>' + Engine.esc(session.current.id) + '</b>（阶梯 ' + Engine.esc(session.current.staircaseId) +
              '）的刺激将<b>按相同种子重新呈现</b>，并开启完整的新回答窗口；旧窗口作废但保留记录。'
            : '当前处于试次间隙；恢复后重新计时并进入下一试次。');
        } else {
          elShow(pauseOverlay, false);
        }
      }
      var finishOverlay = els.finishOverlay;
      if (finishOverlay) {
        elShow(finishOverlay, session.phase === Engine.PHASE.FINISHED);
        if (session.phase === Engine.PHASE.FINISHED && els.finishSummary) {
          var s = session.stairSnapshot();
          elHtml(els.finishSummary,
            '共 ' + session.trials.length + ' 个试次（含捕获 ' +
            session.trials.filter(function (t) { return t.kind === 'catch'; }).length + ' 个）。<br>' +
            '阶梯 A：d=' + Engine.fmtNum(s.A.level) + '，反转 ' + s.A.reversals + '，步长 ' + Engine.fmtNum(s.A.step) +
            '；阶梯 B：d=' + Engine.fmtNum(s.B.level) + '，反转 ' + s.B.reversals + '，步长 ' + Engine.fmtNum(s.B.step) + '。<br>' +
            '可点“保存会话 JSON”带走完整记录，或“重置”用同一种子复现整条流程。');
        }
      }

      // 暂停按钮文案
      if (els.btnPause) {
        els.btnPause.textContent = session.phase === Engine.PHASE.PAUSED ? '▶ 继续（重新呈现）' : '⏸ 暂停';
        els.btnPause.disabled = (session.phase === Engine.PHASE.IDLE || session.phase === Engine.PHASE.FINISHED);
      }
      elText(els.seedBadge, '种子 ' + session.config.seed + (session.sessionId ? ' · ' + session.sessionId : ''));
    }

    function phaseHint(t, phase, now) {
      if (phase === Engine.PHASE.PAUSED) return '暂停中：输入已锁定';
      if (phase === Engine.PHASE.GAP) return '反馈间隙…';
      if (phase === Engine.PHASE.RESPONDING) {
        return t.kind === 'catch' ? '这是捕获试次：照常判断，但不调整阶梯' : '哪一侧纹理更亮？按 ← / → 或点击纹理';
      }
      return '';
    }

    function feedbackHtml(t, r) {
      if (r.outcome === 'timeout') {
        return '<span class="fb-icon">⏱</span><b>' + t.id + ' 超时</b>：未收到有效作答，<b>不计为答错</b>，阶梯不变。';
      }
      var ok = r.outcome === 'correct';
      var icon = ok ? '✓' : '✗';
      var head = ok ? '判断正确' : '判断错误';
      var upd = r.staircaseUpdated
        ? '阶梯 ' + t.staircaseId + ' 已按规则调整（见右侧原因流）'
        : (t.kind === 'catch' ? '捕获试次，阶梯不更新' : (r.reason && r.reason.indexOf('1/2') >= 0 ? '连对 1/2，暂不调整' : '阶梯未发生有效移动'));
      return '<span class="fb-icon ' + (ok ? 'ok' : 'bad') + '">' + icon + '</span><b>' + head +
        '</b>：实际更亮的是' + Engine.CHOICE_ZH[t.sideBright] + '侧。' + upd + '。';
    }

    /** 每帧 / 事件后同步视图。 */
    function sync(now) {
      if (now == null) now = env.now();
      var t = session.current;
      if (t) {
        var p = t.presentations[t.presentations.length - 1];
        var key = t.id + '#' + (p ? p.seq : 0);
        if (key !== lastPaintedKey) {
          lastPaintedKey = key;
          paintCurrentTrial(t);
        }
      }
      renderHud(now);
      renderFeed(false);
      renderStairCards();
    }

    function loop(ts) {
      if (!loopRunning) return;
      frameCount += 1;
      var now = (typeof ts === 'number' && isFinite(ts) && ts > 0) ? ts : env.now();
      session.tick(now, { frame: frameCount });
      sync(now);
      rafId = env.raf(loop);
    }

    /* ---------------- 输入（页面事件归属入口） ---------------- */

    /** 键盘事件处理器：boot 时原样挂到 window；测试可直接传入伪造事件。 */
    function keyHandler(e) {
      if (!e) return;
      if (e.repeat) return; // 长按自动重复不得重复作答
      var target = e.target;
      if (target && (target.tagName === 'INPUT' || target.tagName === 'TEXTAREA' ||
        target.tagName === 'SELECT' || target.isContentEditable)) return;
      var side = null;
      if (e.key === 'ArrowLeft' || e.key === 'a' || e.key === 'A') side = 'L';
      else if (e.key === 'ArrowRight' || e.key === 'd' || e.key === 'D') side = 'R';
      if (!side) return;
      if (typeof e.preventDefault === 'function') e.preventDefault();
      return choose(side, { timeStamp: e.timeStamp, source: 'key', key: e.key });
    }

    /** 指针/点击作答；eventLike 可为 DOM 事件或 {timeStamp}。 */
    function choose(side, eventLike) {
      var ts = eventLike && typeof eventLike.timeStamp === 'number' ? eventLike.timeStamp : env.now();
      var source = eventLike && eventLike.source ? eventLike.source : 'pointer';
      var key = eventLike && eventLike.key ? eventLike.key : null;
      var res = session.handleInput({ choice: side, eventTime: ts, source: source, key: key, frame: frameCount });
      sync(env.now());
      scheduleSnapshot();
      return res;
    }

    /* ---------------- 控制动作 ---------------- */

    function start() {
      var now = env.now();
      var r = session.start(now, { frame: frameCount });
      sync(now);
      scheduleSnapshot(true);
      return r;
    }
    function pause() {
      var r = session.pause(env.now());
      sync(env.now());
      scheduleSnapshot(true);
      return r;
    }
    function resume() {
      var r = session.resume(env.now(), { frame: frameCount });
      sync(env.now());
      scheduleSnapshot(true);
      return r;
    }
    function togglePause() {
      if (session.phase === Engine.PHASE.PAUSED) return resume();
      return pause();
    }

    function replaceSession(next) {
      session = next;
      lastPaintedKey = null;
      lastFeedSeq = 0;
      lastStairSig = '';
      renderFeed(true);
      sync(env.now());
      scheduleSnapshot(true);
      return session;
    }

    function loadSessionJSON(text) {
      var data = typeof text === 'string' ? JSON.parse(text) : text;
      var next = Engine.deserialize(data);
      replaceSession(next);
      persistAutosave();
      return next;
    }

    function serialize() { return session.toJSON(); }

    function downloadJSON(filename, obj) {
      if (typeof document === 'undefined' || typeof Blob === 'undefined' || typeof URL === 'undefined') return false;
      var blob = new Blob([JSON.stringify(obj, null, 2)], { type: 'application/json' });
      var url = URL.createObjectURL(blob);
      var a = document.createElement('a');
      a.href = url;
      a.download = filename;
      document.body.appendChild(a);
      a.click();
      a.remove();
      setTimeout(function () { URL.revokeObjectURL(url); }, 1500);
      return true;
    }

    function saveSessionFile() {
      var stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
      return downloadJSON('staircase-session-' + session.config.seed.replace(/[^\w一-龥-]+/g, '_') + '-' + stamp + '.json', session.toJSON());
    }

    function persistAutosave() {
      if (!env.storage) return;
      try { env.storage.setItem(KEYS.AUTOSAVE, JSON.stringify(session.toJSON())); } catch (e) { /* ignore */ }
    }

    function scheduleSnapshot(immediate) {
      if (!env.bus) { persistAutosave(); return; }
      if (snapshotTimer) clearTimeout(snapshotTimer);
      var run = function () {
        snapshotTimer = null;
        var data = session.toJSON();
        persistAutosave();
        env.bus.post({ kind: 'snapshot', session: data, source: 'participant' }, KEYS.SNAPSHOT);
      };
      if (immediate) run();
      else snapshotTimer = setTimeout(run, 120);
    }

    /* ---------------- 循环与总线 ---------------- */

    function startLoop() {
      if (loopRunning) return;
      loopRunning = true;
      rafId = env.raf(loop);
    }
    function stopLoop() {
      loopRunning = false;
      if (rafId) env.cancelRaf(rafId);
    }

    function attachBus(bus) {
      env.bus = bus;
      if (!bus) return;
      bus.on(function (msg) {
        if (!msg) return;
        if (msg.kind === 'request-snapshot') scheduleSnapshot(true);
        else if (msg.kind === 'command') {
          if (msg.cmd === 'start') start();
          else if (msg.cmd === 'pause') pause();
          else if (msg.cmd === 'resume') resume();
          else if (msg.cmd === 'toggle-pause') togglePause();
          else if (msg.cmd === 'reset') {
            // 教员台重置时随命令携带最新配置；否则用本页表单配置
            var resetCfg = msg.payload && msg.payload.seed ? msg.payload : null;
            if (!resetCfg) { try { resetCfg = readFormConfig(); } catch (e) { resetCfg = session.config; } }
            try {
              var normalizedCfg = Engine.normalizeConfig(resetCfg);
              fillFormFromConfig(normalizedCfg);
              replaceSession(new Engine.Session(normalizedCfg));
            } catch (e) { /* 坏配置忽略，保留当前会话 */ }
          }
          else if (msg.cmd === 'load' && msg.payload) {
            try { loadSessionJSON(msg.payload); } catch (e) { /* 坏文件忽略 */ }
          }
        } else if (msg.kind === 'config' && msg.config && session.phase === Engine.PHASE.IDLE) {
          // 教员台在受试页空闲时下发配置：交给 boot 层的配置回调处理
          if (options.onRemoteConfig) options.onRemoteConfig(msg.config);
        }
      });
      scheduleSnapshot(true);
    }

    // 引擎任何变化都触发一次快照/自动保存
    session.on(function () { scheduleSnapshot(false); });

    return {
      get session() { return session; },
      get frameCount() { return frameCount; },
      startLoop: startLoop, stopLoop: stopLoop,
      sync: sync, keyHandler: keyHandler, choose: choose,
      start: start, pause: pause, resume: resume, togglePause: togglePause,
      replaceSession: replaceSession, loadSessionJSON: loadSessionJSON,
      serialize: serialize, saveSessionFile: saveSessionFile,
      downloadJSON: downloadJSON, persistAutosave: persistAutosave,
      attachBus: attachBus, scheduleSnapshot: scheduleSnapshot,
      paintCurrentTrial: paintCurrentTrial, renderFeed: renderFeed, renderStairCards: renderStairCards
    };
  }

  /* ------------------------------------------------------------------ */
  /* 浏览器引导：把真实 DOM / 事件 / 存储接进控制器                      */
  /* ------------------------------------------------------------------ */

  function readFormConfig() {
    var $ = function (id) { return document.getElementById(id); };
    var num = function (id, dflt) { var v = parseFloat(($(id) || {}).value); return isFinite(v) ? v : dflt; };
    return Engine.normalizeConfig({
      seed: ($('cfgSeed') && $('cfgSeed').value) || Engine.DEFAULT_CONFIG.seed,
      totalTrials: num('cfgTrials', Engine.DEFAULT_CONFIG.totalTrials),
      responseWindowMs: num('cfgWindow', Engine.DEFAULT_CONFIG.responseWindowMs),
      gapMs: num('cfgGap', Engine.DEFAULT_CONFIG.gapMs),
      step: num('cfgStep', Engine.DEFAULT_CONFIG.step),
      startA: num('cfgStartA', Engine.DEFAULT_CONFIG.startA),
      startB: num('cfgStartB', Engine.DEFAULT_CONFIG.startB),
      minDelta: num('cfgMin', Engine.DEFAULT_CONFIG.minDelta),
      maxDelta: num('cfgMax', Engine.DEFAULT_CONFIG.maxDelta),
      catchEvery: num('cfgCatchEvery', Engine.DEFAULT_CONFIG.catchEvery),
      catchDelta: num('cfgCatchDelta', Engine.DEFAULT_CONFIG.catchDelta)
    });
  }

  function fillFormFromConfig(cfg) {
    var set = function (id, v) { var n = document.getElementById(id); if (n) n.value = v; };
    set('cfgSeed', cfg.seed); set('cfgTrials', cfg.totalTrials);
    set('cfgWindow', cfg.responseWindowMs); set('cfgGap', cfg.gapMs);
    set('cfgStep', cfg.step); set('cfgStartA', cfg.startA); set('cfgStartB', cfg.startB);
    set('cfgMin', cfg.minDelta); set('cfgMax', cfg.maxDelta);
    set('cfgCatchEvery', cfg.catchEvery); set('cfgCatchDelta', cfg.catchDelta);
  }

  function bootParticipant() {
    if (typeof document === 'undefined') return null;
    var $ = function (id) { return document.getElementById(id); };

    // 优先使用教员台写入的配置；否则读表单默认值
    var initialConfig = Engine.DEFAULT_CONFIG;
    try {
      var remote = BusMod.DemoBus.readConfig && BusMod.DemoBus.readConfig();
      if (remote && remote.config) initialConfig = Engine.normalizeConfig(remote.config);
    } catch (e) { /* ignore */ }
    fillFormFromConfig(initialConfig);

    var session = new Engine.Session(initialConfig);

    var els = {
      canvasL: $('canvasL'), canvasR: $('canvasR'),
      patchL: $('patchL'), patchR: $('patchR'),
      trialCounter: $('trialCounter'), stairBadge: $('stairBadge'), phaseHint: $('phaseHint'),
      windowWrap: $('windowWrap'), windowBarFill: $('windowBarFill'), windowTime: $('windowTime'),
      feedback: $('feedback'),
      startOverlay: $('startOverlay'), pauseOverlay: $('pauseOverlay'), finishOverlay: $('finishOverlay'),
      pauseTitle: $('pauseTitle'), pauseText: $('pauseText'), finishSummary: $('finishSummary'),
      btnPause: $('btnPause'), seedBadge: $('seedBadge'),
      feed: $('feed'), stairCardA: $('stairCardA'), stairCardB: $('stairCardB')
    };

    var controller = createParticipantController({
      session: session,
      els: els,
      env: {
        storage: (function () { try { return typeof localStorage !== 'undefined' ? localStorage : null; } catch (e) { return null; } })()
      },
      onRemoteConfig: function (cfg) {
        fillFormFromConfig(cfg);
        controller.replaceSession(new Engine.Session(Engine.normalizeConfig(cfg)));
      }
    });

    // 键盘归属（唯一的全局键监听；事件对象自带 timeStamp，与 performance.now 同源）
    window.addEventListener('keydown', function (e) { controller.keyHandler(e); });

    // 点击/触摸两块纹理
    if (els.patchL) els.patchL.addEventListener('click', function (e) { controller.choose('L', e); });
    if (els.patchR) els.patchR.addEventListener('click', function (e) { controller.choose('R', e); });

    // 按钮
    var btnStart = $('btnStart');
    if (btnStart) btnStart.addEventListener('click', function () {
      var cfg;
      try { cfg = readFormConfig(); } catch (err) { alert('配置有误：' + err.message); return; }
      // 表单可能改过：用最新配置重建会话（若尚未开始）
      if (controller.session.phase === Engine.PHASE.IDLE &&
          JSON.stringify(cfg) !== JSON.stringify(controller.session.config)) {
        controller.replaceSession(new Engine.Session(cfg));
      }
      controller.start();
    });
    var btnPause = $('btnPause');
    if (btnPause) btnPause.addEventListener('click', function () { controller.togglePause(); });
    var btnResume = $('btnResume');
    if (btnResume) btnResume.addEventListener('click', function () { controller.resume(); });
    var btnRestart = $('btnRestart');
    if (btnRestart) btnRestart.addEventListener('click', function () {
      var cfg;
      try { cfg = readFormConfig(); } catch (err) { alert('配置有误：' + err.message); return; }
      controller.replaceSession(new Engine.Session(cfg));
      controller.start();
    });
    var btnSave = $('btnSave');
    if (btnSave) btnSave.addEventListener('click', function () { controller.saveSessionFile(); });
    var fileSession = $('fileSession');
    var btnLoad = $('btnLoad');
    if (btnLoad && fileSession) btnLoad.addEventListener('click', function () { fileSession.click(); });
    if (fileSession) fileSession.addEventListener('change', function () {
      var file = fileSession.files && fileSession.files[0];
      if (!file) return;
      var reader = new FileReader();
      reader.onload = function () {
        try { controller.loadSessionJSON(String(reader.result)); }
        catch (err) { alert('会话文件无法载入：' + err.message); }
      };
      reader.readAsText(file);
      fileSession.value = '';
    });
    var btnRestore = $('btnRestoreAutosave');
    if (btnRestore) {
      try {
        var auto = BusMod.DemoBus.readAutosave && BusMod.DemoBus.readAutosave();
        if (auto && auto.trials && auto.trials.length) btnRestore.style.display = '';
        btnRestore.addEventListener('click', function () {
          var a = BusMod.DemoBus.readAutosave();
          if (a) { try { controller.loadSessionJSON(a); } catch (err) { alert('自动保存无法载入：' + err.message); } }
        });
      } catch (e) { /* ignore */ }
    }
    var btnDice = $('btnDice');
    if (btnDice) btnDice.addEventListener('click', function () {
      var seed = 'PSY-' + Math.floor(Math.random() * 1e6).toString(36).toUpperCase();
      var s = $('cfgSeed'); if (s) s.value = seed;
    });

    // 跨页总线
    try {
      var bus = new BusMod.DemoBus();
      controller.attachBus(bus);
    } catch (e) { /* 无 BroadcastChannel 也能独立运行 */ }

    controller.sync(0);
    controller.startLoop();
    return controller;
  }

  if (typeof document !== 'undefined' && typeof window !== 'undefined') {
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', bootParticipant);
    else bootParticipant();
  }

  return {
    createParticipantController: createParticipantController,
    bootParticipant: bootParticipant,
    readFormConfig: readFormConfig,
    fillFormFromConfig: fillFormFromConfig
  };
});
