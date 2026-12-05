/*!
 * Station 门面：把 DeviceManager / BindingMap / HoldRegistry / RebindSession /
 * InputPipeline / Recorder / 校准表 / 外部 Feed 组合成一个可被 UI 与测试直接驱动的整体。
 * 浏览器实时页面与三份训练材料（独立隔离的 Station 实例）共用同一套编排逻辑。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory({
      Sources: require('./sources.js'),
      math: require('./math.js'),
      HoldRegistry: require('./HoldRegistry.js'),
      BindingMap: require('./BindingMap.js'),
      Actions: require('./Actions.js'),
      DeviceManager: require('./DeviceManager.js'),
      InputPipeline: require('./InputPipeline.js'),
      Recorder: require('./Recorder.js')
    });
  } else {
    root.TS = root.TS || {};
    root.TS.Station = factory(root.TS);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (TS) {
  'use strict';

  const { Sources, math, HoldRegistry, BindingMap, Actions, DeviceManager, InputPipeline, Recorder } = TS;

  /** 手动/脚本布尔来源 Feed：测试与材料用 sourceId 直接注入按住状态。 */
  class ManualFeed {
    constructor() {
      /** sourceId -> { held, kind } */
      this.entries = new Map();
    }
    set(sourceId, held, kind) {
      this.entries.set(sourceId, { held: !!held, kind: kind || 'source' });
      return this;
    }
    press(sourceId, kind) { return this.set(sourceId, true, kind); }
    release(sourceId, kind) { return this.set(sourceId, false, kind); }
    releaseAll() { for (const e of this.entries.values()) e.held = false; }
    snapshot() {
      return {
        id: 'manual',
        kind: 'scripted',
        label: '脚本注入来源',
        sources: Array.from(this.entries.entries()).map(([sourceId, v]) => ({
          sourceId, held: v.held, kind: v.kind
        }))
      };
    }
  }

  class Station {
    constructor(options) {
      options = options || {};
      this.sources = Sources;
      this.math = math;
      this.devices = new DeviceManager.DeviceManager({ now: options.now });
      this.bindings = new BindingMap.BindingMap();
      this.holds = new HoldRegistry.HoldRegistry({ now: options.now });
      this.rebind = new BindingMap.RebindSession({ now: options.now });
      this.pipeline = new InputPipeline.InputPipeline({
        bindings: this.bindings,
        holds: this.holds,
        options: options.options || {}
      });
      this.recorder = new Recorder.Recorder();
      this.manual = new ManualFeed();
      /** 额外快照提供器：{ id, snapshot(): Snapshot }，键盘/虚拟面板在浏览器层注册 */
      this.feeds = [{ id: 'manual', snapshot: () => this.manual.snapshot() }];
      /** 校准表：{ [fingerprint]: { axes: { [axisIndex]: {min,center,max} } } } */
      this.calibration = options.calibration || {};
      this.options = this.pipeline.options;
      this.frame = null;
      this.lastSnapshots = [];
      this._listeners = new Set();
      this._wire();
      this.installStaticDefaults();
    }

    onEvent(fn) { this._listeners.add(fn); return () => this._listeners.delete(fn); }
    emit(type, payload) {
      for (const fn of Array.from(this._listeners)) {
        try { fn(type, payload); } catch (_) { /* ignore */ }
      }
    }

    _wire() {
      // 管线边沿 -> 重绑捕获会话；捕获到按下沿后立即更换绑定（同一帧对账生效）
      this.pipeline.on('edge', (edge) => {
        const result = this.rebind.handleEdge(edge);
        if (result && result.status === 'captured') {
          this.applyCapturedRebind(result.sourceId);
        }
        this.emit('edge', edge);
      });
      this.pipeline.on('frame', (frame) => this.emit('frame', frame));

      // 设备连接：自动分配站台并安装该代次默认布局
      this.devices.onEvent((event) => {
        if (event.type === 'connect') this.onDeviceConnect(event.session);
        else if (event.type === 'disconnect') this.onDeviceDisconnect(event.session, event.reason);
      });
    }

    /** 键盘 + 虚拟面板的静态默认绑定（手柄绑定在连接时按代次安装）。 */
    installStaticDefaults() {
      this.bindings.resetWith(Actions.staticDefaultBindings());
      return this;
    }

    resetBindings() {
      this.bindings.resetWith(Actions.staticDefaultBindings());
      for (const session of this.devices.list()) this.applyPadLayout(session);
      this.emit('bindings-reset');
      return this;
    }

    onDeviceConnect(session) {
      if (!session.station) {
        const assigned = this.devices.list().filter((s) => s.sessionId !== session.sessionId && s.station);
        if (!assigned.some((s) => s.station === 'p1')) session.station = 'p1';
        else if (!assigned.some((s) => s.station === 'p2')) session.station = 'p2';
      }
      this.applyPadLayout(session);
      this.emit('device-connect', { session });
    }

    onDeviceDisconnect(session, reason) {
      // 关键：断开立即释放该代次拥有的全部动作，并移除该代次的具体绑定。
      // 来源 ID 带代次命名空间，槽位复用后的新会话是全新前缀，不会继承。
      const released = this.holds.releaseSourcePrefix(session.namespace);
      const unbound = this.bindings.unbindSourcePrefix(session.namespace);
      this.emit('device-disconnect', { session, reason, released, unbound });
    }

    /** 按当前站台与方向摇杆选择，为会话安装（覆盖同代次）默认手柄绑定。 */
    applyPadLayout(session) {
      this.bindings.unbindSourcePrefix(session.namespace);
      const layout = Actions.defaultPadBindings(session, this.options.directionStick || 0);
      for (const [actionId, sourceIds] of Object.entries(layout)) {
        for (const sourceId of sourceIds) this.bindings.bind(actionId, sourceId);
      }
      this.emit('pad-layout', { sessionId: session.sessionId, station: session.station, layout });
      return layout;
    }

    setSessionStation(sessionId, station) {
      const session = this.devices.get(sessionId);
      if (!session) return null;
      session.station = station || null;
      this.applyPadLayout(session);
      return session;
    }

    /** “交换左/右摇杆轴”：切换 P1 方向输入使用的物理摇杆并重建绑定。 */
    setDirectionStick(stickIndex) {
      this.options.directionStick = stickIndex === 1 ? 1 : 0;
      this.pipeline.setOptions({ directionStick: this.options.directionStick });
      for (const session of this.devices.list()) {
        if (session.station === 'p1') this.applyPadLayout(session);
      }
      this.emit('options', this.options);
      return this.options.directionStick;
    }

    setOptions(patch) {
      this.pipeline.setOptions(patch || {});
      if (patch && patch.directionStick != null) this.setDirectionStick(patch.directionStick);
      this.emit('options', this.options);
      return this.options;
    }

    /** 重绑捕获完成后的落地：同设备代次替换，其它来源保留（多来源同按）。 */
    applyCapturedRebind(sourceId) {
      const actionId = this.rebind.actionId;
      if (!actionId) return null;
      const parsed = Sources.parseSourceId(sourceId);
      let result;
      if (parsed.family === 'pad') {
        result = this.bindings.rebind(actionId, sourceId, { replacePrefix: parsed.namespace });
      } else {
        this.bindings.bind(actionId, sourceId);
        result = { actionId, newSourceId: sourceId, removed: [] };
      }
      this.emit('rebind-applied', { actionId, sourceId, result });
      return result;
    }

    beginRebind(actionId, opts) {
      const descriptor = this.rebind.begin(actionId, opts || {});
      this.emit('rebind-state', descriptor);
      return descriptor;
    }

    cancelRebind(reason) {
      const descriptor = this.rebind.cancel(reason || 'user-cancel');
      this.emit('rebind-state', descriptor);
      return descriptor;
    }

    setAxisCalibration(fingerprint, axisIndex, cal) {
      if (!this.calibration[fingerprint]) this.calibration[fingerprint] = { axes: {} };
      this.calibration[fingerprint].axes[axisIndex] = cal;
      this.emit('calibration', { fingerprint, axisIndex, cal });
      return this;
    }

    getAxisCalibration(fingerprint, axisIndex) {
      return this.calibration[fingerprint] && this.calibration[fingerprint].axes
        ? this.calibration[fingerprint].axes[axisIndex] || null
        : null;
    }

    calibrationToJSON() { return JSON.parse(JSON.stringify(this.calibration)); }
    loadCalibrationJSON(obj) { this.calibration = obj || {}; return this.calibration; }

    addFeed(feed) { this.feeds.push(feed); return feed; }

    /** 汇总所有来源快照：设备会话（带校准）+ 注册 Feed。 */
    collectSnapshots() {
      const snapshots = this.devices.list().map((s) => DeviceManager.DeviceManager.toSnapshot(s, this.calibration));
      for (const feed of this.feeds) {
        const snap = typeof feed.snapshot === 'function' ? feed.snapshot() : feed;
        if (snap) snapshots.push(snap);
      }
      return snapshots;
    }

    /** 实时主循环每帧调用。 */
    tick(now) {
      const t = typeof now === 'number' ? now : (typeof performance !== 'undefined' ? performance.now() : Date.now());
      this.lastSnapshots = this.collectSnapshots();
      this.frame = this.pipeline.process(this.lastSnapshots, t);
      return this.frame;
    }

    /** 直接处理给定快照（测试/回放）。 */
    process(snapshots, now) {
      this.lastSnapshots = Array.isArray(snapshots) ? snapshots : [];
      this.frame = this.pipeline.process(this.lastSnapshots, now);
      return this.frame;
    }

    /** 仅用手动来源推一帧（最小测试入口）。 */
    tickManual(now) {
      return this.process([this.manual.snapshot()], now || 0);
    }

    recordFrame(now) {
      return this.recorder.record(now == null ? (this.frame ? this.frame.t : 0) : now, this.lastSnapshots, this.frame);
    }

    /** 动作最终状态便捷查询。 */
    isActionHeld(actionId) { return this.holds.isHeld(actionId); }
    actionSources(actionId) { return this.holds.sourcesOf(actionId); }
  }

  return { Station, ManualFeed };
});
