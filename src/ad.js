// 自动微分核心：前向数值轨迹 + 反向伴随（VJP）逐步轨迹。
//
// 关键约定（教学上必须对学生显式可见，不暗中选择）：
// 1. 反向传播按拓扑逆序处理节点；每个节点把“到达自己的伴随”乘上局部偏导，
//    再加到各输入节点的伴随上。同一节点被多条边使用时，adj[from] 用 += 累加，
//    绝不只保留最后一次收到的梯度。
// 2. 多个输出时目标标量为 L = Σ wₖ·yₖ，输出节点的初始种子伴随就是权重 wₖ，
//    因此整条反传就是向量-雅可比积（VJP）。
// 3. max(a,b) 在 a≈b 的折点处不可导。引擎同时保留左/右两个分支的局部导数，
//    主传播采用用户选择的等值策略（默认 0.5/0.5 次梯度中点，也可选纯左/纯右），
//    并在轨迹里完整展示两种分支结果。中心差分只在可导点进行。

import {
  NODE_TYPES,
  cloneGraph,
  getNode,
  topoOrder,
  reaches,
  uid,
} from './model.js';

export const TIE_REL_EPS = 1e-9; // 数值上视为相等（折点）的相对容差
export const DIFF_H = 1e-6;       // 中心差分步长
export const DIFF_TOL = 1e-5;     // 与 AD 对照的绝对容差（另加相对容差）

export const TIE_POLICIES = [
  { id: 'average', name: '中点平均（次梯度 α=0.5）', desc: '等值时把上游伴随按 0.5 / 0.5 分给两个输入，对应次梯度区间的中点' },
  { id: 'left', name: '左分支（取第一个输入）', desc: '约定 max 在折点处沿 a 侧的导数 (1, 0)' },
  { id: 'right', name: '右分支（取第二个输入）', desc: '约定 max 在折点处沿 b 侧的导数 (0, 1)' },
];

export function isTie(a, b) {
  if (!Number.isFinite(a) || !Number.isFinite(b)) return false;
  if (a === b) return true;
  return Math.abs(a - b) <= TIE_REL_EPS * Math.max(1, Math.abs(a), Math.abs(b));
}

// 数字格式化：课堂上避免 0.30000000000000004 这类噪声。
export function fmt(n, digits = 6) {
  if (n === null || n === undefined || Number.isNaN(n)) return 'NaN';
  if (n === Infinity) return '+∞';
  if (n === -Infinity) return '−∞';
  const abs = Math.abs(n);
  if (n === 0) return '0';
  if (abs >= 1e9 || abs < 1e-4) {
    return n.toExponential(4).replace('e+', 'e');
  }
  const rounded = Number(n.toFixed(digits));
  return String(rounded);
}

function opSymbol(type) {
  return NODE_TYPES[type]?.glyph ?? type;
}

// 计算单个算子的前向值；max 等值时附带 tie 信息（不替学生选导数）。
function evalOp(type, ins) {
  switch (type) {
    case 'add': return { value: ins[0] + ins[1] };
    case 'sub': return { value: ins[0] - ins[1] };
    case 'mul': return { value: ins[0] * ins[1] };
    case 'div': return { value: ins[0] / ins[1] };
    case 'square': return { value: ins[0] * ins[0] };
    case 'exp': return { value: Math.exp(ins[0]) };
    case 'max': {
      const [a, b] = ins;
      if (isTie(a, b)) return { value: a, tie: { a, b } };
      return { value: Math.max(a, b), branch: a > b ? 'left' : 'right' };
    }
    default:
      throw new Error(`未知算子 ${type}`);
  }
}

