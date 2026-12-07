// 定向组合纽结图：校验、扭数、括号多项式、归一化与逐状态分解。
// 仅使用 Node 内置能力与普通 JS（BigInt 精确整数），不依赖任何第三方包。

// 端口固定方位：0 北、1 东、2 南、3 西，绕点顺时针。
export const PORT_COORDS = [
  { x: 0, y: 1 },
  { x: 1, y: 0 },
  { x: 0, y: -1 },
  { x: -1, y: 0 },
];
export const OPP = (p) => (p + 2) % 4;
const SIGMA = (p) => (p + 1) % 4;
const PORTS = [0, 1, 2, 3];

export const DELTA = [
  { exponent: -2, coefficient: '-1' },
  { exponent: 2, coefficient: '-1' },
];

// ---------- 多项式（指数 -> BigInt 系数） ----------

function deltaPow(k) {
  // δ = -A^2 - A^-2 = -(A^2 + A^-2)
  // δ^k = Σ_j (-1)^k C(k,j) A^(4j-2k)
  const terms = new Map();
  let binom = 1n;
  const sign = k % 2 === 0 ? 1n : -1n;
  for (let j = 0; j <= k; j++) {
    if (j > 0) binom = (binom * BigInt(k - j + 1)) / BigInt(j);
    const exponent = 4 * j - 2 * k;
    terms.set(exponent, (terms.get(exponent) ?? 0n) + sign * binom);
  }
  return mapToPoly(terms);
}

function mapToPoly(map) {
  return [...map.entries()]
    .filter(([, c]) => c !== 0n)
    .sort((a, b) => a[0] - b[0])
    .map(([exponent, coefficient]) => ({ exponent, coefficient: coefficient.toString() }));
}

function polyToMap(poly) {
  const map = new Map();
  for (const { exponent, coefficient } of poly) {
    map.set(exponent, (map.get(exponent) ?? 0n) + BigInt(coefficient));
  }
  return map;
}

function mergePolys(polys) {
  const map = new Map();
  for (const poly of polys) {
    for (const { exponent, coefficient } of poly) {
      map.set(exponent, (map.get(exponent) ?? 0n) + BigInt(coefficient));
    }
  }
  return mapToPoly(map);
}

function shiftPoly(poly, shift, factorSign) {
  const map = polyToMap(poly);
  const out = new Map();
  for (const [exponent, coeff] of map) {
    out.set(exponent + shift, coeff * factorSign);
  }
  return mapToPoly(out);
}

export function polyToString(poly) {
  if (!poly.length) return '0';
  return poly
    .map(({ exponent, coefficient }, i) => {
      const c = BigInt(coefficient);
      const sign = c < 0n ? (i === 0 ? '-' : ' - ') : i === 0 ? '' : ' + ';
      const abs = c < 0n ? -c : c;
      let term;
      if (exponent === 0) term = abs.toString();
      else if (exponent === 1) term = `${abs.toString()}A`;
      else term = `${abs.toString()}A^${exponent}`;
      return sign + term;
    })
    .join('');
}

// Jones 形式换元说明（不做数值计算、不舍入指数）。
export function jonesSubstitution(poly) {
  return poly.map(({ exponent, coefficient }) => ({
    exponent: -exponent / 4, // 可能是分数指数，仅作展示
    coefficient,
  }));
}

// ---------- 校验 ----------

function isInt(v) {
  return typeof v === 'number' && Number.isInteger(v);
}

function asciiNonEmpty(s) {
  return typeof s === 'string' && s.length > 0 && /^[\x00-\x7F]+$/.test(s);
}

