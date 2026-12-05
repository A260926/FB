// build-examples.mjs — 生成两个教学讲解示例（knot-lesson/v1）：
//   single-loop.json  单根封闭绳环（三叶形投影，3 个自交叉，含翻转与换起点步骤）
//   two-rope.json     两根开口绳连接（3 个互交叉，保留真实端点）
// 交点数量由模型实际检测决定，脚本会断言，避免坐标“看起来交叉”却没被识别。
import { writeFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { createModel, applyAction, normalize, traversalMembers, getRope, crossingWord } from '../app/js/model.mjs';
import { createStore, dispatch, serializeLesson } from '../app/js/history.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const outDir = path.join(here, '..', 'app', 'examples');

// 三叶结的标准平面投影（3 个自交叉），采样后缩放到画布中央。
function trefoilPoints(n = 72) {
  const pts = [];
  for (let k = 0; k < n; k += 1) {
    const t = (2 * Math.PI * k) / n;
    const x = Math.sin(t) + 2 * Math.sin(2 * t);
    const y = Math.cos(t) - 2 * Math.cos(2 * t);
    pts.push({ x: Math.round(450 + x * 95), y: Math.round(320 - y * 95) });
  }
  return pts;
}

// 两条开口波状绳，互交叉点落在绳段内部（不能取共享顶点，否则不算穿越）。
function waveRopes() {
  const a = [];
  const b = [];
  const n = 40;
  for (let k = 0; k <= n; k += 1) {
    const x = 90 + (720 * k) / n;
    const wave = 130 * Math.sin((3 * Math.PI * k) / n); // 跨度内 1.5 个周期
    a.push({ x: Math.round(x), y: Math.round(320 + wave) });
    b.push({ x: Math.round(x), y: Math.round(320 - wave + 30) });
  }
  return { a, b };
}

function countCrossings(model) {
  return model.crossings.filter((c) => !c.dangling).length;
}

async function buildSingleLoop() {
  const store = createStore(createModel());
  const points = trefoilPoints();
  let model = dispatch(store, {
    type: 'addRope',
    rope: { name: '单绳环', color: '#2f6fed', closed: true, points },
  });
  if (countCrossings(model) !== 3) {
    throw new Error(`单绳环期望 3 个自交叉，实际 ${countCrossings(model)}`);
  }
  const rope = model.ropes[0];

  // 沿绳交替上穿/下穿：第 k 个穿越点 k 偶数为上穿。
  const order = traversalMembers(model, rope.id);
  const overByCrossing = new Map();
  order.forEach((entry, k) => {
    if (!overByCrossing.has(entry.crossing.id) && k % 2 === 0) {
      overByCrossing.set(entry.crossing.id, entry.member);
    }
  });
  for (const [crossingId, member] of overByCrossing) {
    model = dispatch(store, {
      type: 'confirmCrossing',
      crossingId,
      overMember: { ropeId: member.ropeId, beforePointId: member.beforePointId, afterPointId: member.afterPointId },
    });
  }
  // 若某个交叉还没定上穿股（遍历序里首个穿越为下穿的情形），补成默认首股在上。
  for (const c of model.crossings) {
    if (c.status === 'pending') {
      const m = c.members[0];
      model = dispatch(store, {
        type: 'confirmCrossing',
        crossingId: c.id,
        overMember: { ropeId: m.ropeId, beforePointId: m.beforePointId, afterPointId: m.afterPointId },
      });
    }
  }

  // 明确的翻转动作：第一个交叉 上穿→下穿，必须出现在步骤历史里。
  const first = model.crossings[0];
  model = dispatch(store, { type: 'flipCrossing', crossingId: first.id });

  // 更换循环阅读起点：穿越词只做旋转，循环等价。
  const beforeWord = crossingWord(model, rope.id).map((w) => w.symbol).join('');
  const newOrigin = rope.points[Math.floor(rope.points.length / 3)].id;
  model = dispatch(store, { type: 'setOrigin', ropeId: rope.id, pointId: newOrigin });
  const afterWord = crossingWord(model, rope.id).map((w) => w.symbol).join('');

  const json = serializeLesson(store, {
    title: '单绳环（三叶形投影）',
    description: '一根封闭有向绳环的 3 个自交叉；含一次明确翻转与一次阅读起点更换。',
    expected: {
      ropes: 1,
      closed: true,
      crossings: 3,
      wordLength: 6,
      wordBeforeOrigin: beforeWord,
      wordAfterOrigin: afterWord,
    },
  });
  await writeFile(path.join(outDir, 'single-loop.json'), json + '\n');
  console.log(`single-loop.json: 3 交叉, 穿越词 ${beforeWord} -> 换起点后 ${afterWord}`);
}

async function buildTwoRope() {
  const store = createStore(createModel());
  const { a, b } = waveRopes();
  let model = dispatch(store, {
    type: 'addRope',
    rope: { name: '红绳（开口）', color: '#d83931', closed: false, points: a },
  });
  model = dispatch(store, {
    type: 'addRope',
    rope: { name: '蓝绳（开口）', color: '#1f7a4d', closed: false, points: b },
  });
  const n = countCrossings(model);
  if (n < 2) throw new Error(`双绳例子期望至少 2 个互交叉，实际 ${n}`);

  // 交替裁决：奇数交叉红在上，偶数交叉绿在上。
  model.crossings.forEach((c, idx) => {
    const overRope = idx % 2 === 0 ? model.ropes[0].id : model.ropes[1].id;
    const member = c.members.find((m) => m.ropeId === overRope);
    model = dispatch(store, {
      type: 'confirmCrossing',
      crossingId: c.id,
      overMember: { ropeId: member.ropeId, beforePointId: member.beforePointId, afterPointId: member.afterPointId },
    });
  });

  const json = serializeLesson(store, {
    title: '双绳连接（两根开口绳）',
    description: '两根有向开口绳互穿；每个交叉同时属于两根绳的绳段，端点为真实绳头。',
    expected: {
      ropes: 2,
      closed: false,
      crossings: n,
    },
  });
  await writeFile(path.join(outDir, 'two-rope.json'), json + '\n');
  console.log(`two-rope.json: ${n} 个互交叉，两根开口绳各保留两个端点`);
}

await buildSingleLoop();
await buildTwoRope();
