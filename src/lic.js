// 线积分卷积（LIC）。
//
// 对每个像素，把锁定的白噪声沿局部主轴双向卷积：
//   gray = Σ Nᵢ·wᵢ / Σ wᵢ，wᵢ 取该采样点代表的弧段长度。
// 正反两侧分别在退化区或边界处提前结束，因此分母用“实际有效长度”
// （中心 + 前侧 + 后侧真正累积到的弧长），而不是名义核长 2L。
// 这样边缘像素与靠近各向同性核心的像素不会因缺失半条核而变暗或偏置。

import { walkSide } from './integrator.js';

// 终止原因编码，便于在 TypedArray 中逐像素记录并供测试断言。
export const STOP_CODE = {
  'max-length': 0,
  degenerate: 1,
  boundary: 2,
  'start-degenerate': 3,
  'max-steps': 4,
  none: 255,
};

/**
 * 计算整张 LIC 纹理。
 *
 * @param {import('./field.js').TensorField} field
 * @param {import('./noise.js').NoiseField} noise 与输出同尺寸、种子锁定的噪声
 * @param {object} options
 * @param {number} options.width  输出宽（像素）
 * @param {number} options.height 输出高（像素）
 * @param {number} options.kernelPixels 单侧名义核长（像素），积分长度滑块对应此值
 * @param {number} [options.stepPixels=1] 积分步长（像素）
 */
export function computeLIC(field, noise, options) {
  const { width, height, kernelPixels } = options;
  const stepPixels = options.stepPixels ?? 1;
  if (noise.width !== width || noise.height !== height) {
    throw new Error('噪声纹理尺寸必须与 LIC 输出一致');
  }
  // 像素 → 场坐标的比例：场域横跨 nx-1 个单位。
  const scaleX = (width - 1) / (field.nx - 1);
  const scaleY = (height - 1) / (field.ny - 1);
  const h = ((stepPixels / scaleX) + (stepPixels / scaleY)) / 2;
  const maxLength = ((kernelPixels / scaleX) + (kernelPixels / scaleY)) / 2;

  const gray = new Float32Array(width * height);
  const degenerate = new Uint8Array(width * height);
  const effLength = new Float32Array(width * height); // 实际参与卷积的总弧长（场单位）
  const effLengthF = new Float32Array(width * height);
  const effLengthB = new Float32Array(width * height);
  const stopF = new Uint8Array(width * height).fill(255);
  const stopB = new Uint8Array(width * height).fill(255);

  // LIC 卷积步长仅 1 像素，用一阶欧拉积分即可，采样量约为 RK4 的五分之一。
  const walkOpts = {
    step: h,
    maxLength,
    maxSteps: options.maxSteps ?? 20000,
    method: 'euler',
  };
  // 允许注入 probe（测试用：模拟整场特征向量随机翻号）。
  if (options.probe) walkOpts.probe = options.probe;

  for (let py = 0; py < height; py++) {
    for (let px = 0; px < width; px++) {
      const idx = py * width + px;
      const fx = px / scaleX;
      const fy = py / scaleY;
      const start = field.sample(fx, fy);

      if (!start) {
        gray[idx] = 0.5;
        continue;
      }
      if (start.degenerate) {
        // 退化区不任选一根轴来填满纹理：输出中性灰并打掩码，由页面另行着色。
        gray[idx] = 0.5;
        degenerate[idx] = 1;
        stopF[idx] = STOP_CODE['start-degenerate'];
        stopB[idx] = STOP_CODE['start-degenerate'];
        continue;
      }

      // 中心采样，权重为一个步长；两侧采样按各自实际弧段长度加权。
      let sumN = noise.sampleBilinear(px, py) * h;
      let sumW = h;
      let prevLength = 0;

      const collect = (node) => {
        const segLen = node.length - prevLength; // 本节点代表的实际弧段长度
        prevLength = node.length;
        const npx = node.x * scaleX;
        const npy = node.y * scaleY;
        sumN += noise.sampleBilinear(npx, npy) * segLen;
        sumW += segLen;
      };

      const forward = walkSide(
        field,
        { x: fx, y: fy },
        { x: start.axis.x, y: start.axis.y },
        walkOpts,
        collect,
      );
      effLengthF[idx] = forward.length;
      stopF[idx] = STOP_CODE[forward.stop] ?? 255;

      // 反向重新累计段长，两侧权重各自独立。
      prevLength = 0;

      const backward = walkSide(
        field,
        { x: fx, y: fy },
        { x: -start.axis.x, y: -start.axis.y },
        walkOpts,
        collect,
      );
      effLengthB[idx] = backward.length;
      stopB[idx] = STOP_CODE[backward.stop] ?? 255;

      // 按实际有效长度归一：边缘/退化截断时分母随之变小，亮度保持无偏。
      gray[idx] = sumW > 0 ? sumN / sumW : 0.5;
      effLength[idx] = h + forward.length + backward.length;
    }
  }

  return {
    width,
    height,
    gray,
    degenerate,
    effLength,
    effLengthF,
    effLengthB,
    stopF,
    stopB,
    params: { step: h, maxLength },
  };
}