function validate(input) {
  const errors = [];
  if (input === null || typeof input !== 'object' || Array.isArray(input)) {
    return { errors: ['输入必须是对象'] };
  }
  const { crossings, edges, freeLoops } = input;
  if (!Array.isArray(crossings) || crossings.length > 10) {
    errors.push('crossings 必须是长度 0..10 的数组');
    return { errors };
  }
  if (!isInt(freeLoops) || freeLoops < 0 || freeLoops > 4) {
    errors.push('freeLoops 必须是 0..4 的整数');
  }
  const n = crossings.length;
  if (n === 0 && (freeLoops ?? 0) < 1) {
    errors.push('没有交叉点时 freeLoops 必须至少为 1（图至少含一个分量）');
  }

  const crossingById = new Map();
  for (let i = 0; i < n; i++) {
    const c = crossings[i];
    if (c === null || typeof c !== 'object' || Array.isArray(c)) {
      errors.push(`crossings[${i}] 必须是对象`);
      continue;
    }
    if (!asciiNonEmpty(c.id)) errors.push(`crossings[${i}].id 必须是非空 ASCII 字符串`);
    else if (crossingById.has(c.id)) errors.push(`交叉点 id 重复: ${c.id}`);
    else crossingById.set(c.id, c);
    if (c.over !== 0 && c.over !== 1) errors.push(`交叉点 ${c.id ?? i} 的 over 必须是 0 或 1`);
    if (
      !Array.isArray(c.incoming) ||
      c.incoming.length !== 2 ||
      !c.incoming.every((p) => isInt(p) && PORTS.includes(p)) ||
      c.incoming[0] === c.incoming[1] ||
      c.incoming.filter((p) => p % 2 === 0).length !== 1
    ) {
      errors.push(`交叉点 ${c.id ?? i} 的 incoming 必须是两个不同端口，且一偶一奇`);
    }
  }

  // 边与端口占用
  const occupancy = new Map(); // id:p -> 次数
  const portKey = (id, p) => `${id}:${p}`;
  if (!Array.isArray(edges)) {
    errors.push('edges 必须是数组');
  } else if (crossingById.size === n) {
    edges.forEach((e, idx) => {
      if (
        !Array.isArray(e) ||
        e.length !== 2 ||
        !e.every((pt) => Array.isArray(pt) && pt.length === 2 && asciiNonEmpty(pt[0]) && isInt(pt[1]))
      ) {
        errors.push(`边 #${idx} 必须是两个 [id, port] 端点`);
        return;
      }
      const [[id1, p1], [id2, p2]] = e;
      if (!crossingById.has(id1) || !crossingById.has(id2)) {
        errors.push(`边 #${idx} 引用了未知交叉点: ${!crossingById.has(id1) ? id1 : id2}`);
        return;
      }
      if (!PORTS.includes(p1) || !PORTS.includes(p2)) {
        errors.push(`边 #${idx} 的端口必须在 0..3 内`);
        return;
      }
      if (id1 === id2 && p1 === p2) {
        errors.push(`边 #${idx} 不能把端口 ${id1}/${p1} 连到它自己`);
      }
      occupancy.set(portKey(id1, p1), (occupancy.get(portKey(id1, p1)) ?? 0) + 1);
      occupancy.set(portKey(id2, p2), (occupancy.get(portKey(id2, p2)) ?? 0) + 1);
    });

    for (const c of crossingById.values()) {
      for (const p of PORTS) {
        const count = occupancy.get(portKey(c.id, p)) ?? 0;
        if (count === 0) errors.push(`端口 ${c.id}/${p} 未被任何边连接`);
        else if (count > 1) errors.push(`端口 ${c.id}/${p} 被 ${count} 条边重复占用`);
      }
    }

    // 方向连续性：每条边恰好一端是 incoming
    if (errors.length === 0 || occupancy.size === 4 * n) {
      edges.forEach((e, idx) => {
        const [[id1, p1], [id2, p2]] = e;
        const c1 = crossingById.get(id1);
        const c2 = crossingById.get(id2);
        const in1 = Array.isArray(c1?.incoming) && c1.incoming.includes(p1);
        const in2 = Array.isArray(c2?.incoming) && c2.incoming.includes(p2);
        if (in1 === in2) {
          errors.push(`边 #${idx} 方向不连续：必须恰好连接一个 incoming 端口与一个离开端口`);
        }
      });
    }
  }

  return { errors, crossingById };
}

// ---------- 置换工具 ----------

function buildAlpha(graph) {
  const alpha = new Map();
  for (const [[id1, p1], [id2, p2]] of graph.edges) {
    alpha.set(`${id1}:${p1}`, { id: id2, p: p2 });
    alpha.set(`${id2}:${p2}`, { id: id1, p: p1 });
  }
  return alpha;
}

const keyOf = (id, p) => `${id}:${p}`;

function countCycles(keys, stepFn) {
  const seen = new Set();
  let cycles = 0;
  for (const start of keys) {
    if (seen.has(start)) continue;
    cycles++;
    let cur = start;
    while (!seen.has(cur)) {
      seen.add(cur);
      cur = stepFn(cur);
    }
  }
  return cycles;
}

