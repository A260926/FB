/*!
 * 设备会话管理：Gamepad 槽位 + 连接代次（generation）隔离。
 * 同一 slot（Gamepad index）断开后被新手柄复用时，generation 递增、
 * namespace 从 pad1 变为 pad1#g2，所有来源 ID 不同，旧会话的持有与绑定
 * 由 Station 在 disconnect 事件中按前缀清理，新手柄绝不继承旧绑定会话。
 * 不依赖 DOM/navigator：真实 Gamepad 适配层与脚本材料都通过 connect/updateState 驱动。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory(require('./sources.js'), require('./math.js'));
  } else {
    root.TS = root.TS || {};
    root.TS.DeviceManager = factory(root.TS.Sources, root.TS.math);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (Sources, math) {
  'use strict';

  function normalizeButtons(buttons) {
    const out = [];
    const list = Array.isArray(buttons) ? buttons : [];
    for (let i = 0; i < list.length; i++) {
      const b = list[i] || {};
      const value = math.clamp(Number(typeof b === 'number' ? b : (b.value == null ? (b.pressed ? 1 : 0) : b.value)) || 0, 0, 1);
      out.push({ pressed: typeof b === 'object' ? !!b.pressed || value > 0.5 : value > 0.5, value });
    }
    // 标准手柄至少暴露 17 个按钮槽位，便于按标准索引访问
    while (out.length < 17) out.push({ pressed: false, value: 0 });
    return out;
  }

  function normalizeAxes(axes) {
    // 注意：原始轴值不做 [-1,1] 钳制——偏心摇杆材料可能报告 1.02/-0.92 这类
    // 非对称/超量程原始值，范围归一化是校准阶段（math.normalizeAxis）的职责。
    const list = Array.isArray(axes) ? axes : [];
    return list.map((v) => (Number.isFinite(Number(v)) ? Number(v) : 0));
  }

  class DeviceManager {
    constructor(options) {
      options = options || {};
      this._now = typeof options.now === 'function' ? options.now : () => Date.now();
      /** sessionId -> session */
      this.sessions = new Map();
      /** slot -> sessionId（当前占用槽位的会话） */
      this.slotSession = new Map();
      /** slot -> 已连接代次计数 */
      this.generationBySlot = new Map();
      this._seq = 0;
      this._listeners = new Set();
    }

    onEvent(fn) {
      this._listeners.add(fn);
      return () => this._listeners.delete(fn);
    }

    emit(event) {
      for (const fn of Array.from(this._listeners)) {
        try { fn(event); } catch (_) { /* ignore */ }
      }
    }

    /**
     * 接入一个设备。desc:
     * { slot=0, id='Unknown Gamepad', mapping='standard', axes=[...], buttons=[...],
     *   station=null|'p1'|'p2', kind='gamepad'|'virtual'|'scripted', gp=null, label }
     * 若该槽位已有存活会话，先按 slot-replaced 断开旧代次（正常 Gamepad API 不会如此）。
     */
    connect(desc) {
      desc = desc || {};
      const slot = math.clamp(Math.trunc(Number(desc.slot) || 0), 0, 31);
      const generation = (this.generationBySlot.get(slot) || 0) + 1;
      const occupiedId = this.slotSession.get(slot);
      if (occupiedId && this.sessions.has(occupiedId)) {
        this._disconnect(occupiedId, 'slot-replaced');
      }
      this._seq += 1;
      const sessionId = 'sess-' + this._seq;
      const namespace = Sources.padNamespace({ slot, generation });
      const session = {
        sessionId,
        slot,
        generation,
        namespace,
        label: desc.label || ('手柄 ' + (slot + 1)),
        fingerprint: desc.id || ('slot-' + slot),
        mapping: desc.mapping || 'standard',
        kind: desc.kind || 'gamepad',
        station: desc.station || null,
        axes: normalizeAxes(desc.axes),
        buttons: normalizeButtons(desc.buttons),
        connectedAt: this._now(),
        gp: desc.gp || null,
        extra: desc.extra || null
      };
      this.sessions.set(sessionId, session);
      this.slotSession.set(slot, sessionId);
      this.generationBySlot.set(slot, generation);
      this.emit({ type: 'connect', session });
      return session;
    }

    /** 更新会话的原始轴/按钮状态（真实轮询或脚本材料驱动）。 */
    updateState(sessionId, state) {
      const session = this.sessions.get(sessionId);
      if (!session) return false;
      state = state || {};
      if (Array.isArray(state.axes)) session.axes = normalizeAxes(state.axes);
      if (Array.isArray(state.buttons)) session.buttons = normalizeButtons(state.buttons);
      if (state.station) session.station = state.station;
      return true;
    }

    /** 便捷：按槽位更新。 */
    updateSlot(slot, state) {
      const id = this.slotSession.get(Number(slot));
      return id ? this.updateState(id, state) : false;
    }

    disconnectSlot(slot, reason) {
      const id = this.slotSession.get(Number(slot));
      return id ? this._disconnect(id, reason || 'gamepad-disconnected') : null;
    }

    disconnectSession(sessionId, reason) {
      return this._disconnect(sessionId, reason || 'disconnect');
    }

    _disconnect(sessionId, reason) {
      const session = this.sessions.get(sessionId);
      if (!session) return null;
      this.sessions.delete(sessionId);
      if (this.slotSession.get(session.slot) === sessionId) {
        this.slotSession.delete(session.slot);
      }
      this.emit({ type: 'disconnect', session, reason: reason || 'disconnect' });
      return session;
    }

    get(sessionId) { return this.sessions.get(sessionId) || null; }
    getBySlot(slot) {
      const id = this.slotSession.get(Number(slot));
      return id ? this.sessions.get(id) || null : null;
    }
    list() { return Array.from(this.sessions.values()); }
    size() { return this.sessions.size; }

    clear() {
      const all = this.list();
      this.sessions.clear();
      this.slotSession.clear();
      for (const s of all) this.emit({ type: 'disconnect', session: s, reason: 'clear' });
    }

    /**
     * 把会话转成输入管线的快照（纯数据）。
     * calibration: { [fingerprint]: { axes: { [axisIndex]: {min,center,max} } } }
     * 每对轴组成一根摇杆：(0,1)=左摇杆，(2,3)=右摇杆，以此类推。
     */
    static toSnapshot(session, calibration) {
      const calByAxis = (calibration && calibration[session.fingerprint] && calibration[session.fingerprint].axes) || {};
      const sticks = [];
      const pairCount = Math.floor(session.axes.length / 2);
      for (let stick = 0; stick < pairCount; stick++) {
        const xAxis = stick * 2;
        const yAxis = stick * 2 + 1;
        sticks.push({
          stick,
          xAxis,
          yAxis,
          xRaw: session.axes[xAxis] == null ? 0 : session.axes[xAxis],
          yRaw: session.axes[yAxis] == null ? 0 : session.axes[yAxis],
          calibX: calByAxis[xAxis] || null,
          calibY: calByAxis[yAxis] || null
        });
      }
      return {
        id: session.sessionId,
        namespace: session.namespace,
        kind: session.kind,
        label: session.label,
        fingerprint: session.fingerprint,
        station: session.station,
        slot: session.slot,
        generation: session.generation,
        sticks,
        buttons: session.buttons.map((b, index) => ({ index, pressed: b.pressed, value: b.value }))
      };
    }
  }

  return { DeviceManager, normalizeButtons, normalizeAxes };
});