// 前向求值：返回 values（nodeId -> 数值）、fsteps（逐步轨迹）、tieEvents、errors。
export function evaluateForward(graph) {
  const order = topoOrder(graph); // 环会在这里抛 GraphError
  const values = {};
  const fsteps = [];
  const tieEvents = [];
  const errors = [];
  const stepByNode = new Map();

  order.forEach((nodeId, i) => {
    const node = getNode(graph, nodeId);
    const incoming = graph.edges
      .filter((e) => e.to === nodeId)
      .sort((a, b) => a.slot - b.slot);
    const slots = [];
    const ins = [];
    incoming.forEach((e) => {
      const from = getNode(graph, e.from);
      const v = values[e.from];
      ins[e.slot] = v;
      slots.push({
        slot: e.slot,
        edgeId: e.id,
        fromId: e.from,
        fromTag: from?.label || e.from,
        value: v,
      });
    });

    let value;
    let tie = null;
    let branch = null;
    let domainError = null;

    if (node.type === 'input') {
      value = Number(node.value);
      if (!Number.isFinite(value)) domainError = '输入数值不是有限数';
    } else {
      const arity = NODE_TYPES[node.type].arity;
      for (let s = 0; s < arity; s += 1) {
        if (ins[s] === undefined) {
          domainError = `第 ${s + 1} 个输入端口未连线`;
        }
      }
      if (!domainError) {
        if (node.type === 'div' && (ins[1] === 0 || !Number.isFinite(ins[1]))) {
          domainError = ins[1] === 0 ? '除数为 0，除法无定义' : '除数不是有限数';
        }
        const r = evalOp(node.type, ins);
        value = r.value;
        tie = r.tie ?? null;
        branch = r.branch ?? null;
        if (!Number.isFinite(value)) {
          domainError = node.type === 'exp'
            ? '指数结果溢出（e^x 超出浮点范围）'
            : `结果不是有限数（${fmt(value)}）`;
        }
      } else {
        value = NaN;
      }
    }

    values[nodeId] = value;

    const tag = node.label || nodeId;
    const opText = buildOpText(node.type, slots, tag);
    const subst = buildSubst(node.type, slots);
    const formula = node.type === 'input'
      ? `${tag} = ${fmt(value)}`
      : `${tag} = ${opText} = ${subst} = ${fmt(value)}`;

    const step = {
      kind: 'forward',
      i,
      phase: 'forward',
      nodeId,
      type: node.type,
      tag,
      typeName: NODE_TYPES[node.type].name,
      slots,
      value,
      formula,
      opText,
      subst,
      tie,
      branch,
      domainError,
      finite: Number.isFinite(value),
      hl: {
        nodes: [nodeId, ...slots.map((s) => s.fromId)],
        edges: slots.map((s) => s.edgeId),
      },
    };
    fsteps.push(step);
    stepByNode.set(nodeId, step);
    if (tie) tieEvents.push({ nodeId, tag, ...tie });
    if (domainError) errors.push({ nodeId, tag, message: domainError });
  });

  return { order, values, fsteps, tieEvents, errors, stepByNode };
}

function buildOpText(type, slots) {
  const t = NODE_TYPES[type];
  const nameOf = (s) => slots.find((x) => x.slot === s)?.fromTag ?? `端口${s + 1}`;
  switch (type) {
    case 'input': return '';
    case 'square': return `${nameOf(0)}²`;
    case 'exp': return `e^${nameOf(0)}`;
    case 'max': return `max(${nameOf(0)}, ${nameOf(1)})`;
    default: return `${nameOf(0)} ${t.glyph} ${nameOf(1)}`;
  }
}

function buildSubst(type, slots) {
  const v = (s) => fmt(slots.find((x) => x.slot === s)?.value);
  switch (type) {
    case 'input': return '';
    case 'square': return `${v(0)}²`;
    case 'exp': return `e^${v(0)}`;
    case 'max': return `max(${v(0)}, ${v(1)})`;
    case 'add': return `${v(0)} + ${v(1)}`;
    case 'sub': return `${v(0)} − ${v(1)}`;
    case 'mul': return `${v(0)} × ${v(1)}`;
    case 'div': return `${v(0)} ÷ ${v(1)}`;
    default: return '';
  }
}

