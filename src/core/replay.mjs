// 可重放笔事件脚本的编译与逐样本回放。
// compileReplay 把脚本事件喂给与页面手写完全相同的管线
// （observationsFromRecord → PaperIngestor 坐标/压力换算 → StrokeStore 分段），
// 因此回放结果就是“如果当时真的发生这些 PointerEvent”会得到的笔段数据。
// ReplayPlayer 负责逐样本游标、播放/步进/变速；渲染层用 strokesAtCursor
// 把笔段截断到当前样本，实现逐样本回看。

import { StrokeStore } from './strokes.mjs';
import { observationsFromRecord } from './sampling.mjs';
import { toPaperObservation } from './ingest.mjs';

/**
 * @param {object} script fixtures/replay-events.json 形状
 * @param {object} opts { rotation?:number } 可覆盖脚本视图旋转（用于旋转前后对照）
 */
export function compileReplay(script, opts = {}) {
  const paperW = script?.paper?.width ?? 1000;
  const paperH = script?.paper?.height ?? 720;
  const rotation = opts.rotation ?? script?.view?.rotation ?? 0;
  const view = {
    paperW,
    paperH,
    vw: script?.view?.width ?? paperW,
    vh: script?.view?.height ?? paperH,
    rotation,
    zoom: script?.view?.zoom ?? 1,
    panX: 0,
    panY: 0,
  };

  const store = new StrokeStore();
  const brush = script?.brush ?? {};

  const handleEvent = (ev, eventIndex) => {
    const obsList = observationsFromRecord(ev);
    switch (ev.kind) {
      case 'pointerdown':
        store.begin({
          id: ev.strokeId ?? undefined,
          pointerId: ev.pointerId ?? null,
          pointerType: ev.pointerType ?? 'pen',
          createdAt: ev.t ?? 0,
          rotation,
          pressureMode: 'device',
          fixedPressure: 0.55,
          brushSize: brush.size ?? 18,
          color: brush.color ?? '#1c1917',
        });
        for (const o of obsList) store.add(toPaperObservation(o, view, 'device', 0.55));
        break;
      case 'pointermove':
        for (const o of obsList) store.add(toPaperObservation(o, view, 'device', 0.55));
        break;
      case 'pointerup':
        for (const o of obsList) store.add(toPaperObservation(o, view, 'device', 0.55));
        store.finish('complete', 'pointerup', ev.t ?? Date.now());
        break;
      case 'pointercancel':
        store.interrupt('pointercancel', ev.t ?? Date.now());
        break;
      case 'lostpointercapture':
        // 捕获丢失：关闭未完成笔画并标记中断；该事件本身不是采样。
        store.interrupt('capture-lost', ev.t ?? Date.now());
        break;
      default:
        break;
    }
    return eventIndex;
  };

  script?.events?.forEach((ev, i) => handleEvent(ev, i));
  // 脚本异常结束仍有 active 时，按中断收尾，保证不丢数据。
  if (store.active) store.interrupt('script-ended');

  const flat = [];
  store.strokes.forEach((stroke, strokeIndex) => {
    stroke.samples.forEach((sample, sampleIndex) => {
      flat.push({ strokeIndex, sampleIndex, sample, strokeId: stroke.id });
    });
  });

  return { script, view, store, strokes: store.strokes, flat };
}

/**
 * 返回游标 cursor（flat 样本序号）对应的渲染笔段：
 * 已完成的笔段全量，当前笔段截断到当前样本，未开始的笔段为空。
 */
export function strokesAtCursor(compiled, cursor) {
  const { strokes, flat } = compiled;
  const c = Math.max(-1, Math.min(cursor, flat.length - 1));
  const counts = new Array(strokes.length).fill(0);
  for (let i = 0; i <= c; i += 1) counts[flat[i].strokeIndex] += 1;
  return strokes.map((stroke, si) => ({
    ...stroke,
    samples: stroke.samples.slice(0, counts[si]),
    status: counts[si] === stroke.samples.length ? stroke.status : 'active',
  }));
}

/** 逐样本播放器（定时器逻辑与 DOM 解耦，Node 下可实例化但不调用 play）。 */
export class ReplayPlayer {
  constructor(compiled, { onChange = null, schedule = globalThis.setTimeout, clear = globalThis.clearTimeout } = {}) {
    this.compiled = compiled;
    this.onChange = onChange;
    this._schedule = schedule;
    this._clear = clear;
    this.cursor = compiled.flat.length ? 0 : -1;
    this.playing = false;
    this.speed = 1;
    this._timer = null;
  }

  get length() {
    return this.compiled.flat.length;
  }

  emit() {
    this.onChange?.(this.snapshot());
  }

  snapshot() {
    const entry = this.cursor >= 0 ? this.compiled.flat[this.cursor] : null;
    return {
      cursor: this.cursor,
      length: this.length,
      playing: this.playing,
      speed: this.speed,
      entry,
    };
  }

  seek(i) {
    if (this.length === 0) return;
    this.cursor = Math.max(0, Math.min(i, this.length - 1));
    this.emit();
  }

  step(delta) {
    this.pause();
    this.seek(this.cursor + delta);
  }

  first() {
    this.pause();
    this.seek(0);
  }

  last() {
    this.pause();
    this.seek(this.length - 1);
  }

  setSpeed(s) {
    this.speed = Number.isFinite(Number(s)) && Number(s) > 0 ? Number(s) : 1;
    this.emit();
  }

  toggle() {
    if (this.playing) this.pause();
    else this.play();
  }

  play() {
    if (this.length === 0) return;
    if (this.cursor >= this.length - 1) this.cursor = 0;
    this.playing = true;
    this.emit();
    this._tick();
  }

  pause() {
    this.playing = false;
    if (this._timer != null) {
      this._clear(this._timer);
      this._timer = null;
    }
    this.emit();
  }

  destroy() {
    this.pause();
  }

  _delayForNext() {
    const cur = this.compiled.flat[this.cursor]?.sample;
    const next = this.compiled.flat[this.cursor + 1]?.sample;
    if (!cur || !next) return 0;
    const dt = Math.abs(next.t - cur.t);
    // 按脚本时间差走，限制在 16..160ms，重复时间戳用 28ms 兜底。
    return Math.max(16, Math.min(160, (dt || 28) / this.speed));
  }

  _tick = () => {
    if (!this.playing) return;
    if (this.cursor >= this.length - 1) {
      this.pause();
      return;
    }
    this.cursor += 1;
    this.emit();
    this._timer = this._schedule(this._tick, this._delayForNext());
  };
}
