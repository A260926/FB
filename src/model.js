// 计算图数据模型：节点、有向边、输出权重，以及 DAG 拓扑校验。
// 该模块只描述结构，不做任何数值求导；浏览器与 Node 测试共用。

export const NODE_W = 150;
export const NODE_H = 72;

// type -> 节点元数据。arity 表示输入端口数（0 = 标量输入叶子）。
export const NODE_TYPES = {
  input:  { type: 'input',  name: '标量输入', glyph: 'x',   arity: 0, color: '#0284c7', tint: '#e0f2fe', desc: '一个可编辑的标量叶子，可作为变量或常数' },
  add:    { type: 'add',    name: '加法',     glyph: '+',   arity: 2, color: '#16a34a', tint: '#dcfce7', desc: 'a + b' },
  sub:    { type: 'sub',     name: '减法',     glyph: '−',   arity: 2, color: '#16a34a', tint: '#dcfce7', desc: 'a − b' },
  mul:    { type: 'mul',     name: '乘法',     glyph: '×',   arity: 2, color: '#16a34a', tint: '#dcfce7', desc: 'a × b' },
  div:    { type: 'div',     name: '除法',     glyph: '÷',   arity: 2, color: '#16a34a', tint: '#dcfce7', desc: 'a ÷ b（除数为 0 时无定义）' },
  square: { type: 'square',  name: '平方',     glyph: 'x²',  arity: 1, color: '#7c3aed', tint: '#ede9fe', desc: 'a²' },
  exp:    { type: 'exp',     name: '指数',     glyph: 'eˣ',  arity: 1, color: '#7c3aed', tint: '#ede9fe', desc: 'e^a' },
  max:    { type: 'max',     name: '最大值',   glyph: 'max', arity: 2, color: '#d97706', tint: '#fef3c7', desc: 'max(a, b)；两输入相等处不可导' },
};

export const PALETTE_TYPES = ['input', 'add', 'sub', 'mul', 'div', 'square', 'exp', 'max'];

let uidCounter = 0;
export function uid(prefix = 'id') {
  uidCounter += 1;
  return `${prefix}_${Date.now().toString(36)}_${uidCounter}_${Math.random().toString(36).slice(2, 6)}`;
}

export class GraphError extends Error {
  constructor(message, code = 'GRAPH_ERROR') {
    super(message);
    this.name = 'GraphError';
    this.code = code;
  }
}

export function createGraph() {
  return { rev: 1, nodes: [], edges: [], outputs: [] };
}

export function cloneGraph(graph) {
  return JSON.parse(JSON.stringify(graph));
}

export function getNode(graph, id) {
  return graph.nodes.find((n) => n.id === id) ?? null;
}

export function getEdge(graph, id) {
  return graph.edges.find((e) => e.id === id) ?? null;
}

// 按端口槽位返回某节点的入边（slot 0 / 1 …）。
export function edgesInto(graph, nodeId) {
  return graph.edges
    .filter((e) => e.to === nodeId)
    .sort((a, b) => a.slot - b.slot || (a.id < b.id ? -1 : 1));
}

export function edgeForSlot(graph, nodeId, slot) {
  return graph.edges.find((e) => e.to === nodeId && e.slot === slot) ?? null;
}

export function defaultLabel(graph, type) {
  const countOf = (t) => graph.nodes.filter((n) => n.type === t).length;
  if (type === 'input') {
    const n = countOf('input') + 1;
    return n === 1 ? 'x' : `x${n}`;
  }
  const n = graph.nodes.length + 1;
  const glyph = NODE_TYPES[type].glyph;
  return `${glyph}${n}`;
}

// 添加节点。pos = {x,y} 为节点左上角的 SVG 用户坐标。
export function addNode(graph, type, opts = {}) {
  if (!NODE_TYPES[type]) throw new GraphError(`未知节点类型：${type}`);
  const arity = NODE_TYPES[type].arity;
  const n = graph.nodes.length;
  const node = {
    id: opts.id || uid('n'),
    type,
    label: opts.label ?? defaultLabel(graph, type),
    value: type === 'input' ? Number(opts.value ?? 1) : 0,
    constant: type === 'input' ? Boolean(opts.constant) : false,
    x: opts.x ?? 80 + (n % 5) * 40,
    y: opts.y ?? 120 + (n % 4) * 90,
  };
  graph.nodes.push(node);
  return node;
}