// 计算某算子对各输入的局部偏导（数值 + 课堂表达式）。
// max 折点返回左右两套分支导数；主导数按 policy 选择并显式标注。
export function localDerivatives(type, ins, value, policy = 'average') {
  const g = (v) => ({ value: v, expr: fmt(v) });
  switch (type) {
    case 'add':
      return { grads: [{ value: 1, expr: '1' }, { value: 1, expr: '1' }] };
    case 'sub':
      return { grads: [{ value: 1, expr: '1' }, { value: -1, expr: '−1' }] };
    case 'mul':
      return {
        grads: [
          { value: ins[1], expr: `第二个输入 = ${fmt(ins[1])}` },
          { value: ins[0], expr: `第一个输入 = ${fmt(ins[0])}` },
        ],
      };
    case 'div': {
      const [a, b] = ins;
      return {
        grads: [
          { value: b === 0 ? NaN : 1 / b, expr: `1 / b = 1 / ${fmt(b)}` },
          { value: b === 0 ? NaN : -a / (b * b), expr: `−a / b² = −${fmt(a)} / ${fmt(b ** 2)}` },
        ],
        domainError: b === 0 ? '除数为 0，偏导无定义' : null,
      };
    }
    case 'square':
      return { grads: [{ value: 2 * ins[0], expr: `2a = 2 × ${fmt(ins[0])} = ${fmt(2 * ins[0])}` }] };
    case 'exp':
      return { grads: [{ value: value, expr: `e^a = ${fmt(value)}` }] };
    case 'max': {
      const [a, b] = ins;
      if (isTie(a, b)) {
        const tie = {
          a, b,
          left: { grads: [1, 0], desc: '左分支：max 取第一个输入 a' },
          right: { grads: [0, 1], desc: '右分支：max 取第二个输入 b' },
          policy,
          policyGrads: policy === 'left' ? [1, 0] : policy === 'right' ? [0, 1] : [0.5, 0.5],
        };
        return {
          grads: tie.policyGrads.map((v) => ({ value: v, expr: fmt(v) })),
          tie,
        };
      }
      if (a > b) {
        return {
          grads: [{ value: 1, expr: '1（a 较大，取左分支）' }, { value: 0, expr: '0（b 未被选中）' }],
          branch: 'left',
        };
      }
      return {
        grads: [{ value: 0, expr: '0（a 未被选中）' }, { value: 1, expr: '1（b 较大，取右分支）' }],
        branch: 'right',
      };
    }
    default:
      return { grads: [] };
  }
}

