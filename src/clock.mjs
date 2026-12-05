// 播放时钟：把墙钟时间按倍率换算成仿真时间，用累加器追赶采样节拍。
//
// 仿真结果只取决于“走了多少个采样周期”，与墙钟节奏完全无关：
// 倍率只改变单位墙钟时间内推进的拍数，因此 1× 与 4× 播放到同一仿真
// 时刻时历史曲线逐点一致（测试 materials/playback 会断言这一点）。
//
// 浏览器用 requestAnimationFrame 驱动 advance()；Node 测试直接手动调用，
// 不依赖任何定时器 API。

export class PlaybackClock {
  constructor(sim, speed = 1) {
    this.sim = sim;
    this.speed = speed; // 播放倍率（仿真秒 / 墙钟秒），0 表示暂停
    this.accumulator = 0; // 已累积、尚未成拍的仿真时间 s
    this._lastWall = null;
  }

  setSpeed(speed) {
    this.speed = speed;
  }

  // 单步：无论是否暂停、无论倍率，恰好推进一个采样周期
  singleStep() {
    this.accumulator = 0;
    this.sim.step();
  }

  // 推进 wallDt 秒墙钟时间，返回本次实际推进的采样拍数
  advance(wallDt) {
    if (!(wallDt >= 0)) throw new Error('墙钟增量必须非负');
    if (this.speed <= 0) return 0;
    this.accumulator += wallDt * this.speed;
    let n = 0;
    // 每拍都重新读取 dt：周期变更后的下一拍立即按新周期追赶
    while (this.accumulator >= this.sim.dt - 1e-12) {
      this.accumulator -= this.sim.dt;
      this.sim.step();
      n++;
      if (n > 100000) throw new Error('单次推进拍数异常，检查倍率与采样周期');
    }
    return n;
  }

  // rAF 驱动入口
  start(onFrame) {
    const tick = (wallMs) => {
      if (this._lastWall == null) this._lastWall = wallMs;
      const wallDt = Math.min(0.25, (wallMs - this._lastWall) / 1000); // 钳制后台标签页大间隔
      this._lastWall = wallMs;
      this.advance(wallDt);
      onFrame?.();
      this._raf = requestAnimationFrame(tick);
    };
    this._raf = requestAnimationFrame(tick);
  }

  stop() {
    if (this._raf != null) cancelAnimationFrame(this._raf);
    this._raf = null;
    this._lastWall = null;
  }
}
