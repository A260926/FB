/*!
 * 训练台舞台视图：动作灯面板、方向罗盘 + 摇杆原始/处理叠加画布、真实/模拟设备列表。
 * 全部为命令式 DOM/Canvas 更新，每帧由 app 驱动。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});
  const { el, $, $$, setupCanvas, clamp } = TS.Dom;
  const { ACTION_DEFS, LIGHT_ACTIONS } = TS.Actions;
  const { describeSource, parseSourceId } = TS.Sources;

  /* ---------------- 动作灯面板 ---------------- */
  class LampPanel {
    constructor(panelEl, detailEl) {
      this.panelEl = panelEl;
      this.detailEl = detailEl;
      this.cards = new Map();
      this.detailRows = new Map();
      this._build();
    }

    _build() {
      this.panelEl.innerHTML = '';
      this.detailEl.innerHTML = '';
      for (const def of ACTION_DEFS.filter((a) => a.group === 'light')) {
        const chips = el('div', { class: 'lamp-source-chips' });
        const card = el('div', { class: 'lamp', style: { '--lamp': def.color }, dataset: { action: def.id } }, [
          el('div', { class: 'lamp-bulb' }, def.short),
          el('div', { class: 'lamp-name' }, def.label),
          el('div', { class: 'lamp-key' }, '键 ' + def.keyHint),
          chips
        ]);
        this.panelEl.appendChild(card);
        this.cards.set(def.id, { card, chips });

        const srcLine = el('span', { class: 'ld-sources' }, '—');
        const row = el('div', { class: 'lamp-detail-row off', style: { '--lamp': def.color } }, [
          el('span', { class: 'ld-dot' }),
          el('span', { class: 'ld-name' }, def.short + ' 灯'),
          srcLine
        ]);
        this.detailEl.appendChild(row);
        this.detailRows.set(def.id, { row, srcLine });
      }
    }

    update(station) {
      for (const def of ACTION_DEFS.filter((a) => a.group === 'light')) {
        const active = station.isActionHeld(def.id);
        const sources = station.actionSources(def.id);
        const refs = this.cards.get(def.id);
        refs.card.classList.toggle('on', active);
        const chipKey = sources.join('|');
        if (refs.chips.dataset.key !== chipKey) {
          refs.chips.dataset.key = chipKey;
          refs.chips.innerHTML = '';
          for (const sid of sources.slice(0, 4)) {
            refs.chips.appendChild(el('span', { class: 'src-chip active', title: sid }, describeSource(sid)));
          }
          if (sources.length > 4) refs.chips.appendChild(el('span', { class: 'src-chip active' }, '+' + (sources.length - 4)));
          if (sources.length === 0) refs.chips.appendChild(el('span', { class: 'src-chip' }, '未按住'));
        }
        const d = this.detailRows.get(def.id);
        d.row.classList.toggle('off', !active);
        d.srcLine.textContent = sources.length ? sources.map(describeSource).join(' ＋ ') : '（无来源持有）';
      }
    }
  }

  /* ---------------- 方向指示（罗盘 + 摇杆画布 + 读数） ---------------- */
  class DirectionView {
    constructor() {
      this.canvas = $('#stickCanvas');
      this.readout = $('#stickReadout');
      this.compassDot = $('#compassDot');
      this.arrowEls = $$('#compass [data-dir]');
      this.readouts = {};
      this._buildReadouts();
      this._resize = () => this._setup();
      window.addEventListener('resize', this._resize);
      this._setup();
    }

    _setup() {
      if (!this.canvas) return;
      this.surface = setupCanvas(this.canvas);
    }

    _buildReadouts() {
      const items = [
        ['rawX', '原始轴 X', ''], ['rawY', '原始轴 Y', 'warn'],
        ['normX', '校准归一 X', ''], ['normY', '校准归一 Y', ''],
        ['out', '最终向量 (x,y)', 'ok'], ['sector', '方向扇区 / 强度', '']
      ];
      this.readout.innerHTML = '';
      for (const [key, label, cls] of items) {
        const v = el('span', { class: 'v ' + cls }, '—');
        this.readout.appendChild(el('div', { class: 'readout-item' }, [el('span', { class: 'k' }, label), v]));
        this.readouts[key] = v;
      }
    }

    pickStick(frame, directionStick) {
      if (!frame || !frame.sticks || !frame.sticks.length) return null;
      let best = null;
      let bestScore = -1;
      for (const s of frame.sticks) {
        let score = s.magnitude * 10;
        if (s.stickIndex === directionStick) score += 2;
        if (String(s.prefix || '').includes('virtual:p1-stick0')) score += 1;
        if (score > bestScore) { bestScore = score; best = s; }
      }
      return best;
    }

    update(station, frame) {
      // 罗盘四箭头（最终动作状态）
      for (const arrow of this.arrowEls) {
        arrow.classList.toggle('lit', station.isActionHeld(arrow.dataset.dir));
      }
      const stick = this.pickStick(frame, station.options.directionStick || 0);
      this._draw(stick, station.options);
      this._updateReadouts(stick);
      if (this.compassDot) {
        const ox = stick ? stick.outX : 0;
        const oy = stick ? stick.outY : 0;
        this.compassDot.setAttribute('cx', String(20 + ox * 12));
        this.compassDot.setAttribute('cy', String(20 - oy * 12));
      }
      const tag = $('#p1DeviceTag');
      if (tag) tag.textContent = stick ? `摇杆${(stick.stickIndex || 0) + 1} · ${TS.math.SECTOR_LABEL[stick.sector] || '居中'}` : '键盘 / 虚拟面板';
    }

    _updateReadouts(s) {
      const set = (k, text, cls) => {
        const node = this.readouts[k];
        if (!node) return;
        node.textContent = text;
        if (cls) { node.className = 'v ' + cls; }
      };
      if (!s) {
        set('rawX', '—'); set('rawY', '—'); set('normX', '—'); set('normY', '—');
        set('out', '—'); set('sector', '等待摇杆输入');
        return;
      }
      const f3 = (v) => (Math.abs(v) < 0.005 ? '0.00' : v.toFixed(2));
      set('rawX', f3(s.xRaw), Math.abs(s.xRaw) > 1.001 ? 'warn' : '');
      set('rawY', f3(s.yRaw), Math.abs(s.yRaw) > 1.001 ? 'warn' : '');
      set('normX', f3(s.normX));
      set('normY', f3(s.normY));
      set('out', `(${f3(s.outX)}, ${f3(s.outY)}) m=${f3(s.magnitude)}`, 'ok');
      set('sector', `${TS.math.SECTOR_LABEL[s.sector] || s.sector} ${s.angleDeg}° / dz=${s.deadzone.toFixed(2)}`);
    }

    _draw(s, options) {
      if (!this.surface) this._setup();
      const { ctx, w, h } = this.surface;
      const cx = w / 2;
      const cy = h / 2;
      const S = Math.min(w, h) / 2 * 0.84; // 归一值 1 对应的像素
      ctx.clearRect(0, 0, w, h);
      ctx.fillStyle = '#0a1120';
      ctx.fillRect(0, 0, w, h);

      // 网格
      ctx.strokeStyle = 'rgba(148,163,184,0.10)';
      ctx.lineWidth = 1;
      for (const f of [-0.5, 0.5]) {
        ctx.beginPath(); ctx.moveTo(cx + f * S, cy - S); ctx.lineTo(cx + f * S, cy + S); ctx.stroke();
        ctx.beginPath(); ctx.moveTo(cx - S, cy + f * S); ctx.lineTo(cx + S, cy + f * S); ctx.stroke();
      }
      // 坐标轴
      ctx.strokeStyle = 'rgba(148,163,184,0.28)';
      ctx.beginPath(); ctx.moveTo(cx - S * 1.12, cy); ctx.lineTo(cx + S * 1.12, cy); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(cx, cy - S * 1.12); ctx.lineTo(cx, cy + S * 1.12); ctx.stroke();
      // 单位圆（归一化满量程）
      ctx.strokeStyle = 'rgba(56,189,248,0.4)';
      ctx.setLineDash([5, 5]);
      ctx.beginPath(); ctx.arc(cx, cy, S, 0, Math.PI * 2); ctx.stroke();
      // 径向死区圆
      const dz = options.deadzone || 0.18;
      ctx.strokeStyle = 'rgba(251,191,36,0.55)';
      ctx.beginPath(); ctx.arc(cx, cy, dz * S, 0, Math.PI * 2); ctx.stroke();
      ctx.setLineDash([]);
      // 方向标注
      ctx.fillStyle = 'rgba(148,163,184,0.75)';
      ctx.font = '11px system-ui';
      ctx.textAlign = 'center';
      ctx.fillText('上', cx, cy - S - 6);
      ctx.fillText('下', cx, cy + S + 16);
      ctx.fillText('左', cx - S - 12, cy + 4);
      ctx.fillText('右', cx + S + 12, cy + 4);

      if (!s) {
        this._dot(ctx, cx, cy, 7, '#475569');
        return;
      }

      // 原始点（游戏pad Y 向下为正，直接按画布坐标）
      const rx = cx + clamp(s.xRaw, -1.25, 1.25) * S;
      const ry = cy + clamp(s.yRaw, -1.25, 1.25) * S;
      ctx.strokeStyle = 'rgba(251,191,36,0.5)';
      ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(rx, ry); ctx.stroke();
      this._dot(ctx, rx, ry, 6, '#fbbf24', '原始');

      // 校准归一後点
      const nx = cx + s.normX * S;
      const ny = cy + s.normY * S;
      ctx.strokeStyle = 'rgba(34,211,238,0.45)';
      ctx.beginPath(); ctx.moveTo(rx, ry); ctx.lineTo(nx, ny); ctx.stroke();
      this._dot(ctx, nx, ny, 6, '#22d3ee', '校准');

      // 最终输出点（屏幕坐标 Y 向上）
      const ox = cx + s.outX * S;
      const oy = cy - s.outY * S;
      ctx.strokeStyle = 'rgba(74,222,128,0.7)';
      ctx.lineWidth = 2;
      ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(ox, oy); ctx.stroke();
      ctx.lineWidth = 1;
      this._dot(ctx, ox, oy, 8, '#4ade80', '最终');
      ctx.fillStyle = '#4ade80';
      ctx.font = 'bold 11px monospace';
      ctx.textAlign = 'left';
      ctx.fillText(`m=${s.magnitude.toFixed(2)}`, ox + 10, oy - 8);
    }

    _dot(ctx, x, y, r, color, label) {
      ctx.beginPath(); ctx.arc(x, y, r, 0, Math.PI * 2);
      ctx.fillStyle = color; ctx.fill();
      ctx.lineWidth = 2; ctx.strokeStyle = 'rgba(255,255,255,0.85)'; ctx.stroke();
      if (label) {
        ctx.fillStyle = color;
        ctx.font = '10px system-ui';
        ctx.textAlign = 'center';
        ctx.fillText(label, x, y - r - 5);
      }
    }
  }

  /* ---------------- 设备列表 ---------------- */
  class DeviceList {
    constructor(container, handlers) {
      this.container = container;
      this.handlers = handlers || {};
      this.cards = new Map(); // sessionId -> refs
      this.empty = el('div', { class: 'pad-empty' }, [
        el('div', { style: { fontSize: '1.5rem', marginBottom: '6px' } }, '🎮'),
        el('div', null, '尚未发现手柄。连接真实 Gamepad 并按一下按键，或使用右侧离线虚拟面板 / “模拟接入手柄”。')
      ]);
    }

    sync(station) {
      const sessions = station.devices.list();
      if (sessions.length === 0) {
        this.container.innerHTML = '';
        this.container.appendChild(this.empty);
        this.cards.clear();
        return;
      }
      if (this.empty.parentElement) this.empty.remove();
      const liveIds = new Set(sessions.map((s) => s.sessionId));
      for (const [id, refs] of Array.from(this.cards.entries())) {
        if (!liveIds.has(id)) { refs.card.remove(); this.cards.delete(id); }
      }
      for (const s of sessions) {
        if (!this.cards.has(s.sessionId)) this._buildCard(s);
      }
    }

    _buildCard(session) {
      const card = el('div', { class: 'pad-card', dataset: { sessionId: session.sessionId } });
      const icon = el('div', { class: 'pad-icon', html: '<svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="2" y="7" width="20" height="11" rx="5.5"/><circle cx="8" cy="12.5" r="1.6" fill="currentColor"/><circle cx="15.5" cy="11" r="1.3" fill="currentColor"/><circle cx="18" cy="13.5" r="1.3" fill="currentColor"/></svg>' });
      const title = el('div', { class: 'pad-title', title: session.fingerprint }, session.label + ' · ' + session.fingerprint);
      const meta = el('div', { class: 'pad-meta' }, `槽位 ${session.slot + 1} / 代次 g${session.generation} / ${session.mapping}`);
      const select = el('select', { 'aria-label': '分配训练台' }, [
        el('option', { value: '' }, '未分配站台'),
        el('option', { value: 'p1' }, '玩家一 · 方向台'),
        el('option', { value: 'p2' }, '玩家二 · 动作灯')
      ]);
      select.value = session.station || '';
      select.addEventListener('change', () => this.handlers.onAssign && this.handlers.onAssign(session.sessionId, select.value || null));
      const disconnectBtn = el('button', { class: 'mini-btn', onclick: () => this.handlers.onDisconnect && this.handlers.onDisconnect(session.sessionId) }, '断开');
      const head = el('div', { class: 'pad-card-head' }, [
        icon,
        el('div', { style: { minWidth: '0', flex: '1' } }, [title, meta]),
        el('label', { class: 'pad-assign' }, ['站台 ', select]),
        disconnectBtn
      ]);

      const axesWrap = el('div', { class: 'pad-axes' });
      const axisRefs = [];
      for (let i = 0; i < Math.max(4, session.axes.length); i++) {
        const fill = el('div', { class: 'axis-fill' });
        const track = el('div', { class: 'axis-track' }, [fill]);
        const val = el('span', { class: 'axis-val' }, '0.00');
        axesWrap.appendChild(el('div', { class: 'axis-bar' }, [el('span', null, 'A' + i), track, val]));
        axisRefs.push({ fill, val });
      }

      const btnWrap = el('div', { class: 'pad-buttons' });
      const btnRefs = [];
      const count = Math.max(17, session.buttons.length);
      for (let i = 0; i < count; i++) {
        const isSim = session.kind === 'simulated' || session.kind === 'scripted';
        const b = isSim
          ? el('button', { class: 'pbtn', title: `按钮 ${i}（点击按住/松开）`, dataset: { btn: String(i) } }, String(i))
          : el('span', { class: 'pbtn', title: `按钮 ${i}`, dataset: { btn: String(i) } }, String(i));
        if (isSim) {
          const set = (pressed) => {
            const buttons = session.buttons.map((bb, idx) => idx === i ? { pressed, value: pressed ? 1 : 0 } : { pressed: bb.pressed, value: bb.value });
            this.handlers.onSimButton && this.handlers.onSimButton(session.sessionId, i, pressed, buttons);
          };
          b.addEventListener('pointerdown', (e) => { e.preventDefault(); set(true); });
          b.addEventListener('pointerup', () => set(false));
          b.addEventListener('pointerleave', () => set(false));
          b.addEventListener('pointercancel', () => set(false));
        }
        btnWrap.appendChild(b);
        btnRefs.push(b);
      }

      card.appendChild(head);
      card.appendChild(axesWrap);
      card.appendChild(btnWrap);
      this.container.appendChild(card);
      this.cards.set(session.sessionId, { card, axisRefs, btnRefs, select });
    }

    update(station) {
      this.sync(station);
      for (const session of station.devices.list()) {
        const refs = this.cards.get(session.sessionId);
        if (!refs) continue;
        refs.select.value = session.station || '';
        refs.axisRefs.forEach((r, i) => {
          const v = session.axes[i] == null ? 0 : session.axes[i];
          const pct = clamp(v, -1, 1) * 50;
          r.fill.style.left = (v >= 0 ? 50 : 50 + pct) + '%';
          r.fill.style.width = Math.abs(pct) + '%';
          r.val.textContent = (v >= 0 ? '+' : '') + v.toFixed(2);
        });
        refs.btnRefs.forEach((b, i) => {
          const btn = session.buttons[i];
          b.classList.toggle('held', !!(btn && btn.pressed));
        });
      }
    }
  }

  TS.StageViews = { LampPanel, DirectionView, DeviceList };
})();