// 计算一次完整运行：前向轨迹 + 反向轨迹 + 最终伴随表。
// graph 会被深拷贝进 run.graph，保证运行版本不可变（节点改版后旧运行不受影响）。
export function computeRun(graph, opts = {}) {
  const policy = opts.tiePolicy || graph.tiePolicy || 'average';
  const runId = opts.id || uid('run');
  const forward = evaluateForward(graph);
  const { order, values, fsteps } = forward;

  // 输出权重种子：L = Σ w_k y_k，所以 ∂L/∂y_k = w_k。
  const seeds = graph.outputs.map((o) => ({
    nodeId: o.id,
    tag: getNode(graph, o.id)?.label || o.id,
    weight: Number(o.weight) || 0,
    value: values[o.id],
  }));
  const adj = {};
  for (const o of graph.outputs) {
    const w = Number(o.weight) || 0;
    adj[o.id] = (adj[o.id] ?? 0) + w;
  }

  const bsteps = [];
  for (let revIdx = 0; revIdx < order.length; revIdx += 1) {
    const nodeId = order[order.length - 1 - revIdx];
    const node = getNode(graph, nodeId);
    const fstep = fsteps.find((s) => s.nodeId === nodeId);
    const upstream = adj[nodeId] ?? 0;

    const incoming = graph.edges.filter((e) => e.to === nodeId).sort((a, b) => a.slot - b.slot);
    const ins = new Array(NODE_TYPES[node.type].arity).fill(undefined);
    incoming.forEach((e) => { ins[e.slot] = values[e.from]; });

    const deriv = node.type === 'input'
      ? { grads: [] }
      : localDerivatives(node.type, ins, values[nodeId], policy);

    const seedHere = graph.outputs.filter((o) => o.id === nodeId).map((o) => ({
      weight: Number(o.weight) || 0,
    }));

    const contributions = [];
    incoming.forEach((e) => {
      const d = deriv.grads[e.slot];
      const localGrad = d ? d.value : NaN;
      const add = Number.isFinite(upstream) && Number.isFinite(localGrad) ? upstream * localGrad : NaN;
      const before = adj[e.from] ?? 0;
      if (Number.isFinite(add)) adj[e.from] = before + add;
      const fromNode = getNode(graph, e.from);
      contributions.push({
        slot: e.slot,
        edgeId: e.id,
        fromId: e.from,
        fromTag: fromNode?.label || e.from,
        localExpr: d?.expr ?? '?',
        localGrad,
        upstream,
        add,
        accumulated: adj[e.from] ?? 0,
        priorAccumulated: before,
      });
    });

    // 折点分支的完整传播结果（无论当前策略是什么都展示）。
    let tieView = null;
    if (deriv.tie) {
      const t = deriv.tie;
      const branchContrib = (grads) => grads.map((gv, slot) => {
        const e = incoming.find((x) => x.slot === slot);
        const add = upstream * gv;
        return {
          slot,
          fromId: e?.from ?? null,
          fromTag: e ? (getNode(graph, e.from)?.label || e.from) : `端口${slot + 1}`,
          localGrad: gv,
          add,
        };
      });
      tieView = {
        a: t.a,
        b: t.b,
        policy,
        left: { desc: t.left.desc, grads: t.left.grads, contributions: branchContrib(t.left.grads) },
        right: { desc: t.right.desc, grads: t.right.grads, contributions: branchContrib(t.right.grads) },
        policyGrads: t.policyGrads,
        policyContributions: branchContrib(t.policyGrads),
      };
    }

    const sameFromGroups = groupContributionsByFrom(contributions);

    bsteps.push({
      kind: 'backward',
      phase: 'backward',
      i: revIdx,
      nodeId,
      type: node.type,
      tag: node.label || nodeId,
      typeName: NODE_TYPES[node.type].name,
      upstream,
      isOutput: seedHere.length > 0,
      seeds: seedHere,
      contributions,
      sameFromGroups,
      tie: tieView,
      domainError: deriv.domainError ?? fstep?.domainError ?? null,
      inactive: upstream === 0 && seedHere.length === 0,
      hl: {
        nodes: [nodeId, ...contributions.map((c) => c.fromId)],
        edges: contributions.map((c) => c.edgeId),
      },
    });
  }

  const L = graph.outputs.reduce((sum, o) => {
    const w = Number(o.weight) || 0;
    return sum + w * (values[o.id] ?? NaN);
  }, 0);

  return {
    id: runId,
    seq: opts.seq ?? 0,
    reason: opts.reason ?? '',
    createdAt: opts.createdAt ?? new Date().toISOString(),
    graphRev: graph.rev ?? 1,
    tiePolicy: policy,
    graph: cloneGraph(graph), // 不可变快照：旧运行永远保留旧图
    order,
    values,
    adjoints: { ...adj },
    fsteps,
    bsteps,
    seeds,
    tieEvents: forward.tieEvents.map((t) => ({ ...t, policy })),
    errors: forward.errors,
    L,
    // 版本失效信息由 Studio 在改版时回填
    superseded: false,
    invalidAt: null,
    invalidReason: null,
    supersededBy: null,
    supersedes: null,
  };
}

// 把一个反传步里指向同一上游节点的多条贡献归组（共享节点被多条边使用）。
function groupContributionsByFrom(contributions) {
  const groups = new Map();
  for (const c of contributions) {
    if (!groups.has(c.fromId)) groups.set(c.fromId, []);
    groups.get(c.fromId).push(c);
  }
  return [...groups.entries()].map(([fromId, list]) => ({
    fromId,
    fromTag: list[0].fromTag,
    count: list.length,
    sum: list.reduce((s, c) => s + (Number.isFinite(c.add) ? c.add : 0), 0),
    contributions: list,
  }));
}

// ---------- 中心差分对照（只检查可导点） ----------

// 用扰动后的输入重新前向求值，计算加权目标 L。
function weightedObjective(graph, inputId, delta) {
  const g = cloneGraph(graph);
  const node = getNode(g, inputId);
  if (!node || node.type !== 'input') throw new Error('差分目标必须是标量输入节点');
  node.value = Number(node.value) + delta;
  const f = evaluateForward(g);
  const L = g.outputs.reduce((sum, o) => sum + (Number(o.weight) || 0) * (f.values[o.id] ?? NaN), 0);
  return { L, values: f.values, errors: f.errors, tieEvents: f.tieEvents };
}

export function centralDifference(graph, inputId, h = DIFF_H) {
  const plus = weightedObjective(graph, inputId, h);
  const minus = weightedObjective(graph, inputId, -h);
  const cd = (plus.L - minus.L) / (2 * h);
  return { h, plusL: plus.L, minusL: minus.L, cd, plusErrors: plus.errors, minusErrors: minus.errors };
}

