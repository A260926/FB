/* 教员台：参数设置、故障注入、剧本装载、地图点选、实时事件流。 */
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
  let pickMode = null;
  let fencePick = null;

  // ---------- 表单与参数 ----------
  const num = id => {
    const v = parseFloat($(id).value);
    return isNaN(v) ? 0 : v;
  };
  function syncPair(rangeId, numId, outId) {
    const r = $(rangeId), n = $(numId), out = outId ? $(outId) : null;
    const sync = (src) => {
      const v = parseFloat(src.value);
      if (!isNaN(v)) { r.value = v; n.value = v; if (out) out.textContent = v; }
    };
    r.addEventListener('input', () => sync(r));
    n.addEventListener('input', () => sync(n));
  }
  syncPair('cruise-alt', 'cruise-alt-num', 'cruise-alt-out');
  syncPair('battery', 'battery-num', 'battery-out');

  function readConfig() {
    const hx = num('home-x'), hy = num('home-y');
    return {
      home: { x: hx, y: hy },
      fence: { x0: num('fence-x0'), y0: num('fence-y0'), x1: num('fence-x1'), y1: num('fence-y1'), top: num('fence-top') },
      cruiseAlt: num('cruise-alt'),
      battery: num('battery'),
      lowBattery: num('low-battery'),
      drainPerSec: num('drain-rate'),
      startPose: { x: hx, y: hy, alt: 0 },
      startMode: 'manual',
      manualSpeed: 6, manualVertSpeed: 2.5,
      returnSpeed: 8, climbRate: 3, descendRate: 2.5,
      fenceClearance: 1, maxAlt: 120,
      bounds: { xMin: -200, yMin: -120, xMax: 200, yMax: 120 }
    };
  }

  function fillFormFromConfig(cfg) {
    if (!cfg) return;
    $('home-x').value = Math.round(cfg.home.x);
    $('home-y').value = Math.round(cfg.home.y);
    $('fence-x0').value = cfg.fence.x0;
    $('fence-y0').value = cfg.fence.y0;
    $('fence-x1').value = cfg.fence.x1;
    $('fence-y1').value = cfg.fence.y1;
    $('fence-top').value = cfg.fence.top;
    $('cruise-alt').value = cfg.cruiseAlt;
    $('cruise-alt-num').value = cfg.cruiseAlt;
    $('cruise-alt-out').textContent = cfg.cruiseAlt;
    $('battery').value = cfg.battery;
    $('battery-num').value = cfg.battery;
    $('battery-out').textContent = cfg.battery;
    $('low-battery').value = cfg.lowBattery;
    $('drain-rate').value = cfg.drainPerSec;
  }

  // ---------- 地图点选 ----------
  const hint = $('pick-hint');
  function setPick(mode) {
    pickMode = (pickMode === mode) ? null : mode;
    fencePick = null;
    if (!pickMode) {
      hint.classList.remove('show');
      map.setPickHandler(null);
      $('pick-home-btn').classList.remove('active');
      $('pick-fence-btn').classList.remove('active');
      return;
    }
    hint.classList.add('show');
    $('pick-home-btn').classList.toggle('active', pickMode === 'home');
    $('pick-fence-btn').classList.toggle('active', pickMode === 'fence');
    map.setPickHandler((x, y) => {
      if (pickMode === 'home') {
        $('home-x').value = Math.round(x * 10) / 10;
        $('home-y').value = Math.round(y * 10) / 10;
        D.toast('起降点已设为 (' + x.toFixed(1) + ', ' + y.toFixed(1) + ')，点击「应用设置并开始」生效', 'ok');
        setPick(null);
      } else if (pickMode === 'fence') {
        if (!fencePick) {
          fencePick = { x, y };
          hint.textContent = '围栏第一角已记录 (' + x.toFixed(1) + ',' + y.toFixed(1) + ')，请点击对角点';
        } else {
          const a = fencePick;
          $('fence-x0').value = Math.min(a.x, x);
          $('fence-x1').value = Math.max(a.x, x);
          $('fence-y0').value = Math.min(a.y, y);
          $('fence-y1').value = Math.max(a.y, y);
          D.toast('围栏两角已设置，可补充顶部高度后应用', 'ok');
          setPick(null);
        }
      }
    });
    hint.textContent = pickMode === 'home' ? '在地图上点击起降点位置' : '在地图上点击围栏矩形的第一个角';
  }
  $('pick-home-btn').addEventListener('click', () => setPick('home'));
  $('pick-fence-btn').addEventListener('click', () => setPick('fence'));

  // 鼠标坐标读数
  $('map-svg').addEventListener('mousemove', (e) => {
    const pt = $('map-svg').createSVGPoint();
    pt.x = e.clientX; pt.y = e.clientY;
    const ctm = $('map-svg').getScreenCTM();
    if (!ctm || !map.view) return;
    const p = pt.matrixTransform(ctm.inverse());
    const w = map.s2w(p.x, p.y);
    $('map-coord').textContent = '坐标：(' + w.x.toFixed(1) + ', ' + w.y.toFixed(1) + ') m';
  });

  // ---------- 指令 ----------
  async function send(cmd, extra, okMsg) {
    try {
      const resp = await D.command(cmd, extra);
      if (resp && resp.state) render(resp.state);
      if (okMsg) D.toast(okMsg, 'ok');
      return resp;
    } catch (err) {
      D.toast(err.message || '指令被拒绝', 'error');
      return null;
    }
  }

  $('apply-btn').addEventListener('click', () => {
    const cfg = readConfig();
    if (cfg.cruiseAlt <= 0 || cfg.cruiseAlt > 500) { D.toast('飞行高度需在 (0,500] m', 'error'); return; }
    if (cfg.battery < 0 || cfg.battery > 100) { D.toast('初始电量需在 0–100%', 'error'); return; }
    trail.length = 0; lastT = -1; lastEventSeq = 0;
    send('configure', { config: cfg, start: true }, '参数已应用，演练时钟开始推进');
  });
  $('reset-btn').addEventListener('click', () => {
    trail.length = 0; lastT = -1; lastEventSeq = 0;
    send('reset', null, '已复位到当前设置的就绪状态');
  });
  $('resume-btn').addEventListener('click', () => {
    const st = lastState;
    if (!st) return;
    if (st.status === 'ready') send('start', null, '演练开始');
    else if (st.status === 'paused') send('resume', null, '模拟继续');
    else if (st.status === 'landed') D.toast('演练已着陆，请点击「复位」或重新应用设置', 'error');
  });
  $('pause-btn').addEventListener('click', () => send('pause', null, '已暂停：时间、电量与运动冻结'));
  $('link-lost-btn').addEventListener('click', () => send('link_lost', null, '已注入链路失联'));
  $('link-restored-btn').addEventListener('click', () => send('link_restored', null, '链路已恢复（操纵权仍在返航程序）'));
  $('speed-select').addEventListener('change', (e) => send('set_speed', { speed: parseFloat(e.target.value) }));
  $('replan-btn').addEventListener('click', () => {
    const alt = parseFloat($('replan-alt').value);
    if (!(alt > 0)) { D.toast('请输入有效的返航高度', 'error'); return; }
    send('replan', { returnAlt: alt }, '已提交重新规划');
  });
  $('export-events-btn').addEventListener('click', async () => {
    try {
      const data = await D.api('/api/events');
      const blob = new Blob([JSON.stringify(data, null, 2)], { type: 'application/json' });
      const a = document.createElement('a');
      a.href = URL.createObjectURL(blob);
      a.download = 'drill-events-' + Date.now() + '.json';
      a.click();
      URL.revokeObjectURL(a.href);
    } catch (e) { D.toast('导出失败: ' + e.message, 'error'); }
  });

  // ---------- 剧本清单 ----------
  async function loadScenarios() {
    try {
      const data = await D.api('/api/scenarios');
      const box = $('scenario-list');
      box.innerHTML = '';
      (data.scenarios || []).forEach(sc => {
        const card = D.el('div', { class: 'scenario-card' });
        card.appendChild(D.el('h4', { text: sc.title }));
        card.appendChild(D.el('p', { text: sc.description }));
        const tags = D.el('div', { class: 'tags' });
        (sc.tags || []).forEach(t => tags.appendChild(D.el('span', { class: 'tag', text: t })));
        card.appendChild(tags);
        const btn = D.el('button', {
          class: 'btn btn-primary btn-sm', type: 'button',
          text: '载入并运行剧本'
        });
        btn.addEventListener('click', async () => {
          trail.length = 0; lastT = -1; lastEventSeq = 0;
          const r = await send('load_scenario', { scenarioId: sc.id }, '剧本《' + sc.title + '》已载入并开始');
          if (r && r.state) fillFormFromConfig(r.state.config);
        });
        card.appendChild(btn);
        box.appendChild(card);
      });
    } catch (e) {
      $('scenario-list').innerHTML = '<p class="small">剧本清单加载失败：' + e.message + '</p>';
    }
  }

  // ---------- 渲染 ----------
  function renderBadges(s) {
    $('inst-badges').innerHTML =
      D.modeBadge(s.mode) +
      (s.mode === 'return-home' || s.mode === 'low-descent' ? D.phaseBadge(s.phase) : '') +
      '<span class="badge link-' + s.link + '"><span class="lamp"></span>' + D.LINK_LABEL[s.link] + '</span>' +
      '<span class="badge status-' + s.status + '">' + D.STATUS_LABEL[s.status] + '</span>' +
      (s.takeover ? '<span class="badge" style="color:#6ee7b7;border-color:#047857">操纵权：学生</span>'
        : '<span class="badge" style="color:#fcd34d;border-color:#b45309">操纵权：自主程序</span>');
    $('clock-t').textContent = s.t.toFixed(1);
    $('clock-status').textContent = D.STATUS_LABEL[s.status] + (s.scriptTitle ? ' · ' + s.scriptTitle : '');

    $('pause-btn').disabled = s.status !== 'running';
    $('resume-btn').disabled = s.status === 'running';
    $('resume-btn').textContent = s.status === 'paused' ? '▶ 继续模拟' : (s.status === 'ready' ? '▶ 开始模拟' : '▶ 运行中');
    if (String(s.timeScale) !== $('speed-select').value) $('speed-select').value = String(s.timeScale);
  }

  function renderMetrics(s) {
    const batCls = s.battery <= s.lowBattery ? 'low' : s.battery <= s.lowBattery * 1.5 ? 'mid' : '';
    $('inst-metrics').innerHTML =
      metric('高度', D.fmtNum(s.pose.alt) + ' m') +
      '<div class="metric"><div class="k">电量 ' + D.fmtNum(s.battery) + '% / 阈值 ' + s.lowBattery + '%</div>' +
      '<div class="battery-bar ' + batCls + '"><i style="width:' + Math.max(0, Math.min(100, s.battery)) + '%"></i></div></div>' +
      metric('坐标 X', D.fmtNum(s.pose.x) + ' m') +
      metric('坐标 Y', D.fmtNum(s.pose.y) + ' m') +
      metric('航向', D.fmtNum(((s.heading % 360) + 360) % 360, 0) + '°');
    $('event-count').textContent = '共 ' + s.events.length + ' 条事件';
  }
  function metric(k, v) {
    return '<div class="metric"><div class="k">' + k + '</div><div class="v">' + v + '</div></div>';
  }

  function renderWait(s) {
    const panel = $('wait-panel');
    const row = $('replan-row');
    if (s.phase === 'wait-fence' && s.waitReason) {
      panel.className = 'banner warn show';
      panel.textContent = '⛔ ' + s.waitReason;
      row.classList.remove('hidden');
      if (s.wait && $('replan-alt').dataset.touched !== '1') {
        $('replan-alt').value = Math.ceil(s.wait.fenceTop + 10);
      }
    } else {
      panel.className = 'banner warn';
      panel.textContent = '';
      row.classList.add('hidden');
    }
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
    s.events.forEach(ev => {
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
    // 客户端轨迹累积：逻辑时间回退说明发生了复位/换剧本。
    if (s.t < lastT - 1e-6) { trail.length = 0; }
    if (s.t > lastT + 1e-6) {
      trail.push({ x: s.pose.x, y: s.pose.y, alt: s.pose.alt });
      if (trail.length > 6000) trail.splice(0, trail.length - 6000);
    }
    lastT = s.t;

    renderBadges(s);
    renderMetrics(s);
    renderWait(s);
    renderEvents(s);
    map.render({
      config: s.config, pose: s.pose, heading: s.heading, trail: trail,
      routeToHome: s.mode === 'return-home',
      droneColor: s.mode === 'low-descent' ? '#fca5a5' : (s.phase === 'wait-fence' ? '#fbbf24' : '#e8f0fb')
    });
    alt.render({ config: s.config, alt: s.pose.alt, droneColor: s.mode === 'low-descent' ? '#fca5a5' : '#e8f0fb' });
  }

  $('replan-alt').addEventListener('input', e => { e.target.dataset.touched = '1'; });

  loadScenarios();
  D.pollState(render, 200);
})();
