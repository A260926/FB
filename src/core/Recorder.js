/*!
 * 记录器与回放器。
 * 记录的是每帧“原始快照”（轴原始值、按钮状态、通用来源）+ 处理后的动作摘要，
 * 全部为 JSON 可序列化纯数据。回放时把原始快照重新喂给 InputPipeline，
 * 因此回放走的是与实时完全相同的归一化/死区/绑定/持有链路，
 * 页面上可以直接对照原始输入波形与最终动作灯时间线。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else { root.TS = root.TS || {}; root.TS.Recorder = factory(); }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  const TRACE_VERSION = 1;

  function cloneJSON(value) {
    return JSON.parse(JSON.stringify(value == null ? null : value));
  }

  class Recorder {
    constructor() {
      this.recording = false;
      this.startAt = null;
      this.frames = [];
      this.trace = null;
      this.meta = {};
    }

    start(meta) {
      this.recording = true;
      this.startAt = null;
      this.frames = [];
      this.trace = null;
      this.meta = Object.assign({ app: 'kangle-controller-training-station', version: TRACE_VERSION, startedAt: new Date().toISOString() }, meta || {});
      return this.meta;
    }

    /**
     * @param {number} now 与管线同一时间基
     * @param {Array} snapshots 本帧原始快照
     * @param {object} frame 管线帧（取动作/摇杆摘要与边沿）
     */
    record(now, snapshots, frame) {
      if (!this.recording) return null;
      if (this.startAt == null) this.startAt = now;
      // trace 时间轴统一用秒（ReplayPlayer 按秒推进、UI 按秒显示）
      const t = Math.max(0, (now - this.startAt) / 1000);
      const entry = {
        t: Math.round(t * 1000) / 1000,
        snapshots: cloneJSON(snapshots || []),
        actions: frame ? cloneJSON(frame.active || {}) : {},
        sticks: frame ? cloneJSON((frame.sticks || []).map((s) => ({
          snapshotId: s.snapshotId, prefix: s.prefix, stickIndex: s.stickIndex,
          xRaw: s.xRaw, yRaw: s.yRaw, normX: s.normX, normY: s.normY,
          outX: s.outX, outY: s.outY, magnitude: s.magnitude,
          sector: s.sector, up: s.up, down: s.down, left: s.left, right: s.right
        }))) : [],
        edges: frame ? cloneJSON((frame.edges || []).map((e) => ({ type: e.type, sourceId: e.sourceId, kind: e.kind }))) : []
      };
      this.frames.push(entry);
      return entry;
    }

    stop() {
      if (!this.recording && !this.frames.length) return this.trace;
      this.recording = false;
      const duration = this.frames.length ? this.frames[this.frames.length - 1].t : 0;
      this.trace = {
        format: 'training-station-trace',
        version: TRACE_VERSION,
        createdAt: new Date().toISOString(),
        duration: Math.round(duration * 1000) / 1000,
        frameCount: this.frames.length,
        meta: this.meta,
        frames: this.frames
      };
      return this.trace;
    }

    /** 停止并在无帧时也返回空 trace（便于 UI 状态收敛）。 */
    finish() {
      if (this.recording) return this.stop();
      if (!this.trace) {
        this.trace = {
          format: 'training-station-trace', version: TRACE_VERSION,
          createdAt: new Date().toISOString(), duration: 0, frameCount: 0,
          meta: this.meta, frames: []
        };
      }
      return this.trace;
    }

    exportJSON() {
      const trace = this.finish();
      return JSON.stringify(trace, null, 2);
    }

    loadJSON(textOrObject) {
      const data = typeof textOrObject === 'string' ? JSON.parse(textOrObject) : textOrObject;
      if (!data || data.format !== 'training-station-trace' || !Array.isArray(data.frames)) {
        throw new Error('不是有效的训练台回放文件（缺少 training-station-trace/frames）');
      }
      this.recording = false;
      this.frames = data.frames;
      this.trace = data;
      this.meta = data.meta || {};
      return data;
    }

    clear() {
      this.recording = false;
      this.startAt = null;
      this.frames = [];
      this.trace = null;
      this.meta = {};
    }
  }

  /** 回放时钟 + 按时间取帧。 */
  class ReplayPlayer {
    constructor(trace) {
      this.trace = trace || null;
      this.cursor = 0;
      this.playing = false;
      this.speed = 1;
    }

    setTrace(trace) {
      this.trace = trace;
      this.cursor = 0;
      this.playing = false;
      return this;
    }

    get duration() {
      return this.trace && this.trace.duration ? this.trace.duration : 0;
    }

    play() {
      if (!this.trace || !this.trace.frames.length) return false;
      if (this.cursor >= this.duration - 1e-6) this.cursor = 0;
      this.playing = true;
      return true;
    }

    pause() { this.playing = false; }

    seek(t) {
      this.cursor = mathClamp(Number(t) || 0, 0, this.duration);
      return this.cursor;
    }

    setSpeed(s) { this.speed = mathClamp(Number(s) || 1, 0.1, 8); }

    /** 推进虚拟时钟（dt 为真实毫秒），返回当前游标。 */
    update(dtMs) {
      if (this.playing) {
        this.cursor += (Math.max(0, dtMs) / 1000) * this.speed;
        if (this.cursor >= this.duration) {
          this.cursor = this.duration;
          this.playing = false;
        }
      }
      return this.cursor;
    }

    /** 最后一个 t <= cursor 的帧（二分）。 */
    frameAt(cursor) {
      const frames = this.trace && this.trace.frames;
      if (!frames || !frames.length) return null;
      const c = cursor == null ? this.cursor : cursor;
      let lo = 0;
      let hi = frames.length - 1;
      let ans = 0;
      while (lo <= hi) {
        const mid = (lo + hi) >> 1;
        if (frames[mid].t <= c + 1e-6) { ans = mid; lo = mid + 1; }
        else hi = mid - 1;
      }
      return frames[ans];
    }

    snapshotsAt(cursor) {
      const f = this.frameAt(cursor);
      return f ? cloneJSON(f.snapshots || []) : [];
    }
  }

  function mathClamp(v, lo, hi) { return v < lo ? lo : v > hi ? hi : v; }

  /**
   * 从 trace 构建对比视图时间线（原始轴 + 动作 lanes），供画布/测试使用。
   * 每个采样点：{ t, axes: {`<snapId>:<stick>:x|y`: value}, actions: {actionId:bool} }
   */
  function buildTimeline(trace) {
    const rows = [];
    if (!trace || !Array.isArray(trace.frames)) return rows;
    for (const f of trace.frames) {
      const row = { t: f.t, axes: {}, actions: {} };
      for (const s of f.sticks || []) {
        const key = s.prefix || `${s.snapshotId}:${s.stickIndex}`;
        row.axes[key + ':rawX'] = s.xRaw;
        row.axes[key + ':rawY'] = s.yRaw;
        row.axes[key + ':normX'] = s.normX;
        row.axes[key + ':normY'] = s.normY;
        row.axes[key + ':outX'] = s.outX;
        row.axes[key + ':outY'] = s.outY;
        row.axes[key + ':mag'] = s.magnitude;
      }
      for (const [actionId, sources] of Object.entries(f.actions || {})) {
        row.actions[actionId] = Array.isArray(sources) && sources.length > 0;
      }
      rows.push(row);
    }
    return rows;
  }

  return { Recorder, ReplayPlayer, buildTimeline, cloneJSON, TRACE_VERSION };
});
