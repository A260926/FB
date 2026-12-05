/*!
 * 校准向导：引导教员/学员按“中心 → 左 → 右 → 上 → 下”逐轴记录原始区间，
 * 生成 {min,center,max} 校准表并写入 Station.calibration（按设备指纹+轴索引）。
 * 向导读取当前视图 Station（实时站或材料隔离站）的最新帧做实时读数与绘图。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});
  const { $, el, setupCanvas, clamp, toast } = TS.Dom;
  const math = TS.math;
  const Scenarios = TS.Scenarios;

  const STEPS = [
    { key: 'intro', title: '说明', hint: '校准先于死区：每根轴用自己的实测区间归一化，偏心摇杆（中心漂移、左右行程不等）也能把两端推满映射到 ±1。请选择要校准的设备，然后开始。' },
    { key: 'center', title: '居中', capture: 'center', label: '记录静止中心', hint: '松开摇杆，让它自然回中，然后点击“记录当前值”捕获 X/Y 中心。' },
    { key: 'left', title: '左极限', capture: 'minX', label: '记录最左值', hint: '把摇杆平稳推到最左并保持，点击记录 X 轴最小值（通常为负）。' },
    { key: 'right', title: '右极限', capture: 'maxX', label: '记录最右值', hint: '把摇杆推到最右并保持，点击记录 X 轴最大值。' },
    { key: 'up', title: '上极限', capture: 'minY', label: '记录最上值', hint: '把摇杆推到最上并保持；Gamepad 的 Y 轴向下为正，所以上极限是 Y 最小值。' },
    { key: 'down', title: '下极限', capture: 'maxY', label: '记录最下值', hint: '把摇杆推到最下并保持，点击记录 Y 轴最大值。' },
    { key: 'done', title: '完成', hint: '区间已记录。点击“完成并应用”，之后输入图将使用本次校准；可随时重新打开向导修改。' }
  ];

  class CalibrationWizard {
    constructor() {
      this.modal = $('#wizardModal');
      this.stepsEl = $('#wizardSteps');
      this.deviceSelect = $('#wizardDevice');
      this.readout = $('#wizardReadout');
      this.hintEl = $('#wizHint');
      this.canvas = $('#wizardCanvas');
      this.surface = setupCanvas(this.canvas, 300);
      this.step = 0;
      this.cal = { x: { min: null, center: null, max: null }, y: { min: null, center: null, max: null } };
      this.station = null;
      this.frame = null;
      this._optionSig = '';
      this._buildStepIndicator();
      this._buildReadout();
      this._bind();
    }

    _buildStepIndicator() {
      this.stepsEl.innerHTML = '';
      this.stepEls = STEPS.map((s, i) => {
        const li = el('li', { class: 'wiz-step' }, [el('span', { class: 'ws-num' }, String(i + 1)), el('span', null, s.title)]);
        this.stepsEl.appendChild(li);
        return li;
      });
    }

    _buildReadout() {
      this.readout.innerHTML = '';
      this.ro = {};
      for (const [k, label] of [['rawX', '当前原始 X'], ['rawY', '当前原始 Y'], ['calX', 'X 区间'], ['calY', 'Y 区间'], ['norm', '当前归一']]) {
        const v = el('span', { class: 'v' }, '—');
        this.readout.appendChild(el('div', { class: 'readout-item' }, [el('span', { class: 'k' }, label), v]));
        this.ro[k] = v;
      }
    }

    _bind() {
      $('#closeWizardBtn').addEventListener('click', () => this.close());
      this.modal.addEventListener('click', (e) => { if (e.target === this.modal) this.close(); });
      $('#wizPrevBtn').addEventListener('click', () => this.go(this.step - 1));
      $('#wizCaptureBtn').addEventListener('click', () => this._mainAction());
      $('#wizFinishBtn').addEventListener('click', () => this.finish());
      $('#wizMaterialBtn').addEventListener('click', () => this.loadMaterial());
      this.deviceSelect.addEventListener('change', () => { this._targetFromSelect(); });
      document.addEventListener('keydown', (e) => {
        if (this.modal.classList.contains('hidden')) return;
        if (e.key === 'Escape') { e.stopPropagation(); this.close(); }
      });
      window.addEventListener('resize', () => { this.surface = setupCanvas(this.canvas, 300); this.draw(); });
    }

    open(station) {
      this.station = station;
      this.step = 0;
      this.cal = { x: { min: null, center: null, max: null }, y: { min: null, center: null, max: null } };
      this.modal.classList.remove('hidden');
      this._rebuildDevices(true);
      this._renderStep();
      this.draw();
    }

    close() { this.modal.classList.add('hidden'); }

    isOpen() { return !this.modal.classList.contains('hidden'); }

    /** app 主循环每帧调用。 */
    update(station, frame) {
      if (!this.isOpen()) return;
      this.station = station;
      this.frame = frame;
      this._rebuildDevices(false);
      this._renderLive();
      this.draw();
    }

    _rebuildDevices(force) {
      if (!this.station) return;
      const sessions = this.station.devices.list();
      const sig = sessions.map((s) => s.sessionId + ':' + s.fingerprint + ':' + s.station).join('|') + '|virtual';
      if (!force && sig === this._optionSig) { this._targetFromSelect(); return; }
      this._optionSig = sig;
      const prev = this.deviceSelect.value;
      this.deviceSelect.innerHTML = '';
      for (const s of sessions) {
        const stick = s.station === 'p1' ? (this.station.options.directionStick || 0) : 0;
        const opt = el('option', { value: 'device:' + s.sessionId }, `${s.label}｜${s.fingerprint}｜轴${stick * 2}/${stick * 2 + 1}${s.station ? '（' + (s.station === 'p1' ? '方向台' : '动作灯台') + '）' : ''}`);
        this.deviceSelect.appendChild(opt);
      }
      this.deviceSelect.appendChild(el('option', { value: 'virtual' }, '离线虚拟面板摇杆（axes 0/1）'));
      this.deviceSelect.appendChild(el('option', { value: 'fp:' + Scenarios.ECC_FP }, '偏心材料参考校准（' + Scenarios.ECC_FP + '）'));
      if (prev && Array.from(this.deviceSelect.options).some((o) => o.value === prev)) this.deviceSelect.value = prev;
      else {
        const p1 = sessions.find((s) => s.station === 'p1') || sessions[0];
        this.deviceSelect.value = p1 ? 'device:' + p1.sessionId : 'virtual';
      }
      this._targetFromSelect();
    }

    _targetFromSelect() {
      const v = this.deviceSelect.value || 'virtual';
      if (v.startsWith('device:')) {
        const id = v.slice(7);
        const session = this.station.devices.get(id);
        if (session) {
          const stick = session.station === 'p1' ? (this.station.options.directionStick || 0) : 0;
          this.target = { type: 'device', sessionId: id, fingerprint: session.fingerprint, stick, xAxis: stick * 2, yAxis: stick * 2 + 1 };
          return;
        }
      }
      if (v === 'virtual') this.target = { type: 'virtual', fingerprint: 'virtual-panel', stick: 0, xAxis: 0, yAxis: 1 };
      else if (v.startsWith('fp:')) this.target = { type: 'fp', fingerprint: v.slice(3), stick: 0, xAxis: 0, yAxis: 1 };
      else this.target = { type: 'virtual', fingerprint: 'virtual-panel', stick: 0, xAxis: 0, yAxis: 1 };
    }

    /** 从最新帧找到目标摇杆的处理结果与原始值。 */
    _currentStick() {
      if (!this.frame || !this.frame.sticks) return null;
      if (this.target && this.target.type === 'device') {
        const session = this.station.devices.get(this.target.sessionId);
        if (!session) return null;
        // 快照前缀含 session namespace；优先按 stickIndex 匹配
        return this.frame.sticks.find((s) => s.stickIndex === this.target.stick &&
          (s.snapshotId === session.sessionId)) ||
          this.frame.sticks.find((s) => s.stickIndex === this.target.stick) || null;
      }
      if (this.target && this.target.type === 'virtual') {
        return this.frame.sticks.find((s) => String(s.prefix).includes('virtual:p1-stick0')) || this.frame.sticks[0] || null;
      }
      return this.frame.sticks[0] || null;
    }

    _renderStep() {
      this.stepEls.forEach((li, i) => {
        li.classList.toggle('active', i === this.step);
        li.classList.toggle('done', i < this.step);
      });
      const st = STEPS[this.step];
      this.hintEl.textContent = st.hint;
      const captureBtn = $('#wizCaptureBtn');
      if (st.key === 'intro') { captureBtn.textContent = '开始校准 →'; captureBtn.disabled = false; }
      else if (st.key === 'done') { captureBtn.textContent = '记录完成 ✓'; captureBtn.disabled = true; }
      else { captureBtn.textContent = st.label; captureBtn.disabled = false; }
      $('#wizPrevBtn').disabled = this.step === 0;
    }

    go(i) {
      this.step = clamp(i, 0, STEPS.length - 1);
      this._renderStep();
    }

    _mainAction() {
      const st = STEPS[this.step];
      if (st.key === 'intro') { this.go(1); return; }
      if (st.capture) this._capture(st.capture);
      if (this.step < STEPS.length - 1) this.go(this.step + 1);
    }

    _capture(field) {
      const s = this._currentStick();
      if (!s) { toast('还没有读到摇杆数据，请确认设备已连接/虚拟面板有输入', 'err'); return; }
      if (field === 'center') {
        this.cal.x.center = math.roundTo(s.xRaw, 4);
        this.cal.y.center = math.roundTo(s.yRaw, 4);
        toast(`已记录中心：X=${this.cal.x.center} Y=${this.cal.y.center}`, 'ok');
      } else if (field === 'minX') { this.cal.x.min = math.roundTo(s.xRaw, 4); toast(`X 最小值 ${this.cal.x.min}`, 'ok'); }
      else if (field === 'maxX') { this.cal.x.max = math.roundTo(s.xRaw, 4); toast(`X 最大值 ${this.cal.x.max}`, 'ok'); }
      else if (field === 'minY') { this.cal.y.min = math.roundTo(s.yRaw, 4); toast(`Y 最小值 ${this.cal.y.min}`, 'ok'); }
      else if (field === 'maxY') { this.cal.y.max = math.roundTo(s.yRaw, 4); toast(`Y 最大值 ${this.cal.y.max}`, 'ok'); }
      this._renderLive();
      this.draw();
    }

    loadMaterial() {
      this.cal = {
        x: { min: Scenarios.ECC_CAL_X.min, center: Scenarios.ECC_CAL_X.center, max: Scenarios.ECC_CAL_X.max },
        y: { min: Scenarios.ECC_CAL_Y.min, center: Scenarios.ECC_CAL_Y.center, max: Scenarios.ECC_CAL_Y.max }
      };
      const idx = Array.from(this.deviceSelect.options).findIndex((o) => o.value === 'fp:' + Scenarios.ECC_FP);
      if (idx >= 0) this.deviceSelect.selectedIndex = idx;
      this._targetFromSelect();
      this.step = 6;
      this._renderStep();
      this._renderLive();
      this.draw();
      toast('已载入偏心材料校准区间，可直接“完成并应用”，或按步骤重新采样', 'ok');
      if (this.onLoadEccentric) this.onLoadEccentric();
    }

    _finalizeAxis(c) {
      const out = {
        min: c.min == null ? NaN : c.min,
        center: c.center == null ? 0 : c.center,
        max: c.max == null ? NaN : c.max
      };
      if (!Number.isFinite(out.min)) out.min = out.center - 1;
      if (!Number.isFinite(out.max)) out.max = out.center + 1;
      if (out.min >= out.center) out.min = out.center - Math.max(0.5, out.max - out.center);
      if (out.max <= out.center) out.max = out.center + Math.max(0.5, out.center - out.min);
      return { min: math.roundTo(out.min, 5), center: math.roundTo(out.center, 5), max: math.roundTo(out.max, 5) };
    }

    finish() {
      if (!this.target) this._targetFromSelect();
      const calX = this._finalizeAxis(this.cal.x);
      const calY = this._finalizeAxis(this.cal.y);
      this.station.setAxisCalibration(this.target.fingerprint, this.target.xAxis, calX);
      this.station.setAxisCalibration(this.target.fingerprint, this.target.yAxis, calY);
      toast(`校准已应用到「${this.target.fingerprint}」轴 ${this.target.xAxis}/${this.target.yAxis}`, 'ok');
      if (this.onApplied) this.onApplied(this.station);
      this.close();
    }

    _renderLive() {
      const s = this._currentStick();
      if (s) {
        this.ro.rawX.textContent = s.xRaw.toFixed(3);
        this.ro.rawY.textContent = s.yRaw.toFixed(3);
        const nx = math.normalizeAxis(s.xRaw, this._effectiveCal('x'));
        const ny = math.normalizeAxis(s.yRaw, this._effectiveCal('y'));
        this.ro.norm.textContent = `(${nx.toFixed(2)}, ${ny.toFixed(2)})`;
      }
      this.ro.calX.textContent = this._fmtCal(this.cal.x);
      this.ro.calY.textContent = this._fmtCal(this.cal.y);
    }

    _effectiveCal(axis) {
      const c = this.cal[axis];
      if (c.min == null || c.center == null || c.max == null) return null;
      return { min: c.min, center: c.center, max: c.max };
    }

    _fmtCal(c) {
      const f = (v) => (v == null ? '—' : Number(v).toFixed(2));
      return `[${f(c.min)}, ${f(c.center)}, ${f(c.max)}]`;
    }

    draw() {
      if (!this.canvas) return;
      const { ctx, w, h } = this.surface;
      const cx = w / 2;
      const cy = h / 2;
      const S = Math.min(w, h) / 2 * 0.78;
      ctx.clearRect(0, 0, w, h);
      ctx.fillStyle = '#0a1120';
      ctx.fillRect(0, 0, w, h);
      // 坐标轴
      ctx.strokeStyle = 'rgba(148,163,184,.25)';
      ctx.beginPath(); ctx.moveTo(cx - S * 1.25, cy); ctx.lineTo(cx + S * 1.25, cy); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(cx, cy - S * 1.25); ctx.lineTo(cx, cy + S * 1.25); ctx.stroke();

      // 校准区间条（X 水平、Y 垂直）
      const cxCal = this._effectiveCal('x');
      if (cxCal) this._rangeBar(ctx, cxCal.min, cxCal.center, cxCal.max, 'x', cx, cy, S);
      const cyCal = this._effectiveCal('y');
      if (cyCal) this._rangeBar(ctx, cyCal.min, cyCal.center, cyCal.max, 'y', cx, cy, S);

      // 单位圆
      ctx.strokeStyle = 'rgba(56,189,248,.25)';
      ctx.setLineDash([4, 4]);
      ctx.beginPath(); ctx.arc(cx, cy, S, 0, Math.PI * 2); ctx.stroke();
      ctx.setLineDash([]);

      const s = this._currentStick();
      if (s) {
        const rx = cx + clamp(s.xRaw, -1.3, 1.3) * S;
        const ry = cy + clamp(s.yRaw, -1.3, 1.3) * S;
        ctx.fillStyle = '#fbbf24';
        ctx.beginPath(); ctx.arc(rx, ry, 6, 0, Math.PI * 2); ctx.fill();
        ctx.strokeStyle = '#fff'; ctx.lineWidth = 1.5; ctx.stroke();
        const nx = math.normalizeAxis(s.xRaw, cxCal);
        const ny = math.normalizeAxis(s.yRaw, cyCal);
        ctx.fillStyle = '#22d3ee';
        ctx.beginPath(); ctx.arc(cx + nx * S, cy + ny * S, 6, 0, Math.PI * 2); ctx.fill();
        ctx.strokeStyle = '#fff'; ctx.stroke();
      } else {
        ctx.fillStyle = '#475569';
        ctx.beginPath(); ctx.arc(cx, cy, 6, 0, Math.PI * 2); ctx.fill();
      }
      ctx.fillStyle = 'rgba(148,163,184,.8)';
      ctx.font = '10px system-ui';
      ctx.textAlign = 'center';
      ctx.fillText('琥珀=原始  青色=校准归一', w / 2, h - 10);
    }

    _rangeBar(ctx, min, center, max, axis, cx, cy, S) {
      const toPx = (v) => (axis === 'x' ? cx + v * S : cy + v * S);
      ctx.strokeStyle = 'rgba(52,211,153,.7)';
      ctx.lineWidth = 4;
      ctx.lineCap = 'round';
      ctx.beginPath();
      if (axis === 'x') { ctx.moveTo(toPx(min), cy); ctx.lineTo(toPx(max), cy); }
      else { ctx.moveTo(cx, toPx(min)); ctx.lineTo(cx, toPx(max)); }
      ctx.stroke();
      ctx.lineWidth = 1;
      for (const [v, color, label] of [[min, '#f87171', 'min'], [center, '#fbbf24', 'c'], [max, '#34d399', 'max']]) {
        const p = toPx(v);
        ctx.fillStyle = color;
        if (axis === 'x') { ctx.fillRect(p - 1.5, cy - 7, 3, 14); ctx.fillText(label, p, cy - 10); }
        else { ctx.fillRect(cx - 7, p - 1.5, 14, 3); }
      }
      ctx.lineCap = 'butt';
    }
  }

  TS.CalibrationWizard = { CalibrationWizard };
})();
