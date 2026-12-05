/*!
 * 输入图主管线：快照 -> 轴校准归一 -> 轴变换 -> 径向死区/方向分类
 *          -> 来源边沿 -> 绑定解析 -> 多来源持有对账 -> 最终动作状态。
 * 每一帧用“当前来源 held 集合”与上一帧做差量，得到 press/release 边沿；
 * 再把“当前按住的来源 -> 绑定的动作”作为期望集合交给 HoldRegistry 对账，
 * 因此丢事件、重绑换绑、设备代次切换都能在一帧内收敛到正确状态。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory(require('./math.js'));
  } else {
    root.TS = root.TS || {};
    root.TS.InputPipeline = factory(root.TS.math);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (math) {
  'use strict';

  const DEFAULT_OPTIONS = {
    deadzone: 0.18,        // 径向死区比例 0..0.6
    directionStick: 0,     // P1 使用哪根摇杆（0=左，1=右）——“交换左右摇杆轴”
    swapXY: false,         // 交换 X/Y 轴
    invertX: false,        // 反转左右轴
    invertY: false,        // 反转上下轴
    dirThreshold: 0.4      // 四方向触发阈值（处理后向量分量）
  };

  class InputPipeline {
    constructor(deps) {
      deps = deps || {};
      this.bindings = deps.bindings || null;
      this.holds = deps.holds || null;
      this.options = Object.assign({}, DEFAULT_OPTIONS, deps.options || {});
      /** sourceId -> { held:boolean, kind:string } */
      this.lastHeld = new Map();
      /** event -> Set<fn> */
      this._listeners = new Map();
      this.frameCount = 0;
    }

    on(event, fn) {
      let set = this._listeners.get(event);
      if (!set) { set = new Set(); this._listeners.set(event, set); }
      set.add(fn);
      return () => set.delete(fn);
    }

    emit(event, payload) {
      const set = this._listeners.get(event);
      if (!set) return;
      for (const fn of Array.from(set)) {
        try { fn(payload); } catch (_) { /* 监听器异常不影响管线 */ }
      }
    }

    setOptions(patch) {
      Object.assign(this.options, patch || {});
      return this.options;
    }

    resetEdgeState() {
      this.lastHeld.clear();
    }

    /**
     * 处理一帧快照。
     * @param {Array} snapshots 纯数据快照（见 DeviceManager.toSnapshot / 各 Feed）
     * @param {number} now 时间戳（毫秒，测试可传虚拟时钟）
     * @returns {object} frame
     */
    process(snapshots, now) {
      const t = typeof now === 'number' ? now : Date.now();
      const heldNow = new Map();
      const stickFrames = [];

      const mark = (sourceId, held, kind, detail) => {
        heldNow.set(sourceId, { held: !!held, kind: kind || 'source', detail: detail || null });
      };

      for (const snap of snapshots || []) {
        if (!snap) continue;

        // 1) 通用布尔来源（键盘、手动脚本、测试注入）
        for (const src of snap.sources || []) {
          if (!src || !src.sourceId) continue;
          mark(src.sourceId, src.held, src.kind || 'source', { snapshot: snap.id });
        }

        // 2) 按钮类来源（Gamepad 按钮 / 虚拟按钮 / 十字键）
        for (const btn of snap.buttons || []) {
          if (!btn) continue;
          const sourceId = btn.sourceId || (snap.namespace ? `${snap.namespace}:b${btn.index}` : `btn:${snap.id}:${btn.index}`);
          const held = btn.pressed != null ? !!btn.pressed : (Number(btn.value) || 0) > 0.5;
          mark(sourceId, held, 'button', { index: btn.index, value: btn.value == null ? (held ? 1 : 0) : btn.value, snapshot: snap.id });
        }

        // 3) 二维摇杆 -> 校准/变换/径向死区/方向 -> 四个派生方向来源
        for (const stick of snap.sticks || []) {
          if (!stick) continue;
          const result = math.processStick({
            xRaw: stick.xRaw,
            yRaw: stick.yRaw,
            calibX: stick.calibX,
            calibY: stick.calibY,
            deadzone: stick.deadzone != null ? stick.deadzone : this.options.deadzone,
            swapXY: stick.swapXY != null ? stick.swapXY : this.options.swapXY,
            invertX: stick.invertX != null ? stick.invertX : this.options.invertX,
            invertY: stick.invertY != null ? stick.invertY : this.options.invertY,
            dirThreshold: stick.dirThreshold != null ? stick.dirThreshold : this.options.dirThreshold
          });
          const prefix = stick.sourcePrefix ||
            (snap.namespace ? `${snap.namespace}:stick${stick.stick == null ? 0 : stick.stick}` : `stick:${snap.id}:${stick.stick == null ? 0 : stick.stick}`);
          result.prefix = prefix;
          result.snapshotId = snap.id;
          result.stickIndex = stick.stick == null ? 0 : stick.stick;
          stickFrames.push(result);
          mark(`${prefix}:dir:up`, result.up, 'stickDir', { vector: result });
          mark(`${prefix}:dir:down`, result.down, 'stickDir', { vector: result });
          mark(`${prefix}:dir:left`, result.left, 'stickDir', { vector: result });
          mark(`${prefix}:dir:right`, result.right, 'stickDir', { vector: result });
        }
      }

      // 4) 与上一帧做差，生成边沿（重绑捕获与事件日志使用）
      const edges = [];
      const pushEdge = (type, sourceId, cur) => {
        const edge = {
          type, sourceId, kind: cur.kind,
          snapshot: cur.detail && cur.detail.snapshot,
          t
        };
        edges.push(edge);
        this.emit('edge', edge);
      };
      for (const [sourceId, cur] of heldNow) {
        const prev = this.lastHeld.get(sourceId);
        const wasHeld = prev ? prev.held : false;
        if (cur.held && !wasHeld) pushEdge('press', sourceId, cur);
        else if (!cur.held && wasHeld) pushEdge('release', sourceId, cur);
      }
      for (const [sourceId, prev] of this.lastHeld) {
        if (!heldNow.has(sourceId) && prev.held) {
          pushEdge('release', sourceId, { kind: prev.kind, detail: null });
        }
      }
      this.lastHeld = heldNow;

      // 5) 解析绑定，构造本帧期望持有集合
      const desired = new Map();
      if (this.bindings && this.holds) {
        for (const [sourceId, cur] of heldNow) {
          if (!cur.held) continue;
          const actionIds = this.bindings.actionsForSource(sourceId);
          for (const actionId of actionIds) {
            let set = desired.get(actionId);
            if (!set) { set = new Set(); desired.set(actionId, set); }
            set.add(sourceId);
          }
        }
        this._reconcileDiff = this.holds.reconcile(desired);
      } else {
        this._reconcileDiff = null;
      }

      this.frameCount += 1;
      const active = this.holds ? this.holds.snapshot() : {};
      const frame = {
        t,
        frameCount: this.frameCount,
        sticks: stickFrames,
        edges,
        active,
        reconcile: this._reconcileDiff,
        heldSources: Array.from(heldNow.entries()).map(([sourceId, v]) => ({
          sourceId, held: v.held, kind: v.kind
        }))
      };
      this.emit('frame', frame);
      return frame;
    }
  }

  return { InputPipeline, DEFAULT_OPTIONS };
});