// 平面性：每个底层连通分量上 F = 置换 σ∘α 的循环数，须 V-E+F=2。
function checkPlanarity(graph, crossingById, errors) {
  const parent = new Map([...crossingById.keys()].map((id) => [id, id]));
  const find = (x) => {
    while (parent.get(x) !== x) {
      parent.set(x, parent.get(parent.get(x)));
      x = parent.get(x);
    }
    return x;
  };
  for (const [[id1], [id2]] of graph.edges) {
    const r1 = find(id1);
    const r2 = find(id2);
    if (r1 !== r2) parent.set(r1, r2);
  }
  const alpha = buildAlpha(graph);
  const groups = new Map();
  for (const id of crossingById.keys()) {
    const root = find(id);
    if (!groups.has(root)) groups.set(root, new Set());
    groups.get(root).add(id);
  }
  for (const ids of groups.values()) {
    const keys = [];
    for (const id of ids) for (const p of PORTS) keys.push(keyOf(id, p));
    const step = (k) => {
      const [id, pStr] = k.split(':');
      const via = alpha.get(k); // α 先作用
      return keyOf(via.id, SIGMA(via.p)); // 再作用 σ
    };
    const F = countCycles(keys, step);
    const V = ids.size;
    const E = 2 * V;
    const euler = V - E + F;
    if (euler !== 2) {
      errors.push(
        `旋转系统非平面：连通分量 {${[...ids].join(', ')}} 的 V-E+F=${V}-${E}+${F}=${euler} ≠ 2（亏格大于 0 的组合图不能当作平面纽结图）`,
      );
    }
  }
}

// ---------- 扭数 ----------

function crossingSign(c) {
  const evenIn = c.incoming.find((p) => p % 2 === 0);
  const oddIn = c.incoming.find((p) => p % 2 === 1);
  const upperIn = c.over === 0 ? evenIn : oddIn;
  const lowerIn = c.over === 0 ? oddIn : evenIn;
  const vec = (inPort) => {
    const a = PORT_COORDS[inPort];
    const b = PORT_COORDS[OPP(inPort)];
    return { x: b.x - a.x, y: b.y - a.y };
  };
  const u = vec(upperIn);
  const v = vec(lowerIn);
  const det = u.x * v.y - u.y * v.x; // 正交向量，不会为 0
  return det > 0 ? 1 : -1;
}

// ---------- 平滑 ----------

export function smoothingPairs(crossing, choice) {
  // over=0：A=(01)(23)，B=(03)(12)；over=1 交换 A/B。
  const tableA = [
    [0, 1],
    [2, 3],
  ];
  const tableB = [
    [0, 3],
    [1, 2],
  ];
  let pairs;
  if (crossing.over === 0) pairs = choice === 'A' ? tableA : tableB;
  else pairs = choice === 'A' ? tableB : tableA;
  return pairs;
}

// 在“边段”上追踪循环：每条 edge 是一段，点内配对（平滑或原绳股）把边段
// 首尾相接。边段图每个顶点度 2，连通分量即几何闭环，每个环只数一次。
// pairingOf(crossingId, port) 返回同交叉内配对端口。
function traceEdgeCycles(graph, portPairFn) {
  const portOwner = new Map(); // id:p -> {edge, end}
  graph.edges.forEach((e, edgeIdx) => {
    e.forEach((pt, end) => portOwner.set(keyOf(pt[0], pt[1]), { edge: edgeIdx, end }));
  });
  const edgeCount = graph.edges.length;
  const seen = new Array(edgeCount).fill(false);
  const cycles = [];
  for (let start = 0; start < edgeCount; start++) {
    if (seen[start]) continue;
    const edgePath = [];
    const portPath = [];
    let edgeIdx = start;
    let end = 0; // 从该边的第 0 端进入
    while (!seen[edgeIdx]) {
      seen[edgeIdx] = true;
      const [id, p] = graph.edges[edgeIdx][end];
      edgePath.push(edgeIdx);
      portPath.push(keyOf(id, p));
      const q = portPairFn(id, p); // 点内配对到另一端口
      const next = portOwner.get(keyOf(id, q));
      edgeIdx = next.edge;
      end = 1 - next.end; // 从邻接边的另一端继续
    }
    cycles.push({ edges: edgePath, ports: portPath });
  }
  return cycles;
}

