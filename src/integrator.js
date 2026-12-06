// 沿张量主方向场的流线积分器。
//
// 主特征向量只有轴向（无向），特征分解返回的符号在相邻采样点之间可能翻转。
// 因此每一步都把新轴与上一步的行进方向做点积：为负则整体翻号，
// 保证折线沿同一条线连续推进，而不是在格点之间折返。
//
// 终止条件（均为显式原因，不由调用方猜测）：
//  - degenerate：进入各向异性低于公开阈值的退化区，方向不可信，立即停止
//  - boundary：下一步越出场域
//  - max-length / max-steps：达到积分长度或步数上限

/**
 * 越界哨兵：probe 返回 null 表示场域外，区别于“在场域内但退化”。
 * 这样 RK4 中间点越界会记为 boundary，而不是被误判成 degenerate。
 */
export const OUT_OF_BOUNDS = Object.freeze({ outOfBounds: true, x: 0, y: 0 });

/**
 * 把无向轴对齐到参考方向：点积为负时整体翻号。
 * 返回与 ref 同向的单位向量；退化时返回 null，越界时返回 OUT_OF_BOUNDS。
 */
export function orientAxis(probe, x, y, ref) {
  const s = probe(x, y);
  if (s === null) return OUT_OF_BOUNDS;
  if (s.degenerate) return null;
  let vx = s.axis.x;
  let vy = s.axis.y;
  if (vx * ref.x + vy * ref.y < 0) {
    vx = -vx;
    vy = -vy;
  }
  return { x: vx, y: vy };
}

function isBounds(v) {
  return v !== null && typeof v === 'object' && v.outOfBounds === true;
}

/**
 * 从 start 出发沿 initialDir 做单侧积分。
 * 每次方向求值都通过 orientAxis() 重新选号，因此即使底层特征分解在相邻点
 * 返回相反符号，轨迹仍然连续。LIC 与流线追踪共用本函数。
 *
 * method:
 *  - 'rk4'（默认）：四阶 Runge-Kutta，供流线绘制，轨迹平滑
 *  - 'euler'：单步长一阶积分，每步只采样一次场；LIC 卷积步长仅 1 像素，
 *    欧拉误差对纹理可忽略，而采样量降到 RK4 的约五分之一
 *
 * @param onStep 每接受一个新节点时回调 ({x, y, length, dir})，可用于沿途卷积采样
 */
export function walkSide(field, start, initialDir, opts, onStep) {
  const probe = opts.probe || ((x, y) => field.sample(x, y));
  const h = opts.step;
  const maxLength = opts.maxLength;
  const maxSteps = opts.maxSteps ?? 10000;
  const method = opts.method ?? 'rk4';

  const points = [];
  let px = start.x;
  let py = start.y;
  let dir = { x: initialDir.x, y: initialDir.y };
  let length = 0;
  let stop = 'max-steps';

  if (method === 'euler') {
    for (let i = 0; i < maxSteps; i++) {
      const v = orientAxis(probe, px, py, dir);
      if (isBounds(v)) {
        stop = 'boundary';
        break;
      }
      if (!v) {
        stop = i === 0 ? 'start-degenerate' : 'degenerate';
        break;
      }
      const nx = px + h * v.x;
      const ny = py + h * v.y;
      if (length + h > maxLength) {
        stop = 'max-length';
        break;
      }
      // 先探测新点：越界或退化就停在当前点，不把不可信点加入轨迹。
      const nv = orientAxis(probe, nx, ny, v);
      if (isBounds(nv)) {
        stop = 'boundary';
        break;
      }
      if (!nv) {
        stop = 'degenerate';
        break;
      }
      px = nx;
      py = ny;
      length += h;
      const node = { x: px, y: py, length, dir: { x: v.x, y: v.y } };
      points.push(node);
      if (onStep) onStep(node);
      // 下一段以新点实际方向为参考，符号连续性跨步骤保持。
      dir = nv;
    }
    return { points, length, stop, end: { x: px, y: py } };
  }

  for (let i = 0; i < maxSteps; i++) {
    const k1 = orientAxis(probe, px, py, dir);
    if (isBounds(k1)) {
      stop = 'boundary';
      break;
    }
    if (!k1) {
      stop = i === 0 ? 'start-degenerate' : 'degenerate';
      break;
    }
    const k2 = orientAxis(probe, px + (h / 2) * k1.x, py + (h / 2) * k1.y, k1);
    if (isBounds(k2)) {
      stop = 'boundary';
      break;
    }
    if (!k2) {
      stop = 'degenerate';
      break;
    }
    const k3 = orientAxis(probe, px + (h / 2) * k2.x, py + (h / 2) * k2.y, k2);
    if (isBounds(k3)) {
      stop = 'boundary';
      break;
    }
    if (!k3) {
      stop = 'degenerate';
      break;
    }
    const k4 = orientAxis(probe, px + h * k3.x, py + h * k3.y, k3);
    if (isBounds(k4)) {
      stop = 'boundary';
      break;
    }
    if (!k4) {
      stop = 'degenerate';
      break;
    }
    const nx = px + (h / 6) * (k1.x + 2 * k2.x + 2 * k3.x + k4.x);
    const ny = py + (h / 6) * (k1.y + 2 * k2.y + 2 * k3.y + k4.y);
    // 完整一步越界则停在当前点，边界外没有场数据。
    if (probe(nx, ny) === null) {
      stop = 'boundary';
      break;
    }
    const dx = nx - px;
    const dy = ny - py;
    const segLen = Math.hypot(dx, dy);
    if (length + segLen > maxLength) {
      stop = 'max-length';
      break;
    }
    px = nx;
    py = ny;
    length += segLen;
    const node = { x: px, y: py, length, dir: { x: dx / segLen, y: dy / segLen } };
    points.push(node);
    if (onStep) onStep(node);
    // 下一段的参考方向取本步实际位移，符号连续性跨步骤保持。
    dir = node.dir;
  }
  return { points, length, stop, end: { x: px, y: py } };
}

/**
 * 从 (x, y) 双向追踪一条完整流线（后端在前、前端在后）。
 * 正反两侧的有效长度与终止原因分别返回，供 LIC 按侧归一与退化标注使用。
 */
export function traceStreamline(field, x, y, opts) {
  const probe = opts.probe || ((qx, qy) => field.sample(qx, qy));
  const start = probe(x, y);
  if (!start) {
    return {
      start: { x, y },
      points: [],
      forward: null,
      backward: null,
      startOutOfBounds: true,
      startDegenerate: false,
    };
  }
  if (start.degenerate) {
    return {
      start: { x, y },
      points: [{ x, y }],
      forward: null,
      backward: null,
      startOutOfBounds: false,
      startDegenerate: true,
    };
  }
  const axis = start.axis;
  const forward = walkSide(field, { x, y }, { x: axis.x, y: axis.y }, opts);
  const backward = walkSide(field, { x, y }, { x: -axis.x, y: -axis.y }, opts);
  const points = [
    ...backward.points.map((p) => ({ x: p.x, y: p.y })).reverse(),
    { x, y },
    ...forward.points.map((p) => ({ x: p.x, y: p.y })),
  ];
  return {
    start: { x, y },
    points,
    forward,
    backward,
    startOutOfBounds: false,
    startDegenerate: false,
  };
}
