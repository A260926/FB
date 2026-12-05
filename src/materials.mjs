// 三组课堂材料（参数全部确定，结果可复现）：
//   direct     直达信道：只有第一条径，多径系数为零，用于核对卷积边界与无 ISI 基准；
//   multipath  多径信道：三径全工作，训练 LMS 后冻结，检验训练/正式段隔离；
//   badphase   错误采样相位：同一多径下把采样相位移到过渡带附近，
//              验证相位变更后训练目标与均衡延迟被重新对齐，而不是只移动竖线。
import { DEFAULTS } from './sim.mjs';

export const MATERIALS = [
  {
    id: 'direct',
    label: '材料 A · 直达信道',
    description: '仅直达径（系数 1 / 0 / 0），相位 4。无码间干扰基准，用于核对 full 卷积边界。',
    params: {
      ...DEFAULTS,
      phase: 4,
      taps: [
        { delay: 0, gain: 1.0 },
        { delay: 8, gain: 0.0 },
        { delay: 16, gain: 0.0 }
      ]
    }
  },
  {
    id: 'multipath',
    label: '材料 B · 三径多径',
    description: '系数 1.0 / 0.8 / 0.5，延迟 0 / 8 / 16 样本，相位 4。未均衡约 24% 误码，训练 40 符号冻结后归零。',
    params: {
      ...DEFAULTS,
      phase: 4,
      taps: [
        { delay: 0, gain: 1.0 },
        { delay: 8, gain: 0.8 },
        { delay: 16, gain: 0.5 }
      ]
    }
  },
  {
    id: 'badphase',
    label: '材料 C · 错误采样相位',
    description: '与材料 B 同一多径，相位改为 1（靠近跳变沿），未均衡约 27% 误码。整条流水线按新相位重建并重新对齐训练目标。',
    params: {
      ...DEFAULTS,
      phase: 1,
      taps: [
        { delay: 0, gain: 1.0 },
        { delay: 8, gain: 0.8 },
        { delay: 16, gain: 0.5 }
      ]
    }
  }
];

export function getMaterial(id) {
  return MATERIALS.find((m) => m.id === id) ?? null;
}