// 判断某个输入点对当前加权输出是否“可导、可做差分对照”。
// 规则（保守且教学明确）：
// - 输入值或目标 L 非有限（除零/溢出）→ 跳过；
// - 从该输入可达的某个 max 正处在折点，且该 max 又能到达某个权重非 0 的输出
//   → 分段函数不可导点，跳过并返回左右分支信息；
// - 路径上存在除零等定义域错误 → 跳过。
export function differentiabilityIssue(graph, values, inputId) {
  const input = getNode(graph, inputId);
  if (!input || input.type !== 'input') return { status: 'skip', reason: '目标不是标量输入' };
  if (!Number.isFinite(Number(input.value))) return { status: 'skip', reason: '输入值不是有限数' };

  const activeOutputs = graph.outputs.filter((o) => Number(o.weight) !== 0).map((o) => o.id);
  const feedsActiveOutput = (nodeId) => activeOutputs.some((o) => reaches(graph, nodeId, o));

  for (const node of graph.nodes) {
    if (node.type !== 'max') continue;
    if (!reaches(graph, inputId, node.id)) continue;
    if (!feedsActiveOutput(node.id)) continue;
    const incoming = graph.edges.filter((e) => e.to === node.id).sort((a, b) => a.slot - b.slot);
    const a = values[incoming[0]?.from];
    const b = values[incoming[1]?.from];
    if (isTie(a, b)) {
      return {
        status: 'skip',
        reason: `max 节点「${node.label || node.id}」的两个输入相等（${fmt(a)} = ${fmt(b)}），该点不可导`,
        tie: { nodeId: node.id, tag: node.label || node.id, a, b },
      };
    }
  }

  // 除零/溢出等定义域问题（只看该输入可达、且通向有效输出的节点）。
  for (const node of graph.nodes) {
    if (!reaches(graph, inputId, node.id) || !feedsActiveOutput(node.id)) continue;
    if (node.type === 'div') {
      const denEdge = graph.edges.find((e) => e.to === node.id && e.slot === 1);
      const den = denEdge ? values[denEdge.from] : undefined;
      if (den === 0 || !Number.isFinite(den)) {
        return { status: 'skip', reason: `除法节点「${node.label || node.id}」在该点除数为 0 或无定义` };
      }
    }
    if (!Number.isFinite(values[node.id])) {
      return { status: 'skip', reason: `节点「${node.label || node.id}」前向值非有限（${fmt(values[node.id])}）` };
    }
  }

  const L = graph.outputs.reduce((s, o) => s + (Number(o.weight) || 0) * (values[o.id] ?? NaN), 0);
  if (!Number.isFinite(L)) return { status: 'skip', reason: '加权目标 L 非有限，无法差分' };
  return null;
}

// 对单个输入做 AD 伴随 vs 中心差分对照。
// run 为该图版本的 computeRun 结果（提供 AD 伴随）。
export function diffCheckInput(run, inputId, h = DIFF_H) {
  const graph = run.graph;
  const issue = differentiabilityIssue(graph, run.values, inputId);
  const ad = run.adjoints[inputId] ?? 0;
  const input = getNode(graph, inputId);
  if (issue) {
    return {
      inputId,
      tag: input?.label || inputId,
      value: input?.value,
      status: 'skip',
      reason: issue.reason,
      tie: issue.tie ?? null,
      ad,
      cd: null,
      err: null,
      h,
    };
  }
  const d = centralDifference(graph, inputId, h);
  const err = Math.abs(d.cd - ad);
  const tol = DIFF_TOL + 1e-6 * Math.max(1, Math.abs(ad), Math.abs(d.cd));
  return {
    inputId,
    tag: input?.label || inputId,
    value: input?.value,
    status: err <= tol ? 'ok' : 'mismatch',
    ad,
    cd: d.cd,
    err,
    tol,
    h,
    plusL: d.plusL,
    minusL: d.minusL,
    formula: `[L(${fmt(Number(input.value))}+h) − L(${fmt(Number(input.value))}−h)] / (2h)`,
  };
}

// 批量校验：默认只查未标记为“常数”的输入；includeConstants 时全部检查。
export function diffCheckAll(run, { includeConstants = false } = {}) {
  return run.graph.nodes
    .filter((n) => n.type === 'input')
    .filter((n) => includeConstants || !n.constant)
    .map((n) => diffCheckInput(run, n.id));
}
