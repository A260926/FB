// 笔段状态机：
// - pointerdown 开始一笔（StrokeBuilder），抬笔/取消/捕获丢失都把笔段定稿入栈；
// - 抬笔后的下一笔是全新 builder，平滑永远不会跨段（见 smooth.mjs，逐笔计算）；
// - 撤销一次只弹出最后一个“已定稿”的完整笔段，绝不触碰正在书写的 active；
// - 指针捕获丢失 → 以 interrupted 状态关闭未完成笔画；此后旧 pointerId 的移动
//   因 active 已为 null 而被丢弃，不会把重连移动补成一条长线；
// - 触摸双指缩放在 gesture.mjs / app 层处理：第二指落下即提交当前段，
//   缩放期间的移动不进入任何笔画。

import { alignObservations } from './sampling.mjs';

export const STROKE_STATUS = Object.freeze({
  COMPLETE: 'complete',
  INTERRUPTED: 'interrupted',
  ACTIVE: 'active',
});

export function createStrokeId() {
  try {
    if (globalThis.crypto && typeof globalThis.crypto.randomUUID === 'function') {
      return globalThis.crypto.randomUUID();
    }
  } catch {
    /* 某些环境 crypto 不可用，走兜底 */
  }
  return `s-${Date.now().toString(36)}-${Math.random().toString(36).slice(2, 10)}`;
}

/** 一笔的累积器：保留全部原始观测，对齐结果惰性缓存。 */
export class StrokeBuilder {
  constructor(meta = {}) {
    this.id = meta.id ?? createStrokeId();
    this.meta = { ...meta };
    /** 原始观测（纸面坐标 + 屏幕帧原始倾角），是“原始轨迹/压力/倾角/时间”的权威记录。 */
    this.raw = [];
    this._aligned = null;
  }

  add(obs) {
    if (!obs) return this;
    this.raw.push(obs);
    this._aligned = null;
    return this;
  }

  align() {
    if (!this._aligned) this._aligned = alignObservations(this.raw);
    return this._aligned;
  }

  get samples() {
    return this.align().samples;
  }

  /** 渲染期使用的未定稿视图（不复制 raw）。 */
  toRenderStroke() {
    return {
      id: this.id,
      status: STROKE_STATUS.ACTIVE,
      reason: 'in-progress',
      createdAt: this.meta.createdAt ?? null,
      endedAt: null,
      pointerId: this.meta.pointerId ?? null,
      pointerType: this.meta.pointerType ?? null,
      rotation: this.meta.rotation ?? 0,
      pressureMode: this.meta.pressureMode ?? 'device',
      fixedPressure: this.meta.fixedPressure ?? null,
      brushSize: this.meta.brushSize ?? 18,
      color: this.meta.color ?? '#1c1917',
      raw: this.raw,
      samples: this.samples,
    };
  }

  /** 定稿为可持久化的笔段；没有任何有效样本时返回 null（空按不记录）。 */
  finalize(status = STROKE_STATUS.COMPLETE, reason = 'pointerup', endedAt = Date.now()) {
    if (this.raw.length === 0) return null;
    const aligned = this.align();
    return {
      id: this.id,
      status,
      reason,
      createdAt: this.meta.createdAt ?? endedAt,
      endedAt,
      pointerId: this.meta.pointerId ?? null,
      pointerType: this.meta.pointerType ?? null,
      rotation: this.meta.rotation ?? 0,
      pressureMode: this.meta.pressureMode ?? 'device',
      fixedPressure: this.meta.fixedPressure ?? null,
      brushSize: this.meta.brushSize ?? 18,
      color: this.meta.color ?? '#1c1917',
      // 原始观测与对齐样本都保留：前者是未加工记录，后者带插值来源标记。
      raw: this.raw.map((o) => ({ ...o })),
      samples: aligned.samples.map((s) => ({ ...s })),
    };
  }
}

/** 笔段仓库：已定稿笔画按书写顺序排列，active 为进行中的一笔。 */
export class StrokeStore {
  constructor(strokes = []) {
    this.strokes = Array.isArray(strokes) ? strokes : [];
    this.active = null;
  }

  begin(meta = {}) {
    // 正常事件序列里 active 应为 null；防御性地把残留未闭合段定稿，避免数据丢失。
    if (this.active) this.finish(STROKE_STATUS.COMPLETE, 'superseded-by-new-pointerdown');
    this.active = new StrokeBuilder(meta);
    return this.active;
  }

  add(obs) {
    if (!this.active) return null; // 捕获丢失/抬笔后的杂散移动一律丢弃
    return this.active.add(obs);
  }

  /** 关闭当前笔画并入库；返回定稿笔段（空笔返回 null）。幂等：无 active 时返回 null。 */
  finish(status = STROKE_STATUS.COMPLETE, reason = 'pointerup', endedAt = Date.now()) {
    if (!this.active) return null;
    const builder = this.active;
    this.active = null;
    const stroke = builder.finalize(status, reason, endedAt);
    if (stroke) this.strokes.push(stroke);
    return stroke;
  }

  /** 指针捕获丢失 / pointercancel：关闭未完成笔画并标记中断。 */
  interrupt(reason = 'capture-lost', endedAt = Date.now()) {
    return this.finish(STROKE_STATUS.INTERRUPTED, reason, endedAt);
  }

  /**
   * 快速撤销：一次只去掉最后一个定稿笔段（整段样本一起移除）。
   * 正在书写的 active 不受影响。连续调用即逐笔回退。
   */
  undoLast() {
    return this.strokes.pop() ?? null;
  }

  /** 按 id 删除任意一笔（笔段列表的删除按钮）。 */
  remove(id) {
    const i = this.strokes.findIndex((s) => s.id === id);
    if (i < 0) return null;
    const [removed] = this.strokes.splice(i, 1);
    return removed;
  }

  clear() {
    const count = this.strokes.length;
    this.strokes = [];
    this.active = null;
    return count;
  }

  totalSamples() {
    let n = this.strokes.reduce((acc, s) => acc + (s.samples?.length ?? 0), 0);
    if (this.active) n += this.active.samples.length;
    return n;
  }

  toJSON() {
    return { version: 1, strokes: this.strokes };
  }

  static fromJSON(data) {
    const list = Array.isArray(data) ? data : data?.strokes;
    return new StrokeStore(Array.isArray(list) ? list : []);
  }
}