// 追踪某个平滑态的闭环（返回边段/端口序列，供界面沿环高亮）。
export function traceStateLoops(graph, choices) {
  const byId = new Map(graph.crossings.map((c) => [c.id, c]));
  const sortedIds = [...byId.keys()].sort();
  const choiceById = new Map(sortedIds.map((id, i) => [id, choices[i]]));
  const smoothIndex = new Map();
  for (const c of graph.crossings) {
    for (const [p, q] of smoothingPairs(c, choiceById.get(c.id))) {
      smoothIndex.set(keyOf(c.id, p), q);
      smoothIndex.set(keyOf(c.id, q), p);
    }
  }
  const cycles = traceEdgeCycles(graph, (id, p) => smoothIndex.get(keyOf(id, p)));
  return { cycles, freeLoops: graph.freeLoops ?? 0 };
}

// 定向分量（原绳股方向）：点内走对侧端口 0↔2、1↔3，再接边。
export function directedComponents(graph) {
  const cycles = traceEdgeCycles(graph, (_id, p) => OPP(p));
  return cycles.map((cycle) => ({
    edges: cycle.edges,
    ports: cycle.ports,
    crossingIds: [...new Set(cycle.ports.map((k) => k.split(':')[0]))].sort(),
  }));
}

// 反转整条分量方向：该分量经过的每个交叉点，两条股的 incoming 同时换到对侧。
export function reverseComponent(graph, componentIndex) {
  const comps = directedComponents(graph);
  const target = comps[componentIndex];
  if (!target) throw new Error(`分量下标越界: ${componentIndex}`);
  const touched = new Set(target.crossingIds);
  const crossings = graph.crossings.map((c) =>
    touched.has(c.id) ? { ...c, incoming: c.incoming.map(OPP) } : { ...c },
  );
  return {
    crossings,
    edges: graph.edges.map((e) => e.map((pt) => [...pt])),
    freeLoops: graph.freeLoops ?? 0,
  };
}

// 规范化拓扑（忽略画布坐标），用于服务端版本绑定与比对。
export function canonicalTopology(graph) {
  const crossings = [...graph.crossings]
    .map((c) => ({ id: c.id, over: c.over, incoming: [...c.incoming].sort() }))
    .sort((a, b) => (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
  const edges = graph.edges
    .map((e) => {
      const norm = e.map((pt) => [pt[0], pt[1]]);
      norm.sort((a, b) => (a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : a[1] - b[1]));
      return norm;
    })
    .sort((a, b) => JSON.stringify(a).localeCompare(JSON.stringify(b)));
  return JSON.stringify({ crossings, edges, freeLoops: graph.freeLoops ?? 0 });
}

// ---------- 主入口 ----------

export function analyzeKnot(input) {
  let graph;
  try {
    graph = structuredClone(input);
  } catch {
    return { status: 'invalid', writhe: null, bracket: null, normalized: null, states: [], errors: ['输入无法克隆，包含不可序列化数据'] };
  }
  const { errors: baseErrors, crossingById } = validate(graph);
  const errors = [...baseErrors];

  if (errors.length === 0 && graph.crossings.length > 0) {
    checkPlanarity(graph, crossingById, errors);
  }
  if (errors.length > 0) {
    return { status: 'invalid', writhe: null, bracket: null, normalized: null, states: [], errors };
  }

  const n = graph.crossings.length;
  const sorted = [...graph.crossings].sort((a, b) => (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
  const writhe = n === 0 ? 0 : sorted.reduce((sum, c) => sum + crossingSign(c), 0);

  const states = [];
  const total = 2 ** n;
  for (let mask = 0; mask < total; mask++) {
    const choices = sorted.map((_, i) => ((mask >> (n - 1 - i)) & 1) === 1 ? 'B' : 'A');
    const aCount = choices.filter((x) => x === 'A').length;
    const bCount = n - aCount;
    let loops;
    if (n === 0) {
      loops = graph.freeLoops;
    } else {
      const { cycles } = traceStateLoops(graph, choices);
      loops = cycles.length + (graph.freeLoops ?? 0);
    }
    const deltaPart = deltaPow(loops - 1);
    const contribution = shiftPoly(deltaPart, aCount - bCount, 1n);
    states.push({ choices, loops, aCount, bCount, contribution });
  }

  const bracket = mergePolys(states.map((s) => s.contribution));
  // F(A) = (-A^3)^(-w) · <D>；(-A^3)^k = (-1)^k A^(3k)，k=-w。
  const k = -writhe;
  const factorSign = k % 2 === 0 ? 1n : -1n;
  const normalized = shiftPoly(bracket, 3 * k, factorSign);

  return { status: 'ok', writhe, bracket, normalized, states, errors: [] };
}
