/*!
 * 应用总装：创建唯一实时 Station，接入键盘 / 真实 Gamepad / 虚拟面板三类来源，
 * 驱动训练台视图、输入图、对比画布、设备列表、向导、回放器、材料与自检；
 * 维护 rAF 主循环、标签页、教员设置持久化与重绑会话横幅。
 *
 * 自动化/评测钩子：window.station（核心门面）、window.TrainingStation（本 App）、
 * window.TS（全部核心与浏览器模块）。
 */
(function () {
  'use strict';
  const TS = window.TS;
  const { el, $, $$, toast } = TS.Dom;
  const { ACTION_DEFS, ACTION_MAP } = TS.Actions;

  const SETTINGS_KEY = 'ts-station-settings-v1';
  const CALIB_KEY = 'ts-station-calibration-v1';
  const DEFAULT_SETTINGS = { deadzone: 0.18, dirThreshold: 0.4, directionStick: 0, swapXY: false, invertX: false, invertY: false };

  /* ---------------- 持久化（localStorage 不可用时静默退化为内存） ---------------- */
  function loadJSON(key) {
    try { const raw = localStorage.getItem(key); return raw ? JSON.parse(raw) : null; } catch (_) { return null; }
  }
  function saveJSON(key, value) {
    try { localStorage.setItem(key, JSON.stringify(value)); } catch (_) { /* 隐私模式/文件限制 */ }
  }

  /* ---------------- 核心站与来源 ---------------- */
  const station = new TS.Station.Station();
  const savedSettings = loadJSON(SETTINGS_KEY);
  if (savedSettings && typeof savedSettings === 'object') station.setOptions(Object.assign({}, DEFAULT_SETTINGS, savedSettings));
  const savedCal = loadJSON(CALIB_KEY);
  if (savedCal && typeof savedCal === 'object') station.loadCalibrationJSON(savedCal);

  const keyboard = new TS.KeyboardFeed.KeyboardFeed();
  keyboard.attach();
  station.addFeed({ id: 'keyboard', snapshot: () => keyboard.snapshot() });

  const gamepad = new TS.GamepadFeed.GamepadFeed();
  gamepad.attach(station);

  const virtualPanel = new TS.VirtualPanel.VirtualPanel();
  station.addFeed({ id: 'virtual-panel', snapshot: () => virtualPanel.snapshot() });

  /* ---------------- 视图控制器 ---------------- */
  const lampPanel = new TS.StageViews.LampPanel($('#lampPanel'), $('#lampSources'));
  const directionView = new TS.StageViews.DirectionView();
  const graphView = new TS.GraphView.GraphView($('#inputGraph'));
  const comparison = new TS.ComparisonView.ComparisonView($('#compareCanvas'), $('#compareDiff'));
  const deviceList = new TS.StageViews.DeviceList($('#realPadList'), {
    onAssign: (sessionId, st) => { station.setSessionStation(sessionId, st); toast(`站台分配已更新：${st || '未分配'}`); },
    onDisconnect: (sessionId) => station.devices.disconnectSession(sessionId, 'ui-disconnect'),
    onSimButton: (sessionId, index, pressed, buttons) => station.devices.updateState(sessionId, { buttons })
  });
  const wizard = new TS.CalibrationWizard.CalibrationWizard();
  wizard.onApplied = (appliedStation) => saveJSON(CALIB_KEY, appliedStation.calibrationToJSON());
  const replay = new TS.ReplayUI.ReplayUI(station, {
    onReplayEnter: () => { app.exitMaterial(); comparison.history.length = 0; },
    onReplayExit: () => { comparison.history.length = 0; }
  });
  const materials = new TS.MaterialsUI.MaterialsUI($('#materialCards'), null);
  const selfTest = new TS.SelfTestUI.SelfTestUI();

  /* ---------------- 标签页 ---------------- */
  const tabButtons = $$('.tab-btn');
  const tabPanels = $$('.tab-panel');
  function setTab(name) {
    for (const b of tabButtons) b.classList.toggle('active', b.dataset.tab === name);
    for (const p of tabPanels) p.classList.toggle('active', p.id === 'tab-' + name);
    if (name !== 'train' && name !== 'materials') app.exitMaterial();
    if (name === 'replay') requestAnimationFrame(() => replay.draw());
    if (name === 'selftest') { /* 结果已在启动时运行 */ }
  }
  for (const b of tabButtons) b.addEventListener('click', () => setTab(b.dataset.tab));

  /* ---------------- 绑定表 ---------------- */
  const bindingTableEl = $('#bindingTable');
  class BindingTable {
    constructor() { this.sig = ''; }
    sync() {
      const sig = JSON.stringify(station.bindings.snapshot());
      if (sig === this.sig) return;
      this.sig = sig;
      this.render();
    }
    render() {
      bindingTableEl.innerHTML = '';
      for (const def of ACTION_DEFS) {
        const sources = station.bindings.sourcesForAction(def.id);
        const chips = el('div', { class: 'bind-chips' });
        for (const sid of sources) {
          const family = TS.Sources.parseSourceId(sid).family;
          const chip = el('span', { class: 'bind-chip ' + family, title: sid }, [
            document.createTextNode(TS.Sources.describeSource(sid) + ' '),
            el('button', {
              title: '移除该来源',
              'aria-label': '移除来源 ' + sid,
              onclick: () => { station.bindings.unbind(def.id, sid); toast(`已移除 ${TS.Sources.describeSource(sid)}`); }
            }, '×')
          ]);
          chips.appendChild(chip);
        }
        if (!sources.length) chips.appendChild(el('span', { class: 'bind-empty' }, '未绑定任何来源'));
        const rebindBtn = el('button', {
          class: 'btn btn-primary',
          onclick: () => app.startRebind(def.id)
        }, '重绑按钮');
        const row = el('div', { class: 'bind-row', style: { '--lamp': def.color } }, [
          el('div', { class: 'bind-row-head' }, [
            el('span', { class: 'bind-color' }),
            el('span', { class: 'bind-name' }, def.label),
            el('span', { class: 'bind-group' }, def.group === 'direction' ? '玩家一 · 方向' : '玩家二 · 动作灯'),
            el('span', { class: 'bind-actions' }, [rebindBtn])
          ]),
          chips
        ]);
        bindingTableEl.appendChild(row);
      }
    }
  }
  const bindingTable = new BindingTable();
  bindingTable.render();

  /* ---------------- 重绑横幅 ---------------- */
  const rebindBanner = $('#rebindBanner');
  const rebindText = $('#rebindText');
  function refreshRebindBanner(desc) {
    if (desc && desc.active && desc.actionId) {
      const def = ACTION_MAP.get(desc.actionId);
      rebindText.textContent = `正在为「${def ? def.label : desc.actionId}」重绑：请按下新的手柄按钮（旧按钮的松开仍会正常收尾）…`;
      rebindBanner.classList.remove('hidden');
    } else {
      rebindBanner.classList.add('hidden');
    }
  }
  station.onEvent((type, payload) => {
    if (type === 'rebind-state') refreshRebindBanner(payload);
    if (type === 'rebind-applied') {
      const def = ACTION_MAP.get(payload.actionId);
      toast(`「${def ? def.label : payload.actionId}」已重绑到 ${TS.Sources.describeSource(payload.sourceId)}`, 'ok');
      refreshRebindBanner(null);
      bindingTable.sig = '';
    }
    if (type === 'calibration') renderCalibStatus();
  });
  $('#cancelRebindBtn').addEventListener('click', () => station.cancelRebind('user-cancel'));
  window.addEventListener('keydown', (e) => {
    if (e.key === 'Escape' && station.rebind.active) station.cancelRebind('esc');
  });

  /* ---------------- 教员设置控件 ---------------- */
  const dzRange = $('#deadzoneRange');
  const dzValue = $('#dzValue');
  const thRange = $('#dirThresholdRange');
  const thValue = $('#dirThValue');
  const swapSticksBtn = $('#swapSticksBtn');
  const swapSticksState = $('#swapSticksState');
  const swapXYBtn = $('#swapXYBtn');
  const invertXBtn = $('#invertXBtn');
  const invertYBtn = $('#invertYBtn');

  function syncSettingControls() {
    const o = station.options;
    dzRange.value = String(Math.round((o.deadzone ?? 0.18) * 100));
    dzValue.textContent = dzRange.value + '%';
    thRange.value = String(Math.round((o.dirThreshold ?? 0.4) * 100));
    thValue.textContent = thRange.value + '%';
    swapSticksBtn.setAttribute('aria-pressed', String(o.directionStick === 1));
    swapSticksState.textContent = '方向来源：' + (o.directionStick === 1 ? '右摇杆（axes 2/3）' : '左摇杆（axes 0/1）');
    swapXYBtn.setAttribute('aria-pressed', String(!!o.swapXY));
    invertXBtn.setAttribute('aria-pressed', String(!!o.invertX));
    invertYBtn.setAttribute('aria-pressed', String(!!o.invertY));
  }
  function persistSettings() { saveJSON(SETTINGS_KEY, station.options); }
  dzRange.addEventListener('input', () => {
    dzValue.textContent = dzRange.value + '%';
    station.setOptions({ deadzone: Number(dzRange.value) / 100 });
    persistSettings();
  });
  thRange.addEventListener('input', () => {
    thValue.textContent = thRange.value + '%';
    station.setOptions({ dirThreshold: Number(thRange.value) / 100 });
    persistSettings();
  });
  swapSticksBtn.addEventListener('click', () => {
    const next = station.options.directionStick === 1 ? 0 : 1;
    station.setDirectionStick(next);
    syncSettingControls(); persistSettings();
    toast(next === 1 ? '方向输入已切换到右摇杆（axes 2/3）' : '方向输入已切换到左摇杆（axes 0/1）', 'ok');
  });
  const bindToggle = (btn, key, label) => btn.addEventListener('click', () => {
    station.setOptions({ [key]: !station.options[key] });
    syncSettingControls(); persistSettings();
    toast(`${label}：${station.options[key] ? '开启' : '关闭'}`, 'ok');
  });
  bindToggle(swapXYBtn, 'swapXY', '交换 X/Y 轴');
  bindToggle(invertXBtn, 'invertX', '反转 X 轴');
  bindToggle(invertYBtn, 'invertY', '反转 Y 轴');
  $('#resetSettingsBtn').addEventListener('click', () => {
    station.setOptions(Object.assign({}, DEFAULT_SETTINGS));
    syncSettingControls(); persistSettings();
    toast('摇杆设置已恢复默认', 'ok');
  });
  $('#openWizardBtn').addEventListener('click', () => wizard.open(app.viewStation()));
  $('#resetBindingsBtn').addEventListener('click', () => { station.resetBindings(); bindingTable.sig = ''; toast('已恢复默认绑定（键盘 + 虚拟 + 当前手柄代次）', 'ok'); });

  function renderCalibStatus() {
    const box = $('#calibStatus');
    const fps = Object.keys(station.calibration || {});
    if (!fps.length) { box.innerHTML = '<div class="calib-line"><span class="no-dot"></span>尚未校准：摇杆按标准 [-1,1] 处理，偏心设备请打开校准向导</div>'; return; }
    box.innerHTML = '';
    for (const fp of fps) {
      const axes = station.calibration[fp].axes || {};
      for (const [axis, cal] of Object.entries(axes)) {
        box.appendChild(el('div', { class: 'calib-line' }, [
          el('span', { class: 'ok-dot' }),
          document.createTextNode(`${fp} · 轴${axis} [${cal.min}, ${cal.center}, ${cal.max}]`)
        ]));
      }
    }
  }
  renderCalibStatus();
  syncSettingControls();

  /* ---------------- 设备页按钮 ---------------- */
  $('#refreshPadsBtn').addEventListener('click', () => {
    gamepad.sync(station);
    const n = station.devices.list().filter((s) => s.kind === 'gamepad').length;
    toast(n ? `扫描到 ${n} 个真实 Gamepad 会话` : '未发现真实手柄：可使用虚拟面板或模拟接入', n ? 'ok' : 'err');
  });
  $('#simConnectBtn').addEventListener('click', () => {
    const s = gamepad.connectSimulated(station.devices);
    toast(`已接入 ${s.label}（命名空间 ${s.namespace}）：在下方卡片点击按钮即可触发`, 'ok');
  });

  /* ---------------- 事件日志 ---------------- */
  const eventLogEl = $('#eventLog');
  $('#clearLogBtn').addEventListener('click', () => { eventLogEl.innerHTML = ''; });
  function appendEdges(frame) {
    if (!frame || !frame.edges || !frame.edges.length) return;
    for (const e of frame.edges.slice(-6)) {
      const row = el('div', { class: 'ev-row ' + e.type }, [
        el('span', { class: 'ev-t' }, (e.t / 1000).toFixed(1) + 's'),
        el('span', { class: 'ev-type' }, e.type === 'press' ? 'PRESS' : 'RELEASE'),
        el('span', { class: 'ev-src' }, e.sourceId + (e.kind ? ` <${e.kind}>` : ''))
      ]);
      eventLogEl.prepend(row);
    }
    while (eventLogEl.children.length > 80) eventLogEl.removeChild(eventLogEl.lastChild);
  }

  /* ---------------- 材料模式（隔离 Station） ---------------- */
  const materialBanner = $('#materialBanner');
  const materialBannerText = $('#materialBannerText');
  const app = {
    material: null,
    viewStation() { return this.material ? this.material.station : station; },
    startMaterial(scenario, onFinish) {
      this.exitMaterial();
      const ms = new TS.Station.Station();
      const player = new TS.MaterialsUI.ScenarioPlayer(scenario, ms);
      player.onFinish = onFinish || ((result) => materials.showPlaybackResult(scenario.id, result));
      this.material = { scenario, station: ms, player };
      materialBannerText.textContent = `材料播放中：${scenario.title} —— 观察输入图与动作灯，结束后卡片给出断言结果`;
      materialBanner.classList.remove('hidden');
      setTab('train');
    },
    exitMaterial() {
      if (!this.material) return;
      this.material = null;
      materialBanner.classList.add('hidden');
      $$('.mc-playing').forEach((n) => { n.textContent = ''; });
      comparison.history.length = 0;
    },
    startRebind(actionId) {
      station.beginRebind(actionId, { acceptKinds: ['button'] });
      setTab('coach');
      toast('重绑已开始：请按下新的手柄按钮', 'ok');
    }
  };
  $('#exitMaterialBtn').addEventListener('click', () => app.exitMaterial());
  materials.app = app;

  // 向导的“载入偏心材料”联动播放材料（向导读取当前视图站）
  wizard.onLoadEccentric = () => {
    const sc = TS.Scenarios.SCENARIOS.find((s) => s.id === 'eccentric-stick');
    app.startMaterial(sc);
  };

  /* ---------------- 状态 chips ---------------- */
  const statusEl = $('#deviceStatus');
  function renderStatus() {
    const realCount = station.devices.list().filter((s) => s.kind === 'gamepad').length;
    const simCount = station.devices.list().filter((s) => s.kind === 'simulated' || s.kind === 'scripted').length;
    const mode = app.material ? `材料：${app.material.scenario.title}` : (replay.replayActive ? '回放中' : '实时输入');
    statusEl.innerHTML = '';
    statusEl.appendChild(el('span', { class: 'chip ' + (realCount ? 'ok' : '') }, [el('span', { class: 'chip-dot' }), `真实手柄 <b>${realCount}</b>`]));
    statusEl.appendChild(el('span', { class: 'chip ' + (simCount ? 'warn' : '') }, [el('span', { class: 'chip-dot' }), `模拟/材料会话 <b>${simCount + (app.material ? 1 : 0)}</b>`]));
    statusEl.appendChild(el('span', { class: 'chip ok' }, [el('span', { class: 'chip-dot' }), '键盘 + 虚拟面板就绪']));
    statusEl.appendChild(el('span', { class: 'chip' }, [el('span', { class: 'chip-dot' }), mode]));
  }

  /* ---------------- 自检（启动即跑一次） ---------------- */
  selfTest.run();

  /* ---------------- 主循环 ---------------- */
  let lastNow = performance.now();
  let frameCounter = 0;
  function loop(now) {
    requestAnimationFrame(loop);
    const dt = Math.min(100, now - lastNow);
    lastNow = now;
    frameCounter++;

    // 真实 Gamepad 轮询（只作用于实时站）
    try { gamepad.sync(station); } catch (_) { /*  API 异常不拖垮页面 */ }

    const viewStation = app.viewStation();
    let frame;

    if (app.material) {
      app.material.player.update(now);
      frame = app.material.station.tick(now);
    } else if (replay.replayActive) {
      replay.frame(dt);
      const snaps = replay.replaySnapshots();
      frame = station.process(snaps || [], replay.cursor);
    } else {
      frame = station.tick(now);
      replay.frame(dt); // 记录中的帧在此写入 recorder
    }

    // 视图刷新
    lampPanel.update(viewStation);
    directionView.update(viewStation, frame);
    graphView.update(viewStation, frame);
    comparison.push(frame);
    comparison.draw();
    comparison.updateDiff(viewStation, frame);
    deviceList.update(station);
    bindingTable.sync();
    wizard.update(viewStation, frame);
    appendEdges(frame);

    if (frameCounter % 15 === 0) renderStatus();
  }
  requestAnimationFrame(loop);
  renderStatus();

  /* ---------------- 对外自动化/评测钩子 ---------------- */
  window.station = station;
  window.TrainingStation = {
    TS, app, station,
    // 便捷驱动：直接按住/松开约定来源（如 'keyboard:k'、'pad1:b0'）
    press(sourceId, kind) { station.manual.press(sourceId, kind || 'source'); },
    release(sourceId) { station.manual.release(sourceId); },
    async wait(ms) { return new Promise((r) => setTimeout(r, ms)); },
    scenarios: TS.Scenarios,
    runSelfTests: () => TS.CoreCases.runCoreTests()
  };

  // 材质检查在控制台留一行可发现信息
  // eslint-disable-next-line no-console
  console.log('[训练台] 已启动：window.station / window.TrainingStation 可用于自动化驱动；测试见 npm test');
})();
