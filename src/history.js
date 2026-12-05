// history.js —— 通用撤销/重做栈。
// 文档状态全部为 JSON 可序列化的普通数据（分数以文本保存），因此用 JSON 克隆做快照。

export class History {
  constructor(initial, { limit = 120 } = {}) {
    this.limit = limit;
    this.past = [clone(initial)]; // past 顶部是“当前状态之前”的快照栈
    this.future = [];
    this.current = clone(initial);
    this.listeners = new Set();
  }

  subscribe(fn) {
    this.listeners.add(fn);
    return () => this.listeners.delete(fn);
  }

  emit() {
    for (const fn of this.listeners) {
      try { fn(this.snapshot()); } catch { /* 监听者异常不影响历史 */ }
    }
  }

  snapshot() {
    return { canUndo: this.past.length > 1, canRedo: this.future.length > 0 };
  }

  /** 用新状态替换当前状态，并把旧当前压入撤销栈。 */
  commit(next) {
    this.past.push(clone(this.current));
    if (this.past.length > this.limit + 1) this.past.shift();
    this.current = clone(next);
    this.future = [];
    this.emit();
  }

  /**
   * 文本编辑手势：焦点开始时捕获基线，编辑结束（change/blur）时若有变化，
   * 把基线作为一个撤销步压栈（当前状态已是编辑后的状态）。
   */
  beginEdit() {
    this._editBase = clone(this.current);
  }

  endEdit(currentDoc) {
    if (!this._editBase) return;
    const base = this._editBase;
    this._editBase = null;
    if (sameDoc(base, currentDoc)) return;
    this.past.push(base);
    if (this.past.length > this.limit + 1) this.past.shift();
    this.current = clone(currentDoc);
    this.future = [];
    this.emit();
  }

  cancelEdit() { this._editBase = null; }

  undo() {
    if (this.past.length <= 1) return false;
    this.future.push(clone(this.current));
    this.current = this.past.pop();
    this.emit();
    return true;
  }

  redo() {
    if (this.future.length === 0) return false;
    this.past.push(clone(this.current));
    this.current = this.future.pop();
    this.emit();
    return true;
  }
}

export function clone(obj) {
  return JSON.parse(JSON.stringify(obj));
}

export function sameDoc(a, b) {
  return JSON.stringify(a) === JSON.stringify(b);
}
