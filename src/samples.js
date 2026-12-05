/* 示例练习：三个辅音动作
 * 坐标均为解剖坐标（x=0 唇侧/前，x=1 咽侧/后；y=0 顶部，y=1 底部）。
 *
 * 第 1 段 [t] → [k] 的舌尖连线会从齿背高位斜向腭前，擦过硬腭前缘的保护区；
 * 因此本板把这一段标为"会穿过硬腭 · 已阻断"，并提示需要中间姿态（先把舌尖
 * 降下来，再后缩）。第 2 段 [k] → [p] 可平滑过渡。
 * 这是几何演示，不代表发音诊断。
 */

import { createPose } from './model.js';

const base = {
  tongueTip: [0.40, 0.50],
  tongueDorsum: [0.50, 0.62],
  upperLip: [0.075, 0.30],
  lowerLip: [0.075, 0.62],
  jaw: [0.11, 0.74],
};

export function buildSampleExercise() {
  const poses = [
    createPose({
      id: 's1-t',
      label: '① [t] 舌尖齿龈音',
      studentLeft: '你的左侧：舌尖抬到上齿龈后方，形成阻塞；舌背保持中位。',
      studentRight: '你的右侧：下颌微开，双唇放松半开，气流被舌尖挡在后面。',
      points: {
        ...base,
        // 舌尖贴在上齿背下缘（位于硬腭保护区左侧）
        tongueTip: [0.19, 0.256],
        tongueDorsum: [0.50, 0.62],
        upperLip: [0.075, 0.30],
        lowerLip: [0.075, 0.62],
        jaw: [0.11, 0.70],
      },
    }),
    createPose({
      id: 's2-k',
      label: '② [k] 舌背软腭音',
      studentLeft: '你的左侧：舌背中后部向软腭隆起；舌尖此时保持较高位置，便于观察它与硬腭前缘的距离。',
      studentRight: '你的右侧：下颌半开，双唇放松；注意不要让舌尖沿腭面拖过去。',
      points: {
        ...base,
        // 舌背贴近软腭前部；舌尖略微后缩，与 [t] 的直线连线会擦过硬腭前缘
        tongueTip: [0.36, 0.305],
        tongueDorsum: [0.70, 0.285],
        upperLip: [0.075, 0.30],
        lowerLip: [0.075, 0.60],
        jaw: [0.11, 0.68],
      },
    }),
    createPose({
      id: 's3-p',
      label: '③ [p] 双唇闭合音',
      studentLeft: '你的左侧：上下唇轻轻合拢，舌尖自然放回下门齿后方，舌背放松。',
      studentRight: '你的右侧：下颌稳定，双唇后方的气流被短暂挡住，然后轻轻释放。',
      points: {
        ...base,
        tongueTip: [0.42, 0.56],
        tongueDorsum: [0.50, 0.64],
        // 上唇到下唇内缘，形成双唇闭合
        upperLip: [0.075, 0.50],
        lowerLip: [0.075, 0.48],
        jaw: [0.11, 0.70],
      },
    }),
  ];

  return {
    schema: 'oral-motor-board/v1',
    title: '三个辅音动作示例（[t] → [k] → [p]）',
    view: 'side',
    mirror: true,
    poses,
    branches: [],
    branchOf: null,
  };
}
