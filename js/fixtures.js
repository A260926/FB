// 内置教学示例：四杆机构、带滑块机构、矛盾装配。
// 全部返回 {draft, meta}，杆长在创建时固定，求解器永不修改。
import { createDraft, addJoint, addBar, addRail } from './model.js';

// 铰链四杆机构：A、D 为固定铰，AB 为输入曲柄，BC 连杆，CD 摇杆。
// 自由度 1；C 在任一时刻有两个装配支路（上/下），用于演示支路连续性。
export function buildFourBar() {
  const draft = createDraft();
  addJoint(draft, 0, 0, { id: 'A', fixed: true });
  addJoint(draft, 120, 0, { id: 'D', fixed: true });
  addJoint(draft, 40, 0, { id: 'B' });
  addJoint(draft, 60, 67, { id: 'C' });
  addBar(draft, 'A', 'B', 40);
  addBar(draft, 'B', 'C', 70);
  addBar(draft, 'C', 'D', 90);
  return {
    draft,
    meta: {
      name: 'four-bar',
      title: '铰链四杆机构',
      input: 'B',
      description: '拖动曲柄端 B 绕 A 转动，观察连杆 BC 与摇杆 CD；C 始终有上下两个装配支路。',
    },
  };
}

// 曲柄滑块机构：A 固定，AB 曲柄，BC 连杆，C 被限制在过 A 的水平滑轨上。
// 自由度 1；C 有两个滑轨支路，演示滑块两支与死点。
export function buildSliderCrank() {
  const draft = createDraft();
  addJoint(draft, 0, 0, { id: 'A', fixed: true });
  addJoint(draft, 40, 0, { id: 'B' });
  addJoint(draft, 140, 0, { id: 'C' });
  addBar(draft, 'A', 'B', 40);
  addBar(draft, 'B', 'C', 100);
  addRail(draft, 'C', 0, 'A'); // 水平滑轨，过 A
  return {
    draft,
    meta: {
      name: 'slider-crank',
      title: '曲柄滑块机构',
      input: 'B',
      description: '拖动 B，滑块 C 沿水平滑轨运动；滑轨把 C 的自由度从 2 降为 1。',
    },
  };
}

// 矛盾装配：三边 40、30、100 的三角形（100 > 40+30，无法闭合）。
// 对应 fixtures/sample.json 的 inconsistent-triangle。
export function buildInconsistent() {
  const draft = createDraft();
  addJoint(draft, 0, 0, { id: 'a', fixed: true });
  addJoint(draft, 40, 0, { id: 'b' });
  addJoint(draft, 50, 20, { id: 'c' });
  addBar(draft, 'a', 'b', 40);
  addBar(draft, 'b', 'c', 30);
  addBar(draft, 'a', 'c', 100);
  return {
    draft,
    meta: {
      name: 'inconsistent',
      title: '矛盾装配（不可闭合三角形）',
      input: 'b',
      description: '三边 40+30<100，闭环无解。草稿保留，冲突杆高亮，可逐步查看失败前的有效姿态。',
    },
  };
}

// 冗余表达演示：同一对铰之间两根等长杆 = 重复约束（不矛盾）；
// 不等长则是直接矛盾。供测试与界面"添加重复约束"使用。
export function buildRedundantPair(conflicting = false) {
  const draft = createDraft();
  addJoint(draft, 0, 0, { id: 'P', fixed: true });
  addJoint(draft, 50, 0, { id: 'Q' });
  addBar(draft, 'P', 'Q', 50);
  addBar(draft, 'P', 'Q', conflicting ? 60 : 50);
  return { draft, meta: { name: conflicting ? 'conflicting-pair' : 'duplicate-pair', input: 'Q' } };
}

export const FIXTURES = {
  'four-bar': buildFourBar,
  'slider-crank': buildSliderCrank,
  'inconsistent': buildInconsistent,
};
