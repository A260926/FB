/* 学生操纵页：模式切换（含课堂交权规则）、按住式方向/高度操纵、事件流。 */
(function () {
  'use strict';
  const D = window.Drill;
  const map = new window.DrillMap(document.getElementById('map-svg'));
  const alt = new window.DrillAltimeter(document.getElementById('alt-svg'));
  const $ = id => document.getElementById(id);

  let lastState = null;
  const trail = [];
  let lastT = -1;
  let lastEventSeq = 0;

  // ---------- 操纵输入合成 ----------
  const padHeld = new Map(); // button -> {vec, val}
  const keysDown = new Set();
  const KEY_MAP = {
    KeyW: ['y', 1], ArrowUp: ['y', 1],
    KeyS: ['y', -1], ArrowDown: ['y', -1],
    KeyA: ['x', -1], ArrowLeft: ['x', -1],
    KeyD: ['x', 1], ArrowRight: ['x', 1],
    KeyQ: ['z', 1], KeyR: ['z', 1],
    KeyE: ['z', -1], KeyF: ['z', -1]
  };

  function clamp1(v) { return Math.max(-1, Math.min(1, v)); }

  function computeVector() {
    let x = 0, y = 0, z = 0;
    padHeld.forEach(h => {
      if (h.vec === 'x') x += h.val;
      else if (h.vec === 'y') y += h.val;
      else if (h.vec === 'z') z += h.val;
    });
    keysDown.forEach(code => {
      const m = KEY_MAP[code];
      if (m) { if (m[0] === 'x') x += m[1]; else if (m[0] === 'y') y += m[1]; else z += m[1]; }
    });
    return { x: clamp1(x), y: clamp1(y), z: clamp1(z) };
  }

  let vectorTimer = null;
  function pushVector() {
    const v = computeVector();
    // 合并高频变化，立即发送一次，后续由状态轮询无关；这里直接发。
    D.command('manual_vector', v).catch(() => {});
  }
  function clearInputAndSend() {
    padHeld.clear();
    keysDown.clear();
    D.command('manual_vector', { x: 0, y: 0, z: 0 }).catch(() => {});
  }

  document.querySelectorAll('[data-vec]').forEach(btn => {
    btn.addEventListener('pointerdown', e => {
      e.preventDefault();
      if (!controlActive()) return;
      try { btn.setPointerCapture(e.pointerId); } catch (_) {}
      padHeld.set(btn, { vec: btn.dataset.vec, val: parseFloat(btn.dataset.val) });
      pushVector();
    });
    const release = () => {
      if (padHeld.has(btn)) { padHeld.delete(btn); pushVector(); }
    };
    btn.addEventListener('pointerup', release);
    btn.addEventListener('pointercancel', release);
    btn.addEventListener('lostpointercapture', release);
  });

  window.addEventListener('keydown', e => {
    if (!KEY_MAP[e.code]) return;
    e.preventDefault();
    if (!controlActive()) return;
    keysDown.add(e.code);
    pushVector();
  });
  window.addEventListener('keyup', e => {
    if (!KEY_MAP[e.code]) return;
    e.preventDefault();
    keysDown.delete(e.code);
    pushVector();
  });
  window.addEventListener('blur', clearInputAndSend);
  document.addEventListener('visibilitychange', () => { if (document.hidden) clearInputAndSend(); });

  function controlActive() {
    const s = lastState;
    return !!s && s.status === 'running' && (s.mode === 'manual' || s.mode === 'alt-hold');
  }

  // ---------- 模式与交权 ----------
  async function switchMode(mode) {
    clearInputAndSend();
    try {
      const resp = await D.command('set_mode', { mode });
      if (resp && resp.state) render(resp.state);
      D.toast('已切换到「' + D.MODE_LABEL[mode] + '」', 'ok');
    } catch (err) {
      D.toast(err.message || '模式切换被拒绝', 'error');
    }
  }
  $('mode-manual').addEventListener('click', () => switchMode('manual'));
  $('mode-alt').addEventListener('click', () => switchMode('alt-hold'));
  $('mode-rth').addEventListener('click', () => switchMode('return-home'));
  $('takeover-btn').addEventListener('click', async () => {
    clearInputAndSend();
    try {
      const resp = await D.command('takeover');
      if (resp && resp.state) render(resp.state);
      D.toast('已明确接管，退出返航，操纵权交回学生', 'ok');
    } catch (err) {
      D.toast(err.message || '接管失败', 'error');
    }
  });

  // ---------- 渲染 ----------
  function renderBadges(s) {
    $('student-badges').innerHTML =
      D.modeBadge(s.mode) +
      (s.mode === 'return-home' || s.mode === 'low-descent' ? D.phaseBadge(s.phase) : '') +
      '<span class="badge link-' + s.link + '"><span class="lamp"></span>' + D.LINK_LABEL[s.link] + '</span>' +
      '<span class="badge status-' + s.status + '">' + D.STATUS_LABEL[s.status] + '</span>';
    $('clock-t').textContent = s.t.toFixed(1);

    const disabledAll = s.status !== 'running' || s.mode === 'low-descent';
    const linkBlocked = s.link === 'lost';
    $('mode-manual').disabled = disabledAll || linkBlocked;
    $('mode-alt').disabled = disabledAll || linkBlocked;
    $('mode-rth').disabled = disabledAll || linkBlocked;
    $('mode-manual').classList.toggle('active', s.mode === 'manual');
    $('mode-alt').classList.toggle('active', s.mode === 'alt-hold');
    $('mode-rth').classList.toggle('active', s.mode === 'return-home');

    // 接管框：返航中且链路正常才允许明确接管。
    const showTakeover = s.mode === 'return-home' && s.link === 'ok' && s.status === 'running';
    $('takeover-box').classList.toggle('hidden', !showTakeover);
    $('takeover-btn').disabled = s.status !== 'running';

    // 操纵按钮可用性。
    const active = controlActive();
    document.querySelectorAll('[data-vec]').forEach(b => {
      const isAltVert = b.dataset.vec === 'z' && s.mode === 'alt-hold';
      b.disabled = !active || isAltVert;
    });

    // 横幅（规则状态解释）。
    const banner = $('student-banner');
    let cls = '', html = '';
    if (s.status === 'paused') {
      cls = 'warn show';
      html = '⏸ 教员已暂停模拟：逻辑时间、电量消耗与飞行器运动已一起冻结，学生指令暂不受理。';
    } else if (s.status === 'ready') {
      cls = 'info show';
      html = '🧑‍🏫 演练尚未开始：请等待教员在教员台应用参数并点击开始，或载入课堂剧本。';
    } else if (s.status === 'landed') {
      cls = 'info show';
      html = '✅ 无人机已着陆，本次演练结束。请等待教员复位或载入新剧本。';
    } else if (s.mode === 'low-descent') {
      cls = 'danger show';
      html = '🪫 低电量强制下降中：该保护优先级高于普通返航，无人机就地下降着陆，模式切换不可用。';
    } else if (s.link === 'lost') {
      cls = 'danger show';
      html = '📵 链路失联：学生指令无法送达，返航程序按「爬升 → 回程 → 下降」自动执行；若与围栏高度冲突将在 WAIT-FENCE 等待，不会穿越。';
    } else if (s.mode === 'return-home') {
      cls = 'warn show';
      html = '🏠 返航程序控制中' + (s.phase === 'wait-fence' ? '（当前：围栏冲突等待）' : '（阶段：' + D.PHASE_LABEL[s.phase] + '）') +
        '。链路恢复只恢复通信，不会自动交权——请点击「我已明确接管」或切换手动/定高。';
    } else {
      banner.className = 'banner';
      banner.textContent = '';
    }
    if (cls) { banner.className = 'banner ' + cls; banner.textContent = html; }
  }

  function renderMetrics(s) {
    const batCls = s.battery <= s.lowBattery ? 'low' : s.battery <= s.lowBattery * 1.5 ? 'mid' : '';
    $('student-metrics').innerHTML =
      metric('高度', D.fmtNum(s.pose.alt) + ' m') +
      '<div class="metric"><div class="k">电量 ' + D.fmtNum(s.battery) + '%</div>' +
      '<div class="battery-bar ' + batCls + '"><i style="width:' + Math.max(0, Math.min(100, s.battery)) + '%"></i></div></div>' +
      metric('坐标', '(' + D.fmtNum(s.pose.x) + ', ' + D.fmtNum(s.pose.y) + ') m') +
      metric('航向', D.fmtNum(((s.heading % 360) + 360) % 360, 0) + '°');
    $('event-count').textContent = s.events.length + ' 条';
    $('map-coord').textContent = '坐标：(' + s.pose.x.toFixed(1) + ', ' + s.pose.y.toFixed(1) + ') m';
  }
  function metric(k, v) {
    return '<div class="metric"><div class="k">' + k + '</div><div class="v">' + v + '</div></div>';
  }

  function flowText(ev) {
    const parts = [];
    if (ev.modeFrom || ev.modeTo) parts.push(D.MODE_LABEL[ev.modeFrom] || '—', '→', D.MODE_LABEL[ev.modeTo] || '—');
    if (ev.phaseFrom || ev.phaseTo) parts.push('(' + (D.PHASE_LABEL[ev.phaseFrom] || '—') + ' → ' + (D.PHASE_LABEL[ev.phaseTo] || '—') + ')');
    if (ev.linkFrom || ev.linkTo) parts.push(D.LINK_LABEL[ev.linkFrom] || '—', '→', D.LINK_LABEL[ev.linkTo] || '—');
    return parts.join(' ');
  }

  function renderEvents(s) {
    if (s.events.length === lastEventSeq) return;
    const list = $('event-list');
    const nearBottom = list.scrollHeight - list.scrollTop - list.clientHeight < 120;
    list.innerHTML = '';
    s.events.slice(-60).forEach(ev => {
      const item = D.el('div', { class: 'event-item kind-' + (ev.kind || 'system') });
      const head = D.el('div', { class: 'event-head' });
      head.appendChild(D.el('span', { class: 'event-time', text: 't=' + D.fmtT(ev.t) }));
      head.appendChild(D.el('span', { class: 'event-title', text: ev.title }));
      const flow = flowText(ev);
      if (flow) head.appendChild(D.el('span', { class: 'event-flow', text: flow }));
      item.appendChild(head);
      item.appendChild(D.el('div', { class: 'event-reason', text: ev.reason }));
      list.appendChild(item);
    });
    lastEventSeq = s.events.length;
    if (nearBottom) list.scrollTop = list.scrollHeight;
  }

  function render(s) {
    lastState = s;
    if (s.t < lastT - 1e-6) trail.length = 0;
    if (s.t > lastT + 1e-6) {
      trail.push({ x: s.pose.x, y: s.pose.y, alt: s.pose.alt });
      if (trail.length > 6000) trail.splice(0, trail.length - 6000);
    }
    lastT = s.t;
    renderBadges(s);
    renderMetrics(s);
    renderEvents(s);
    map.render({
      config: s.config, pose: s.pose, heading: s.heading, trail: trail,
      routeToHome: s.mode === 'return-home',
      droneColor: s.mode === 'low-descent' ? '#fca5a5' : (s.phase === 'wait-fence' ? '#fbbf24' : '#e8f0fb')
    });
    alt.render({ config: s.config, alt: s.pose.alt, droneColor: s.mode === 'low-descent' ? '#fca5a5' : '#e8f0fb' });
  }

  D.pollState(render, 180);
})();
