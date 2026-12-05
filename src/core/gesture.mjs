// 触摸手势闸门：
// - 只有第一个按下的指针（drawPointerId）在 mode==='draw' 时产生采样；
// - 第二根手指落下立即进入 'gesture'：app 据此提交当前笔画，之后所有移动
//   （包括第一根手指的移动）都只用于捏合缩放/平移/扭转，绝不记成笔画；
// - 必须等所有指针抬起才回到 'idle'，避免剩余手指的移动被补成新笔画；
// - 纯鼠标只有一个指针，行为不受影响。

export class GestureTracker {
  constructor() {
    /** @type {Map<number,{x:number,y:number,pointerType:string}>} */
    this.pointers = new Map();
    this.mode = 'idle'; // 'idle' | 'draw' | 'gesture'
    this.drawPointerId = null;
    this._gestureStart = null;
  }

  reset() {
    this.pointers.clear();
    this.mode = 'idle';
    this.drawPointerId = null;
    this._gestureStart = null;
  }

  static _distance(a, b) {
    return Math.hypot(b.x - a.x, b.y - a.y);
  }

  static _angle(a, b) {
    return (Math.atan2(b.y - a.y, b.x - a.x) * 180) / Math.PI;
  }

  _startGesture() {
    const [a, b] = [...this.pointers.values()];
    this._gestureStart = {
      dist: Math.max(1, GestureTracker._distance(a, b)),
      angle: GestureTracker._angle(a, b),
      midX: (a.x + b.x) / 2,
      midY: (a.y + b.y) / 2,
    };
  }

  _gestureInfo() {
    const [a, b] = [...this.pointers.values()];
    const start = this._gestureStart;
    const dist = GestureTracker._distance(a, b);
    const angle = GestureTracker._angle(a, b);
    let delta = angle - start.angle;
    while (delta > 180) delta -= 360;
    while (delta < -180) delta += 360;
    return {
      zoom: dist / start.dist,
      rotationDelta: delta,
      panDx: (a.x + b.x) / 2 - start.midX,
      panDy: (a.y + b.y) / 2 - start.midY,
    };
  }

  /** 指针按下。rec: { pointerId, x, y, pointerType }（Canvas 局部坐标）。 */
  down(rec) {
    this.pointers.set(rec.pointerId, { x: rec.x, y: rec.y, pointerType: rec.pointerType ?? 'touch' });
    if (this.pointers.size === 1) {
      this.mode = 'draw';
      this.drawPointerId = rec.pointerId;
      return { action: 'begin-draw', pointerId: rec.pointerId };
    }
    if (this.pointers.size === 2) {
      this.mode = 'gesture';
      this.drawPointerId = null;
      this._startGesture();
      return { action: 'begin-gesture' };
    }
    return { action: 'ignore' };
  }

  /** 指针移动。 */
  move(rec) {
    if (this.pointers.has(rec.pointerId)) {
      this.pointers.set(rec.pointerId, { x: rec.x, y: rec.y, pointerType: rec.pointerType ?? 'touch' });
    } else {
      // 没有按下记录的移动（例如捕获丢失后的杂散事件）：不参与任何手势/笔画。
      return { action: 'ignore' };
    }
    if (this.mode === 'gesture' && this.pointers.size >= 2) {
      return { action: 'gesture', ...this._gestureInfo() };
    }
    if (this.mode === 'draw' && rec.pointerId === this.drawPointerId) {
      return { action: 'sample', pointerId: rec.pointerId };
    }
    return { action: 'ignore' };
  }

  /** 指针抬起/取消；cancel=true 表示 pointercancel。 */
  up(rec, cancel = false) {
    this.pointers.delete(rec.pointerId);
    // 单指绘制指针抬起：优先报告 end-draw（app 据此定稿当前笔画）。
    if (this.mode === 'draw' && rec.pointerId === this.drawPointerId) {
      this.mode = 'idle';
      this.drawPointerId = null;
      return { action: 'end-draw', cancelled: cancel };
    }
    if (this.pointers.size === 0) {
      this.mode = 'idle';
      this.drawPointerId = null;
      this._gestureStart = null;
      return { action: 'end-all', cancelled: cancel };
    }
    if (this.mode === 'gesture') {
      // 还剩一根手指：保持手势模式，绝不允许剩余手指立刻开始画线。
      return { action: 'gesture-continue', remaining: [...this.pointers.keys()] };
    }
    return { action: 'ignore' };
  }
}