export function removeNode(graph, nodeId) {
  const idx = graph.nodes.findIndex((n) => n.id === nodeId);
  if (idx === -1) return null;
  const [removed] = graph.nodes.splice(idx, 1);
  const removedEdges = graph.edges.filter((e) => e.from === nodeId || e.to === nodeId);
  graph.edges = graph.edges.filter((e) => e.from !== nodeId && e.to !== nodeId);
  graph.outputs = graph.outputs.filter((o) => o.id !== nodeId);
  return { node: removed, removedEdges };
}

// 判断有向边 from -> to 之外，是否已存在 to -> from 的路径（用于环检测）。
export function reaches(graph, fromId, toId) {
  if (fromId === toId) return true;
  const adj = new Map();
  for (const e of graph.edges) {
    if (!adj.has(e.from)) adj.set(e.from, []);
    adj.get(e.from).push(e.to);
  }
  const stack = [fromId];
  const seen = new Set();
  while (stack.length) {
    const cur = stack.pop();
    if (cur === toId) return true;
    if (seen.has(cur)) continue;
    seen.add(cur);
    for (const next of adj.get(cur) ?? []) stack.push(next);
  }
  return false;
}

// 连接 from 的输出端口到 to 的第 slot 个输入端口。
// 同一 (to, slot) 已有边时替换旧边（符合“一个输入口只接一条线”）。
export function addEdge(graph, { from, to, slot = 0, id } = {}) {
  const src = getNode(graph, from);
  const dst = getNode(graph, to);
  if (!src) throw new GraphError('连线起点节点不存在');
  if (!dst) throw new GraphError('连线终点节点不存在');
  const arity = NODE_TYPES[dst.type].arity;
  if (arity === 0) throw new GraphError('标量输入节点没有输入端口');
  if (!Number.isInteger(slot) || slot < 0 || slot >= arity) {
    throw new GraphError(`端口槽位非法：${slot}`);
  }
  if (from === to) throw new GraphError('不能把节点连到自身（会形成环）');
  if (reaches(graph, to, from)) {
    throw new GraphError('该连线会形成有向环，计算图必须是 DAG');
  }
  const existing = edgeForSlot(graph, to, slot);
  if (existing && existing.from === from) return { edge: existing, replaced: null };
  let replaced = null;
  if (existing) {
    replaced = existing;
    graph.edges = graph.edges.filter((e) => e.id !== existing.id);
  }
  const edge = { id: id || uid('e'), from, to, slot };
  graph.edges.push(edge);
  return { edge, replaced };
}

export function removeEdge(graph, edgeId) {
  const idx = graph.edges.findIndex((e) => e.id === edgeId);
  if (idx === -1) return null;
  const [removed] = graph.edges.splice(idx, 1);
  return removed;
}

export function setInputValue(graph, nodeId, value) {
  const node = getNode(graph, nodeId);
  if (!node || node.type !== 'input') throw new GraphError('只有标量输入节点可以设置数值');
  const v = Number(value);
  if (!Number.isFinite(v)) throw new GraphError('输入必须是有限数值');
  node.value = v;
  return node;
}

export function setNodeLabel(graph, nodeId, label) {
  const node = getNode(graph, nodeId);
  if (!node) throw new GraphError('节点不存在');
  node.label = String(label ?? '').slice(0, 24);
  return node;
}

export function setInputConstant(graph, nodeId, constant) {
  const node = getNode(graph, nodeId);
  if (!node || node.type !== 'input') throw new GraphError('只有标量输入节点可以标记常数');
  node.constant = Boolean(constant);
  return node;
}

