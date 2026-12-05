/* 回放页：基于 /api/replay 的事件 + 帧数据，逐帧重播地图/高度尺，
   事件时间线展示每一次状态改变的原因，点击事件可跳转核对。 */
(function () {
  'use strict';
  const D = window.Drill;
  const map = new window.DrillMap(document.getElementById('map-svg'));
  const alt = new window.DrillAltimeter(document.getElementById('alt-svg'));
  const $ = id => document.getElementById(id);

  let data = null;
  let frames = [];
  let events = [];
  let fullView = null;
  let replayT = 0;
  let playing = false;
  let rafId = null;
  let lastWall = 0;
  let selectedSeq = 0;
  const eventNodes = new Map();

  function flowText(ev) {
    const parts = [];
    if (ev.modeFrom || ev.modeTo) parts.push(D.MODE_LABEL[ev.modeFrom] || '—', '→', D.MODE_LABEL[ev.modeTo] || '—');
    if (ev.phaseFrom || ev.phaseTo) parts.push('(' + (D.PHASE_LABEL[ev.phaseFrom] || '—') + ' → ' + (D.PHASE_LABEL[ev.phaseTo] || '—') + ')');
    if (ev.linkFrom || ev.linkTo) parts.push(D.LINK_LABEL[ev.linkFrom] || '—', '→', D.LINK_LABEL[ev.linkTo] || '—');
    return parts.join(' ');
  }

  function frameIndexAt(t) {
    // 最后一个 t <= replayT 的帧
    let lo = 0, hi = frames.length - 1, ans = 0;
    while (lo <= hi) {
      const mid = (lo + hi) >> 1;
      if (frames[mid].t <= t + 1e-9) { ans = mid; lo = mid + 1; }
      else hi = mid - 1;
    }
    return ans;
  }

  function currentEventAt(t) {
    let cur = null;
    for (const ev of events) { if (ev.t <= t + 1e-9) cur = ev; else break; }
    return cur;
  }

  function buildEventList() {
    const list = $('event-list');
    list.innerHTML = '';
    eventNodes.clear();
    events.forEach(ev => {
      const item = D.el('div', { class: 'event-item kind-' + (ev.kind || 'system'), 'data-seq': String(ev.seq) });
      const head = D.el('div', { class: 'event-head' });
      head.appendChild(D.el('span', { class: 'event-time', text: 't=' + D.fmtT(ev.t) }));
      head.appendChild(D.el('span', { class: 'event-title', text: ev.title }));
      const flow = flowText(ev);
      if (flow) head.appendChild(D.el('span', { class: 'event-flow', text: flow }));
      item.appendChild(head);
      item.appendChild(D.el('div', { class: 'event-reason', text: ev.reason }));
      item.addEventListener('click', () => seekToEvent(ev));
      list.appendChild(item);
      eventNodes.set(ev.seq, item);
    });
  }

  function showSelectedEvent(ev) {
    const box = $('selected-event');
    if (!ev) { box.style.display = 'none'; return; }
    box.style.display = 'block';
    box.className = 'event-item kind-' + (ev.kind || 'system') + ' replay-event-selected';
    box.innerHTML = '';
    const head = D.el('div', { class: 'event-head' });
    head.appendChild(D.el('span', { class: 'event-time', text: 't=' + D.fmtT(ev.t) }));
    head.appendChild(D.el('span', { class: 'event-title', text: ev.title }));
    const flow = flowText(ev);
    if (flow) head.appendChild(D.el('span', { class: 'event-flow', text: flow }));
    box.appendChild(head);
    box.appendChild(D.el('div', { class: 'event-reason', text: ev.reason }));
    if (ev.wait) {
      const w = ev.wait;
      box.appendChild(D.el('div', { class: 'event-reason', style: 'margin-top:6px;color:#fca5a5',
        text: '📐 冲突数据：返航高度 ' + w.returnAlt.toFixed(1) + 'm vs 围栏顶部 ' + w.fenceTop.toFixed(1) +
          'm；等待点 (' + w.at.x.toFixed(1) + ', ' + w.at.y.toFixed(1) + ')；起降点 (' + w.home.x.toFixed(1) + ', ' + w.home.y.toFixed(1) + ')' }));
    }
  }

  function renderFrame() {
    if (!frames.length || !data) return;
    const idx = frameIndexAt(replayT);
    const f = frames[idx];
    const trail = frames.slice(0, idx + 1).map(p => ({ x: p.x, y: p.y }));
    map.render({
      config: data.config, pose: { x: f.x, y: f.y, alt: f.alt }, heading: f.heading,
      trail: trail, view: fullView,
      routeToHome: f.mode === 'return-home',
      droneColor: f.mode === 'low-descent' ? '#fca5a5' : (f.phase === 'wait-fence' ? '#fbbf24' : '#e8f0fb')
    });
    alt.render({ config: data.config, alt: f.alt, droneColor: f.mode === 'low-descent' ? '#fca5a5' : '#e8f0fb' });
    $('map-coord').textContent = '坐标：(' + f.x.toFixed(1) + ', ' + f.y.toFixed(1) + ') m';

    $('replay-badges').innerHTML =
      D.modeBadge(f.mode) +
      (f.mode === 'return-home' || f.mode === 'low-descent' ? D.phaseBadge(f.phase) : '') +
      '<span class="badge link-' + f.link + '"><span class="lamp"></span>' + D.LINK_LABEL[f.link] + '</span>' +
      '<span class="badge status-' + f.status + '">' + D.STATUS_LABEL[f.status] + '</span>';
    const batCls = f.battery <= data.config.lowBattery ? 'low' : f.battery <= data.config.lowBattery * 1.5 ? 'mid' : '';
    $('replay-metrics').innerHTML =
      '<div class="metric"><div class="k">回放时刻</div><div class="v">' + f.t.toFixed(1) + 's</div></div>' +
      '<div class="metric"><div class="k">高度</div><div class="v">' + f.alt.toFixed(1) + ' m</div></div>' +
      '<div class="metric"><div class="k">电量 ' + f.battery.toFixed(1) + '%</div><div class="battery-bar ' + batCls + '"><i style="width:' + Math.max(0, Math.min(100, f.battery)) + '%"></i></div></div>' +
      '<div class="metric"><div class="k">坐标</div><div class="v" style="font-size:.95rem">(' + f.x.toFixed(0) + ', ' + f.y.toFixed(0) + ')</div></div>';

    const lastT = frames[frames.length - 1].t;
    $('replay-time').textContent = replayT.toFixed(1) + ' / ' + lastT.toFixed(1) + 's';
    $('timeline').value = String(Math.round(replayT * 10));

    // 事件高亮 / 未来变暗
    const curEv = currentEventAt(replayT);
    events.forEach(ev => {
      const node = eventNodes.get(ev.seq);
      if (!node) return;
      node.classList.toggle('future', ev.t > replayT + 1e-9);
      node.classList.toggle('current', curEv && ev.seq === curEv.seq);
    });
    if (selectedSeq === 0 && curEv) showSelectedEvent(curEv);
  }

  function seekTo(t, ev) {
    stopPlay();
    replayT = Math.max(0, Math.min(lastT(), t));
    if (ev) { selectedSeq = ev.seq; showSelectedEvent(ev); }
    renderFrame();
    const node = ev ? eventNodes.get(ev.seq) : null;
    if (node) node.scrollIntoView({ block: 'nearest', behavior: 'smooth' });
  }
  function seekToEvent(ev) { seekTo(ev.t, ev); }

  function lastT() { return frames.length ? frames[frames.length - 1].t : 0; }

  function stepEvent(dir) {
    if (!events.length) return;
    let target = null;
    if (dir > 0) target = events.find(ev => ev.t > replayT + 0.05);
    else {
      for (let i = events.length - 1; i >= 0; i--) if (events[i].t < replayT - 0.05) { target = events[i]; break; }
    }
    if (target) seekToEvent(target);
    else seekTo(dir > 0 ? lastT() : 0);
  }

  function playLoop(now) {
    if (!playing) return;
    if (!lastWall) lastWall = now;
    const dtReal = (now - lastWall) / 1000;
    lastWall = now;
    replayT += dtReal; // 1× 回放逻辑时间
    if (replayT >= lastT()) {
      replayT = lastT();
      renderFrame();
      stopPlay();
      $('play-btn').textContent = '▶ 播放';
      return;
    }
    renderFrame();
    // 让当前事件保持在时间线视野内
    const cur = currentEventAt(replayT);
    if (cur && eventNodes.has(cur.seq)) {
      const node = eventNodes.get(cur.seq);
      const list = $('event-list');
      if (node.offsetTop < list.scrollTop || node.offsetTop > list.scrollTop + list.clientHeight - 60) {
        node.scrollIntoView({ block: 'nearest' });
      }
    }
    rafId = requestAnimationFrame(playLoop);
  }
  function startPlay() {
    if (replayT >= lastT() - 0.01) replayT = 0;
    playing = true; lastWall = 0;
    $('play-btn').textContent = '⏸ 暂停';
    rafId = requestAnimationFrame(playLoop);
  }
  function stopPlay() {
    playing = false;
    if (rafId) cancelAnimationFrame(rafId);
    rafId = null;
    $('play-btn').textContent = '▶ 播放';
  }

  $('play-btn').addEventListener('click', () => playing ? stopPlay() : startPlay());
  $('step-back-btn').addEventListener('click', () => stepEvent(-1));
  $('step-forward-btn').addEventListener('click', () => stepEvent(1));
  $('timeline').max = '10000';
  $('timeline').addEventListener('input', e => {
    stopPlay();
    replayT = parseFloat(e.target.value) / 10;
    selectedSeq = 0;
    showSelectedEvent(currentEventAt(replayT));
    renderFrame();
  });

  async function init() {
    try {
      data = await D.api('/api/replay');
      frames = (data.frames || []).slice().sort((a, b) => a.t - b.t);
      events = (data.events || []).slice().sort((a, b) => a.seq - b.seq);
      $('replay-title').textContent = data.scenarioTitle ? ('剧本回放 · ' + data.scenarioTitle) : '当前演练回放';
      if (!frames.length) {
        $('event-list').innerHTML = '<p class="small">暂无回放帧：请先在教员台开始一次演练或载入剧本。</p>';
        return;
      }
      fullView = map.computeView(data.config, frames, frames[0]);
      $('timeline').max = String(Math.round(lastT() * 10));
      buildEventList();
      replayT = 0;
      renderFrame();
    } catch (e) {
      $('event-list').innerHTML = '<p class="small">回放数据加载失败：' + e.message + '</p>';
    }
  }
  init();
})();
