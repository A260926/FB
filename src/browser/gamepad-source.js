/*!
 * 真实 Gamepad API 适配层：
 * 每帧把 navigator.getGamepads() 的原始轴/按钮同步进 DeviceManager；
 * 通过“Gamepad 对象引用是否变化”识别槽位复用（新对象 => 新连接代次），
 * API 中消失的槽位立即触发断开清理。不依赖任何第三方库。
 */
(function () {
  'use strict';
  const TS = window.TS || (window.TS = {});

  class GamepadFeed {
    constructor() {
      this.available = typeof navigator !== 'undefined' && !!navigator.getGamepads;
      this._onConnected = () => this.sync(this._station);
      this._onDisconnected = () => this.sync(this._station);
      this._onGesture = () => this.sync(this._station);
    }

    /** @param {import('../core/Station.js').Station} station */
    attach(station) {
      this._station = station;
      if (!this.available) return;
      window.addEventListener('gamepadconnected', this._onConnected);
      window.addEventListener('gamepaddisconnected', this._onDisconnected);
      // 部分浏览器要求用户手势后才暴露设备
      window.addEventListener('pointerdown', this._onGesture, { passive: true });
      window.addEventListener('keydown', this._onGesture, { passive: true });
    }

    sync(station) {
      if (!station || !this.available) return;
      const manager = station.devices;
      let pads = null;
      try { pads = navigator.getGamepads(); } catch (_) { return; }
      if (!pads) return;

      const liveRealSlots = new Set();
      for (let i = 0; i < pads.length; i++) {
        const gp = pads[i];
        if (!gp) continue;
        liveRealSlots.add(i);
        const axes = Array.from(gp.axes || []).map((v) => Number(v) || 0);
        const buttons = Array.from(gp.buttons || []).map((b) => ({
          pressed: !!(b && b.pressed),
          value: b && typeof b.value === 'number' ? b.value : (b && b.pressed ? 1 : 0)
        }));
        const existing = manager.getBySlot(i);
        if (!existing || existing.gp !== gp) {
          // 同一槽位出现新的 Gamepad 对象：按新连接代次建会话，旧会话由
          // DeviceManager/Station 的断开清理路径释放（若仍在表中则先替换）。
          manager.connect({
            slot: i,
            id: gp.id || ('Gamepad ' + (i + 1)),
            mapping: gp.mapping || 'standard',
            axes,
            buttons,
            kind: 'gamepad',
            gp,
            label: '手柄 ' + (i + 1)
          });
        } else {
          manager.updateState(existing.sessionId, { axes, buttons });
        }
      }

      // 真实设备已从 API 消失 -> 断开对应会话（模拟会话 gp 为空，不在此清理）
      for (const session of manager.list()) {
        if (session.kind === 'gamepad' && session.gp && !liveRealSlots.has(session.slot)) {
          manager.disconnectSlot(session.slot, 'gamepad-lost');
        }
      }
    }

    /** 无硬件时在槽位上接入一个可点击的模拟手柄（用于界面操作与重绑演练）。 */
    connectSimulated(manager, preferredSlot) {
      let slot = preferredSlot;
      if (slot == null) {
        slot = 0;
        while (manager.getBySlot(slot)) slot += 1;
      }
      const session = manager.connect({
        slot,
        id: '模拟手柄（虚拟槽位）',
        mapping: 'standard',
        axes: [0, 0, 0, 0],
        buttons: [],
        kind: 'simulated',
        label: '模拟手柄 ' + (slot + 1)
      });
      return session;
    }
  }

  TS.GamepadFeed = { GamepadFeed };
})();