export function addOutput(graph, nodeId, weight = 1) {
  const node = getNode(graph, nodeId);
  if (!node) throw new GraphError('输出节点不存在');
  const w = Number(weight);
  if (!Number.isFinite(w)) throw new GraphError('输出权重必须是有限数值');
  const existing = graph.outputs.find((o) => o.id === nodeId);
  if (existing) {
    existing.weight = w;
    return existing;
  }
  const out = { id: nodeId, weight: w };
  graph.outputs.push(out);
  return out;
}

export function removeOutput(graph, nodeId) {
  graph.outputs = graph.outputs.filter((o) => o.id !== nodeId);
}

export function setOutputWeight(graph, nodeId, weight) {
  const out = graph.outputs.find((o) => o.id === nodeId);
  if (!out) throw new GraphError('该节点不是输出');
  const w = Number(weight);
  if (!Number.isFinite(w)) throw new GraphError('输出权重必须是有限数值');
  out.weight = w;
  return out;
}

// Kahn 拓扑排序；节点按创建顺序（nodes 数组顺序）作为并列时的稳定次序。
// 返回节点 id 数组；存在环时抛出 GraphError。
export function topoOrder(graph) {
  const indeg = new Map(graph.nodes.map((n) => [n.id, 0]));
  const adj = new Map(graph.nodes.map((n) => [n.id, []]));
  for (const e of graph.edges) {
    if (!indeg.has(e.from) || !indeg.has(e.to)) {
      throw new GraphError(`边 ${e.id} 引用了不存在的节点`);
    }
    indeg.set(e.to, indeg.get(e.to) + 1);
    adj.get(e.from).push(e.to);
  }
  const ready = graph.nodes.filter((n) => indeg.get(n.id) === 0).map((n) => n.id);
  const order = [];
  while (ready.length) {
    const id = ready.shift();
    order.push(id);
    for (const next of adj.get(id)) {
      indeg.set(next, indeg.get(next) - 1);
      if (indeg.get(next) === 0) ready.push(next);
    }
  }
  if (order.length !== graph.nodes.length) {
    const cyclic = graph.nodes.filter((n) => !order.includes(n.id)).map((n) => n.label || n.id);
    throw new GraphError(`图中存在有向环，无法传播；涉及节点：${cyclic.join('、')}`, 'CYCLE');
  }
  return order;
}

// 几何辅助：节点左上角 (x,y)，尺寸 NODE_W × NODE_H。
export function inputPortOffsetY(node, slot) {
  const arity = NODE_TYPES[node.type].arity;
  if (arity <= 1) return NODE_H / 2;
  return NODE_H / 2 + (slot === 0 ? -15 : 15);
}

export function outputPortPos(node) {
  return { x: node.x + NODE_W, y: node.y + NODE_H / 2 };
}

export function inputPortPos(node, slot) {
  return { x: node.x, y: node.y + inputPortOffsetY(node, slot) };
}

// 边的三次贝塞尔路径与终点切线方向（用于画箭头）。
export function edgePath(graph, edge) {
  const from = getNode(graph, edge.from);
  const to = getNode(graph, edge.to);
  if (!from || !to) return null;
  const p1 = outputPortPos(from);
  const p2 = inputPortPos(to, edge.slot);
  const dx = Math.max(42, Math.abs(p2.x - p1.x) * 0.55);
  return {
    d: `M ${p1.x.toFixed(2)} ${p1.y.toFixed(2)} C ${(p1.x + dx).toFixed(2)} ${p1.y.toFixed(2)}, ${(p2.x - dx).toFixed(2)} ${p2.y.toFixed(2)}, ${p2.x.toFixed(2)} ${p2.y.toFixed(2)}`,
    end: p2,
    arrowTip: { x: p2.x - 7, y: p2.y },
    arrowBase: { x: p2.x - 17, y: p2.y },
  };
}

export function graphStats(graph) {
  return {
    nodes: graph.nodes.length,
    edges: graph.edges.length,
    outputs: graph.outputs.length,
    inputs: graph.nodes.filter((n) => n.type === 'input').length,
  };
}
