/*!
 * instructor.js — 教员台控制器
 *
 * - 配置种子/参数并写入 localStorage + 总线，打开受试页；
 * - 接收受试页快照（BroadcastChannel / storage 事件 / 轮询兜底），
 *   渲染两条阶梯状态卡、强度轨迹 Canvas 图、变化原因日志、试次独立记录表；
 * - 远程发送 开始/暂停/继续/重置 命令；
 * - 保存当前会话 JSON、载入会话 JSON 并可推送给受试页继续；
 * - 一键运行 js/selftest.js 的浏览器内自检。
 * 本页面只展示/演示合成数据，不采集任何真实研究数据。
 */
(function (root, factory) {
  'use strict';
  var Engine = (typeof require === 'function') ? require('./engine.js') : root.PsychDemo.Engine;
  var BusMod = (typeof require === 'function') ? require('./bus.js') : root.PsychDemo.Bus;
  var SelfTest = (typeof require === 'function') ? require('./selftest.js') : root.PsychDemo.SelfTest;
  var api = factory(Engine, BusMod, SelfTest);
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) { root.PsychDemo = root.PsychDemo || {}; root.PsychDemo.Instructor = api; }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (Engine, BusMod, SelfTest) {
  'use strict';

  var FORM_IDS = ['seed', 'totalTrials', 'responseWindowMs', 'gapMs', 'step', 'startA', 'startB',
    'minDelta', 'maxDelta', 'catchEvery', 'catchDelta', 'grayScale'];

  function collectConfig($) {
    var num = function (id, dflt) { var v = parseFloat($(id) && $(id).value); return isFinite(v) ? v : dflt; };
    return Engine.normalizeConfig({
      seed: ($('seed') && $('seed').value) || Engine.DEFAULT_CONFIG.seed,
      totalTrials: num('totalTrials', Engine.DEFAULT_CONFIG.totalTrials),
      responseWindowMs: num('responseWindowMs', Engine.DEFAULT_CONFIG.responseWindowMs),
      gapMs: num('gapMs', Engine.DEFAULT_CONFIG.gapMs),
      step: num('step', Engine.DEFAULT_CONFIG.step),
      startA: num('startA', Engine.DEFAULT_CONFIG.startA),
      startB: num('startB', Engine.DEFAULT_CONFIG.startB),
      minDelta: num('minDelta', Engine.DEFAULT_CONFIG.minDelta),
      maxDelta: num('maxDelta', Engine.DEFAULT_CONFIG.maxDelta),
      catchEvery: num('catchEvery', Engine.DEFAULT_CONFIG.catchEvery),
      catchDelta: num('catchDelta', Engine.DEFAULT_CONFIG.catchDelta),
      grayScale: num('grayScale', Engine.DEFAULT_CONFIG.grayScale)
    });
  }

  function fillForm($, cfg) {
    FORM_IDS.forEach(function (id) {
      var n = $(id);
      if (n && cfg[id] != null) n.value = cfg[id];
    });
  }

  /* ---------------- 轨迹图 ---------------- */

  function drawChart(canvas, data) {
    if (!canvas || !canvas.getContext || !data) return;
    var ctx = canvas.getContext('2d');
    var W = canvas.width, H = canvas.height;
    ctx.clearRect(0, 0, W, H);
    var cfg = data.config || Engine.DEFAULT_CONFIG;
    var padL = 46, padR = 16, padT = 16, padB = 30;
    var pw = W - padL - padR, ph = H - padT - padB;
    var n = Math.max(1, cfg.totalTrials);
    var yMin = cfg.minDelta, yMax = cfg.maxDelta;
    var X = function (i) { return padL + (i / Math.max(1, n - 1)) * pw; };
    var Y = function (d) { return padT + ph - ((d - yMin) / (yMax - yMin)) * ph; };

    // 网格与坐标
    ctx.strokeStyle = '#e5e7eb'; ctx.lineWidth = 1; ctx.fillStyle = '#6b7280';
    ctx.font = '11px system-ui, sans-serif'; ctx.textAlign = 'right'; ctx.textBaseline = 'middle';
    [0, 0.25, 0.5, 0.75, 1].forEach(function (f) {
      var d = yMin + f * (yMax - yMin);
      var y = Y(d);
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(W - padR, y); ctx.stroke();
      ctx.fillText(d.toFixed(2), padL - 6, y);
    });
    ctx.textAlign = 'center'; ctx.textBaseline = 'top';
    for (var i = 0; i <= n; i += Math.max(1, Math.round(n / 8))) {
      ctx.fillText(String(i + 1), X(i), H - padB + 8);
    }
    ctx.fillText('试次序号（A/B 交错）', padL + pw / 2, H - 12);

    var colors = { A: '#2563eb', B: '#dc2626' };
    var trials = data.trials || [];
    ['A', 'B'].forEach(function (id) {
      var pts = trials.filter(function (t) { return t.staircaseId === id; });
      if (!pts.length) return;
      // 连线（同阶梯按序）
      ctx.strokeStyle = colors[id]; ctx.lineWidth = 2; ctx.globalAlpha = 0.85;
      ctx.beginPath();
      pts.forEach(function (t, k) { var x = X(t.index), y = Y(t.delta); if (k === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y); });
      ctx.stroke();
      ctx.globalAlpha = 1;
      // 点
      pts.forEach(function (t) {
        var x = X(t.index), y = Y(t.delta);
        ctx.beginPath();
        if (t.kind === 'catch') {
          ctx.rect(x - 4, y - 4, 8, 8); ctx.strokeStyle = colors[id]; ctx.lineWidth = 1.6; ctx.stroke();
        } else {
          ctx.arc(x, y, 3.4, 0, Math.PI * 2); ctx.fillStyle = colors[id]; ctx.fill();
        }
      });
      // 反转标记（来自阶梯 history）
      var hist = (data.staircases && data.staircases[id] && data.staircases[id].history) || [];
      hist.forEach(function (ch) {
        if (!ch.reversal || !ch.trialId) return;
        var tr = trials.filter(function (t) { return t.id === ch.trialId; })[0];
        if (!tr) return;
        var x = X(tr.index), y = Y(ch.after);
        ctx.beginPath(); ctx.moveTo(x, y - 11); ctx.lineTo(x - 5, y - 20); ctx.lineTo(x + 5, y - 20); ctx.closePath();
        ctx.fillStyle = '#f59e0b'; ctx.fill(); ctx.strokeStyle = '#b45309'; ctx.lineWidth = 1; ctx.stroke();
      });
    });

    // 图例
    ctx.textAlign = 'left'; ctx.textBaseline = 'middle'; ctx.font = '12px system-ui, sans-serif';
    ctx.fillStyle = colors.A; ctx.fillRect(padL + 8, 4, 10, 3); ctx.fillStyle = '#374151'; ctx.fillText('阶梯 A（初值 ' + cfg.startA + '）', padL + 24, 6);
    ctx.fillStyle = colors.B; ctx.fillRect(padL + 190, 4, 10, 3); ctx.fillStyle = '#374151'; ctx.fillText('阶梯 B（初值 ' + cfg.startB + '）', padL + 206, 6);
    ctx.fillStyle = '#f59e0b'; ctx.beginPath(); ctx.moveTo(padL + 380, 2); ctx.lineTo(padL + 374, 12); ctx.lineTo(padL + 386, 12); ctx.closePath(); ctx.fill();
    ctx.fillStyle = '#374151'; ctx.fillText('反转', padL + 392, 7);
    ctx.strokeStyle = '#6b7280'; ctx.strokeRect(padL + 450 - 4, 3, 8, 8); ctx.fillStyle = '#374151'; ctx.fillText('捕获', padL + 462, 7);
  }

  /* ---------------- 仪表板渲染 ---------------- */

  function renderDashboard(view, refs) {
    var $ = refs.$;
    if (!view) { el($('monitorEmpty'), true); return; }
    el($('monitorEmpty'), false);
    var phaseZh = { idle: '未开始', responding: '作答中', gap: '反馈间隙', paused: '已暂停', finished: '已结束' }[view.phase] || view.phase;
    setText($('monitorStatus'), '受试页状态：' + phaseZh + ' · 试次 ' + (view.trials ? view.trials.length : 0) + ' / ' + (view.config ? view.config.totalTrials : '?'));
    setText($('monitorSession'), view.sessionId || '');

    ['A', 'B'].forEach(function (id) {
      var sc = view.staircases && view.staircases[id] && view.staircases[id].snapshot;
      var node = $('monCard' + id);
      if (!node || !sc) return;
      var gray = Math.round(sc.level * (view.config.grayScale || 200));
      node.innerHTML =
        '<div class="mon-card-head"><span class="stair-badge stair-' + id.toLowerCase() + '">阶梯 ' + id + '</span>' +
        '<span class="mon-dir">' + (sc.lastMoveDir ? Engine.DIR_ZH[sc.lastMoveDir] : '尚未移动') + '</span></div>' +
        '<table class="kv"><tbody>' +
        kv('当前差异 d', Engine.fmtNum(sc.level)) + kv('等效灰度级差', gray + ' / 255') +
        kv('初始 d', Engine.fmtNum(sc.initialLevel)) + kv('当前步长', Engine.fmtNum(sc.step) + (sc.stepHalved ? '（已减半）' : '')) +
        kv('反转次数', sc.reversals + ' / ' + (sc.halveAfter || 4)) +
        kv('连对计数', sc.correctStreak + ' / 2') +
        kv('有效移动 / 尝试', sc.effectiveMoves + ' / ' + sc.moveAttempts) +
        '</tbody></table>' +
        '<div class="reversal-dots">' + dots(sc.reversals, sc.halveAfter || 4) + '</div>';
    });

    drawChart($('chart'), view);
    renderLogTable(view, refs.filterKind, $('logTableBody'));
    renderTrialsTable(view, $('trialsTableBody'));
    renderRejected(view, $('rejectedList'));
  }

  function kv(k, v) { return '<tr><th>' + Engine.esc(k) + '</th><td>' + Engine.esc(String(v)) + '</td></tr>'; }
  function dots(n, target) {
    var out = '';
    for (var i = 1; i <= Math.max(target, n); i++) out += '<span class="rdot ' + (i <= n ? 'on' : '') + (i === target ? ' half-mark' : '') + '"></span>';
    return out;
  }
  function el(node, show) { if (node && node.classList) node.classList.toggle('hidden', !show); }
  function setText(node, t) { if (node) node.textContent = t; }

  var FILTER_GROUPS = {
    all: null,
    change: ['stair_change', 'catch_skip', 'catch_armed'],
    timing: ['trial_presented', 'timeout', 'response', 'paused', 'presentation_restart', 'resumed', 'session_start', 'session_loaded', 'session_finished', 'session_created'],
    reject: ['input_rejected']
  };

  function renderLogTable(view, filter, tbody) {
    if (!tbody) return;
    var allow = FILTER_GROUPS[filter] || null;
    var rows = (view.log || []).slice().reverse().filter(function (e) { return !allow || allow.indexOf(e.kind) >= 0; });
    if (!rows.length) { tbody.innerHTML = '<tr><td colspan="6" class="empty-row">暂无记录</td></tr>'; return; }
    tbody.innerHTML = rows.map(function (e) {
      var ch = e.change;
      var changeCell = ch
        ? Engine.esc(Engine.fmtNum(ch.before) + ' → ' + Engine.fmtNum(ch.after) +
          (ch.clamped ? '（截断' + (ch.bound === 'max' ? '上界' : '下界') + '）' : '') +
          (ch.reversal ? ' · 反转#' + ch.reversalsAfter : '') + (ch.stepHalved ? ' · 步长减半' : ''))
        : (e.kind === 'input_rejected' ? Engine.esc(e.title) : '—');
      return '<tr class="log-row kind-' + Engine.esc(e.kind) + '">' +
        '<td class="num">#' + e.seq + '</td>' +
        '<td class="num">' + (e.at == null ? '—' : Math.round(e.at) + 'ms') + '</td>' +
        '<td><span class="kind-tag kind-' + Engine.esc(e.kind) + '">' + Engine.esc(kindLabel(e.kind)) + '</span></td>' +
        '<td>' + Engine.esc(e.trialId || '—') + (e.staircaseId ? ' / ' + Engine.esc(e.staircaseId) : '') + '</td>' +
        '<td class="reason-cell">' + Engine.esc(e.title) + '<div class="reason-detail">' + Engine.esc(e.detail || '') + '</div></td>' +
        '<td class="change-cell">' + changeCell + '</td></tr>';
    }).join('');
  }

  function kindLabel(k) {
    return ({ session_created: '创建', session_start: '开始', session_loaded: '载入', trial_presented: '呈现',
      response: '作答', stair_change: '阶梯变化', catch_skip: '捕获跳过', catch_armed: '捕获标记',
      timeout: '超时', input_rejected: '输入拒绝', paused: '暂停', presentation_restart: '重新呈现',
      resumed: '恢复', session_finished: '结束', render_error: '错误' })[k] || k;
  }

  function renderTrialsTable(view, tbody) {
    if (!tbody) return;
    var trials = view.trials || [];
    if (!trials.length) { tbody.innerHTML = '<tr><td colspan="11" class="empty-row">受试页开始后，每个试次的呈现帧 / 回答窗口 / 所属阶梯会在这里独立列出</td></tr>'; return; }
    tbody.innerHTML = trials.slice().reverse().map(function (t) {
      var pLast = t.presentations[t.presentations.length - 1] || {};
      var wLast = t.windows[t.windows.length - 1] || {};
      var resp = t.response;
      var outcome = t.status === 'timeout' ? '超时'
        : resp ? (resp.correct ? '正确' : '错误') : '—';
      var updated = t.resolution ? (t.resolution.staircaseUpdated ? '是' : '否') : '—';
      var winRange = wLast.openedAt == null ? '—' : Math.round(wLast.openedAt) + '–' + Math.round(wLast.endAt) + 'ms';
      return '<tr>' +
        '<td class="mono">' + Engine.esc(t.id) + '</td>' +
        '<td class="num">' + (t.index + 1) + '</td>' +
        '<td><span class="stair-mini stair-' + t.staircaseId.toLowerCase() + '">' + t.staircaseId + '</span></td>' +
        '<td>' + (t.kind === 'catch' ? '<span class="catch-tag">捕获</span>' : '正式') + '</td>' +
        '<td>' + Engine.CHOICE_ZH[t.sideBright] + '</td>' +
        '<td class="num">' + Engine.fmtNum(t.delta) + ' / Δ' + (t.texture ? t.texture.grayDelta : '?') + '</td>' +
        '<td class="num">#' + (pLast.seq || '?') + ' 帧' + (pLast.frame != null ? ' ' + pLast.frame : '?') +
          (pLast.reason && pLast.reason !== 'initial' ? ' <span class="restart-tag">' + Engine.esc(pLast.reason) + '</span>' : '') + '</td>' +
        '<td class="num win-cell">' + winRange + '<div class="win-dur">时长 ' + (wLast.durationMs || '?') + 'ms · ' + Engine.esc(wLast.status || '') + '</div></td>' +
        '<td>' + (resp ? Engine.CHOICE_ZH[resp.choice] + ' @' + Math.round(resp.at) + 'ms <span class="src-tag">' + Engine.esc(resp.source) + '</span>' : '—') + '</td>' +
        '<td class="' + (t.status === 'timeout' ? 'out-timeout' : (resp && resp.correct ? 'out-ok' : 'out-bad')) + '">' + outcome + '</td>' +
        '<td>' + updated + (t.kind === 'catch' ? '（捕获）' : t.status === 'timeout' ? '（超时）' : '') + '</td></tr>';
    }).join('');
  }

  function renderRejected(view, node) {
    if (!node) return;
    var rejs = (view.inputTrace || []).filter(function (tr) { return tr.result && String(tr.result).indexOf('rejected') === 0; });
    if (!rejs.length) { node.innerHTML = '<p class="muted">暂无被拒绝的输入。迟到按键、窗口外事件、暂停期输入都会列在这里，证明事件归属判定。</p>'; return; }
    node.innerHTML = '<ul class="reject-list">' + rejs.slice(-20).reverse().map(function (tr) {
      return '<li><code>' + Engine.esc(tr.result) + '</code> · 选择 ' + Engine.esc(tr.choice) +
        ' · 事件时间 ' + Math.round(tr.eventTime) + 'ms · 来源 ' + Engine.esc(tr.source) +
        (tr.attribution && tr.attribution.message ? '<div class="reject-msg">' + Engine.esc(tr.attribution.message) + '</div>' : '') + '</li>';
    }).join('') + '</ul>';
  }

  /* ---------------- 引导 ---------------- */

  function bootInstructor() {
    if (typeof document === 'undefined') return null;
    var $ = function (id) { return document.getElementById(id); };
    var refs = { $: $, filterKind: 'all' };

    fillForm($, Engine.DEFAULT_CONFIG);
    try {
      var savedForm = JSON.parse(localStorage.getItem('psychdemo:instructor-form:v1') || 'null');
      if (savedForm) fillForm($, Engine.normalizeConfig(savedForm));
    } catch (e) { /* ignore */ }

    var bus = null;
    try { bus = new BusMod.DemoBus(); } catch (e) { bus = null; }
    var view = null;
    var lastRaw = null;

    function applySnapshot(msgOrData) {
      var data = msgOrData && msgOrData.kind === 'snapshot' ? msgOrData.session : msgOrData;
      if (!data || !data.trials && !data.log) return;
      view = data; lastRaw = JSON.stringify(data);
      renderDashboard(view, refs);
      setText($('connStatus'), '● 已连接受试页（实时）');
      $('btnPushLoad').disabled = false;
    }

    if (bus) bus.on(function (msg) {
      if (msg.kind === 'snapshot') applySnapshot(msg);
    });

    // 轮询 localStorage 快照兜底
    setInterval(function () {
      try {
        var snap = BusMod.DemoBus.readSnapshot ? BusMod.DemoBus.readSnapshot() : null;
        if (snap && snap.session) {
          var raw = JSON.stringify(snap.session);
          if (raw !== lastRaw) { applySnapshot(snap); }
        }
      } catch (e) { /* ignore */ }
    }, 400);

    // 向受试页请求一次快照
    if (bus) bus.post({ kind: 'request-snapshot' });

    // 表单持久化
    FORM_IDS.forEach(function (id) {
      var n = $(id);
      if (n) n.addEventListener('change', function () {
        try { localStorage.setItem('psychdemo:instructor-form:v1', JSON.stringify(collectConfig($))); } catch (e) { /* ignore */ }
      });
    });

    // 打开受试页：先写配置（anchor 自身 href 也可直接打开）
    var openLink = $('openParticipant');
    if (openLink) openLink.addEventListener('click', function () {
      try {
        var cfg = collectConfig($);
        var payload = { kind: 'config', config: cfg, at: Date.now() };
        try { localStorage.setItem(BusMod.KEYS.CONFIG, JSON.stringify(payload)); } catch (e) { /* ignore */ }
        if (bus) bus.post(payload, BusMod.KEYS.CONFIG);
        setText($('connStatus'), '已下发配置并打开受试页…');
      } catch (err) { alert('配置有误：' + err.message); }
    });

    function sendCommand(cmd, payload) {
      var msg = { kind: 'command', cmd: cmd, id: 'cmd-' + Date.now() + '-' + Math.floor(Math.random() * 1e4), at: Date.now() };
      if (payload != null) msg.payload = payload;
      try { localStorage.setItem(BusMod.KEYS.COMMAND, JSON.stringify(msg)); } catch (e) { /* ignore */ }
      if (bus) bus.post(msg, BusMod.KEYS.COMMAND);
    }
    $('cmdStart').addEventListener('click', function () { sendCommand('start'); });
    $('cmdPause').addEventListener('click', function () { sendCommand('pause'); });
    $('cmdResume').addEventListener('click', function () { sendCommand('resume'); });
    $('cmdReset').addEventListener('click', function () {
      try {
        var cfg = collectConfig($);
        var p = { kind: 'config', config: cfg };
        try { localStorage.setItem(BusMod.KEYS.CONFIG, JSON.stringify(p)); } catch (e) { /* ignore */ }
        if (bus) bus.post(p, BusMod.KEYS.CONFIG);
        sendCommand('reset', cfg);
      } catch (err) { alert('配置有误：' + err.message); }
    });

    // 日志过滤
    document.querySelectorAll('.filter-btn').forEach(function (btn) {
      btn.addEventListener('click', function () {
        document.querySelectorAll('.filter-btn').forEach(function (b) { b.classList.remove('active'); });
        btn.classList.add('active');
        refs.filterKind = btn.getAttribute('data-filter');
        if (view) renderLogTable(view, refs.filterKind, $('logTableBody'));
      });
    });

    // 保存当前快照
    $('btnSaveView').addEventListener('click', function () {
      if (!lastRaw) { alert('还没有收到受试页会话；请先打开受试页并开始，或载入一个会话文件。'); return; }
      download('instructor-session-' + Date.now() + '.json', JSON.stringify(view, null, 2));
    });

    // 载入会话文件到仪表板
    var fileLoad = $('fileLoad');
    $('btnLoadView').addEventListener('click', function () { fileLoad.click(); });
    fileLoad.addEventListener('change', function () {
      var file = fileLoad.files && fileLoad.files[0];
      if (!file) return;
      var reader = new FileReader();
      reader.onload = function () {
        try {
          var data = JSON.parse(String(reader.result));
          if (!data.app) throw new Error('缺少 app 标识');
          applySnapshot({ kind: 'snapshot', session: data });
          setText($('connStatus'), '已载入会话文件（离线查看）');
          $('btnPushLoad').disabled = false;
          $('btnPushLoad').dataset.payload = String(reader.result);
        } catch (err) { alert('会话文件无法载入：' + err.message); }
      };
      reader.readAsText(file);
      fileLoad.value = '';
    });

    // 把载入的会话推送到受试页继续
    $('btnPushLoad').addEventListener('click', function () {
      var raw = $('btnPushLoad').dataset.payload || (lastRaw || '');
      if (!raw) { alert('没有可推送的会话'); return; }
      sendCommand('load', JSON.parse(raw));
      setText($('connStatus'), '已把会话推送到受试页；请在受试页点“继续”。');
    });

    // 自检
    $('btnSelfTest').addEventListener('click', function () {
      var out = $('selftestOutput');
      try {
        var report = SelfTest.run();
        out.classList.remove('hidden');
        out.innerHTML = '<div class="selftest-summary ' + (report.failed ? 'fail' : 'pass') + '">' +
          (report.failed ? '❌ ' : '✅ ') + '自检 ' + report.passed + '/' + report.total + ' 通过</div>' +
          '<ul class="selftest-list">' + report.results.map(function (r) {
            return '<li class="' + (r.ok ? 'st-ok' : 'st-fail') + '"><b>' + (r.ok ? '✓' : '✗') + '</b> ' +
              Engine.esc(r.name) + (r.detail ? ' <span class="muted">— ' + Engine.esc(r.detail) + '</span>' : '') + '</li>';
          }).join('') + '</ul>';
      } catch (e) {
        out.classList.remove('hidden');
        out.innerHTML = '<div class="selftest-summary fail">自检运行异常：' + Engine.esc(e.message) + '</div>';
      }
    });

    function download(filename, text) {
      var blob = new Blob([text], { type: 'application/json' });
      var url = URL.createObjectURL(blob);
      var a = document.createElement('a');
      a.href = url; a.download = filename;
      document.body.appendChild(a); a.click(); a.remove();
      setTimeout(function () { URL.revokeObjectURL(url); }, 1500);
    }

    // 初始空表
    renderDashboard(null, refs);
    return { collectConfig: collectConfig, applySnapshot: applySnapshot };
  }

  if (typeof document !== 'undefined' && typeof window !== 'undefined') {
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', bootInstructor);
    else bootInstructor();
  }

  return { bootInstructor: bootInstructor, collectConfig: collectConfig, drawChart: drawChart, renderDashboard: renderDashboard };
});
