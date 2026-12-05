/*!
 * StereoLab 核心逻辑（无 DOM 依赖，可同时用于浏览器 <script> 与 Node 测试）。
 *
 * 约定（页面“优先级规则”栏同样列明）：
 *  1. 中心碳固定连四个取代基槽位 slot 0..3，槽位与正四面体四个顶点 TETRA[i] 一一对应；
 *  2. 每个取代基是一棵带键序（1/2/3）的无环分子图，rootId 是与中心碳相连的根原子；
 *  3. 优先级按“从中心向外逐层展开的原子序数”比较（见 ligandTrace / compareKeys）；
 *  4. R/S 由四个优先级基团的几何位置按教科书投影法判定（见 chiralityFromPositions）；
 *  5. 相机/整体旋转只作用于渲染，绝不进入本模块；交换两个槽位的图内容是奇置换，翻转奇偶。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else root.StereoCore = factory();
})(typeof self !== 'undefined' ? self : (typeof globalThis !== 'undefined' ? globalThis : this), function () {
  'use strict';

  /* ---------------- 元素表（非同位素；Z 为原子序数） ---------------- */

  const ELEMENTS = {
    H:  { z: 1,  name: '氢', color: '#f1f3f5', text: '#343a40', radius2d: 13, radius3d: 0.30 },
    C:  { z: 6,  name: '碳', color: '#41454f', text: '#ffffff', radius2d: 17, radius3d: 0.52 },
    N:  { z: 7,  name: '氮', color: '#4c6ef5', text: '#ffffff', radius2d: 17, radius3d: 0.50 },
    O:  { z: 8,  name: '氧', color: '#e03131', text: '#ffffff', radius2d: 17, radius3d: 0.48 },
    F:  { z: 9,  name: '氟', color: '#37b24d', text: '#ffffff', radius2d: 16, radius3d: 0.44 },
    P:  { z: 15, name: '磷', color: '#f08c00', text: '#ffffff', radius2d: 19, radius3d: 0.60 },
    S:  { z: 16, name: '硫', color: '#f5d442', text: '#4a3b00', radius2d: 19, radius3d: 0.58 },
    Cl: { z: 17, name: '氯', color: '#2f9e44', text: '#ffffff', radius2d: 19, radius3d: 0.56 },
    Br: { z: 35, name: '溴', color: '#9c4a22', text: '#ffffff', radius2d: 20, radius3d: 0.62 },
    I:  { z: 53, name: '碘', color: '#7048e8', text: '#ffffff', radius2d: 21, radius3d: 0.68 }
  };
  const ELEMENT_LIST = ['H', 'C', 'N', 'O', 'F', 'P', 'S', 'Cl', 'Br', 'I'];

  // 优先级徽章配色（1 最高 → 4 最低）
  const RANK_COLORS = ['#d6336c', '#e8590c', '#1c7ed6', '#868e96'];

  /* ---------------- 四面体几何 ---------------- */
  // 正四面体的四个顶点（两两夹角约 109.47°），slot i 固定使用 TETRA[i]。
  const TETRA = [
    [ 1,  1,  1],
    [ 1, -1, -1],
    [-1,  1, -1],
    [-1, -1,  1]
  ];
  const ANCHOR_LENGTH = 1.55; // 中心碳→取代基根的渲染长度（逻辑坐标仅用方向，长度不影响奇偶）

  const vadd = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
  const vsub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
  const vscale = (a, s) => [a[0] * s, a[1] * s, a[2] * s];
  const vdot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  const vcross = (a, b) => [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0]
  ];
  function vnorm(a) {
    const l = Math.hypot(a[0], a[1], a[2]) || 1;
    return [a[0] / l, a[1] / l, a[2] / l];
  }
  // Rodrigues 旋转（测试用：验证真旋转不改变 R/S）
  function rotateVec3(v, axis, angle) {
    const k = vnorm(axis);
    const c = Math.cos(angle), s = Math.sin(angle);
    const kv = vcross(k, v), kd = vdot(k, v);
    return [
      v[0] * c + kv[0] * s + k[0] * kd * (1 - c),
      v[1] * c + kv[1] * s + k[1] * kd * (1 - c),
      v[2] * c + kv[2] * s + k[2] * kd * (1 - c)
    ];
  }
  function reflectX(v) { return [-v[0], v[1], v[2]]; }

  /**
   * 由优先级 1..4 基团的位置判定 R/S。
   * 教科书规则：把最低优先基团 p4 指向远离观察者的方向，从观察者一侧看 1→2→3：
   *   顺时针 = R，逆时针 = S。
   * 实现：观察者位于 -p4 方向，视线前向 f = normalize(p4)；
   * 构造屏幕基 (right, up)，计算投影三角形有向面积 O：O<0 为顺时针。
   * 该函数只依赖坐标的定向，与任何相机/渲染矩阵无关。
   */
  function chiralityFromPositions(p1, p2, p3, p4) {
    const f = vnorm(p4);
    let up0 = [0, 1, 0];
    if (Math.abs(vdot(f, up0)) > 0.999) up0 = [0, 0, 1];
    const right = vnorm(vcross(f, up0));
    const up = vcross(right, f); // 保证 right×up = -f（屏幕坐标系）
    const sx = (p) => vdot(p, right);
    const sy = (p) => vdot(p, up);
    const O = (sx(p2) - sx(p1)) * (sy(p3) - sy(p1)) - (sy(p2) - sy(p1)) * (sx(p3) - sx(p1));
    return { orientation: O, label: O < 0 ? 'R' : 'S' };
  }

  /* ---------------- 状态与图操作（全部是普通 JSON 数据 + 稳定 ID） ---------------- */

  const SCHEMA = 'stereo-practice/1';

  function createState() {
    return {
      schema: SCHEMA,
      seq: 0,
      center: { id: 'center', element: 'C' },
      slots: [0, 1, 2, 3].map((i) => ({
        id: 'slot-' + i,
        nick: '',
        graph: { rootId: null, atoms: [], bonds: [] }
      }))
    };
  }
  function cloneState(s) { return JSON.parse(JSON.stringify(s)); }

  function nextAtomId(state) { state.seq += 1; return 'a' + state.seq; }
  function nextBondId(state) { state.seq += 1; return 'b' + state.seq; }

  function findAtom(graph, id) { return graph.atoms.find((a) => a.id === id) || null; }
  function findBond(graph, id) { return graph.bonds.find((b) => b.id === id) || null; }

  /**
   * 向槽位添加原子。parentId 为 null 时作为该取代基的根原子（与中心碳相连）。
   * 返回新原子 id。所有 id 来自状态内单调计数器，快照撤销时原样恢复。
   */
  function addAtom(state, slotIndex, element, parentId, order) {
    if (!ELEMENTS[element]) throw new Error('未知元素：' + element);
    const slot = state.slots[slotIndex];
    if (!slot) throw new Error('槽位不存在：' + slotIndex);
    const graph = slot.graph;
    const id = nextAtomId(state);
    graph.atoms.push({ id, element });
    if (parentId == null) {
      if (graph.rootId != null) throw new Error('该槽位已有根原子');
      graph.rootId = id;
    } else {
      if (!findAtom(graph, parentId)) throw new Error('父原子不存在：' + parentId);
      const bid = nextBondId(state);
      graph.bonds.push({ id: bid, a: parentId, b: id, order: order || 1 });
    }
    return id;
  }
  const addChildAtom = addAtom; // 语义别名

  function setAtomElement(state, slotIndex, atomId, element) {
    if (!ELEMENTS[element]) throw new Error('未知元素：' + element);
    const atom = findAtom(state.slots[slotIndex].graph, atomId);
    if (!atom) throw new Error('原子不存在');
    atom.element = element;
    return atom;
  }

  function setBondOrder(state, slotIndex, bondId, order) {
    order = Number(order);
    if (![1, 2, 3].includes(order)) throw new Error('键级只能是 1/2/3');
    const bond = findBond(state.slots[slotIndex].graph, bondId);
    if (!bond) throw new Error('键不存在');
    bond.order = order;
    return bond;
  }

  /** 取某原子与其父节点之间的键（根原子返回 null；根与中心碳固定为单键）。 */
  function parentBond(graph, atomId) {
    const tree = rootedTree(graph);
    const parent = tree.parent.get(atomId);
    if (parent == null) return null;
    return graph.bonds.find((b) =>
      (b.a === parent && b.b === atomId) || (b.b === parent && b.a === atomId)) || null;
  }

  /**
   * 删除非根原子及其整个下游分支（图始终是树，删子树不影响其它取代基）。
   * 根原子不允许删除（四个槽位始终各有一个取代基）；根只能改元素。
   */
  function deleteSubtree(state, slotIndex, atomId) {
    const graph = state.slots[slotIndex].graph;
    if (atomId === graph.rootId) throw new Error('取代基根原子不能删除，可直接修改它的元素');
    if (!findAtom(graph, atomId)) throw new Error('原子不存在');
    const tree = rootedTree(graph);
    const doomed = new Set([atomId]);
    (function collect(id) {
      for (const ch of tree.children.get(id) || []) {
        if (!doomed.has(ch.id)) { doomed.add(ch.id); collect(ch.id); }
      }
    })(atomId);
    graph.atoms = graph.atoms.filter((a) => !doomed.has(a.id));
    graph.bonds = graph.bonds.filter((b) => !(doomed.has(b.a) && doomed.has(b.b)));
    return { removed: Array.from(doomed) };
  }

  /**
   * 真正交换两个槽位上的取代基（连同全部原子身份/图结构一起移动到另一几何顶点）。
   * 槽位编号本身是固定的四面体位置，交换的是图内容 —— 一次奇置换，奇偶翻转。
   */
  function swapSlots(state, i, j) {
    if (i === j) return;
    if (!state.slots[i] || !state.slots[j]) throw new Error('槽位不存在');
    const gi = state.slots[i].graph;
    state.slots[i].graph = state.slots[j].graph;
    state.slots[j].graph = gi;
  }

  /** 以根为起点的有向树结构（无环图；键的方向按根遍历确定）。 */
  function rootedTree(graph) {
    const parent = new Map();
    const children = new Map();
    for (const a of graph.atoms) { parent.set(a.id, null); children.set(a.id, []); }
    const adj = new Map();
    for (const a of graph.atoms) adj.set(a.id, []);
    for (const b of graph.bonds) {
      if (adj.has(b.a)) adj.get(b.a).push({ id: b.b, bond: b });
      if (adj.has(b.b)) adj.get(b.b).push({ id: b.a, bond: b });
    }
    const root = graph.rootId;
    if (root && adj.has(root)) {
      const queue = [root];
      parent.set(root, null);
      while (queue.length) {
        const id = queue.shift();
        for (const nb of adj.get(id)) {
          if (parent.get(nb.id) === undefined) continue; // 非图内节点
          if (nb.id === parent.get(id)) continue;
          if (parent.get(nb.id) != null) continue; // 已访问（图为树）
          parent.set(nb.id, id);
          children.get(id).push({ id: nb.id, bond: nb.bond });
          queue.push(nb.id);
        }
      }
    }
    return { parent, children, adj };
  }

  function collectAtomIds(state) {
    const ids = [];
    for (const s of state.slots) for (const a of s.graph.atoms) ids.push(a.id);
    return ids;
  }

  /* ---------------- 逐层原子序数比较（本工具页面列明的规则） ---------------- */

  function zOf(element) { return ELEMENTS[element] ? ELEMENTS[element].z : 0; }

  /** 展开一条键：键级 k 视为 k 个相同原子条目（双键=两份，三键=三份；副本为末端幽灵条目）。 */
  function expandedNeighborEntries(graph, atomId) {
    const out = [];
    for (const b of graph.bonds) {
      let other = null;
      if (b.a === atomId) other = b.b;
      else if (b.b === atomId) other = b.a;
      if (other == null) continue;
      const atom = findAtom(graph, other);
      if (!atom) continue;
      for (let k = 0; k < b.order; k++) {
        out.push({ atomId: other, element: atom.element, z: zOf(atom.element), duplicate: k > 0, bondId: b.id });
      }
    }
    return out;
  }

  /**
   * 生成一个取代基的逐层签名与讲解轨迹。
   * layers[0]：与中心碳直接相连的根原子；
   * layers[d]：从根向外第 d 层的比较条目（键级已展开为多份相同 Z），按 Z 降序。
   * key = 每层 Z 序列的数组，供两个取代基逐层逐位字典序比较。
   */
  function ligandTrace(graph) {
    const layers = [];
    if (!graph.rootId) return { rootId: null, rootElement: null, layers: [], key: [] };
    const root = findAtom(graph, graph.rootId);
    const tree = rootedTree(graph);

    const rootEntry = { atomId: root.id, element: root.element, z: zOf(root.element), duplicate: false };
    layers.push({ depth: 0, entries: [rootEntry], z: [rootEntry.z] });

    let frontier = [root.id];
    let depth = 1;
    let guard = 0;
    while (frontier.length && guard++ < 64) {
      const entries = [];
      const nextReal = [];
      const seenReal = new Set();
      for (const id of frontier) {
        const parentId = tree.parent.get(id);
        for (const e of expandedNeighborEntries(graph, id)) {
          if (e.atomId === parentId) continue; // 不沿来路返回中心方向
          entries.push(Object.assign({ depth }, e));
          // 真实子原子只用于继续展开一次；键级副本不继续展开
          if (!seenReal.has(e.atomId) && tree.parent.get(e.atomId) === id) {
            seenReal.add(e.atomId);
            nextReal.push(e.atomId);
          }
        }
      }
      if (entries.length === 0) break;
      entries.sort((a, b) => (b.z - a.z) || a.element.localeCompare(b.element) || a.atomId.localeCompare(b.atomId));
      layers.push({ depth, entries, z: entries.map((e) => e.z) });
      frontier = nextReal;
      depth += 1;
    }
    return { rootId: graph.rootId, rootElement: root.element, layers, key: layers.map((l) => l.z) };
  }

  /** 逐层逐位比较两个签名：a 优先于 b 返回 1，低于返回 -1，完全相同返回 0。 */
  function compareKeys(keyA, keyB) {
    const n = Math.max(keyA.length, keyB.length);
    for (let d = 0; d < n; d++) {
      const A = keyA[d] || [];
      const B = keyB[d] || [];
      const m = Math.max(A.length, B.length);
      for (let k = 0; k < m; k++) {
        const va = k < A.length ? A[k] : 0; // 该层无条目按 Z=0 处理
        const vb = k < B.length ? B[k] : 0;
        if (va !== vb) return va > vb ? 1 : -1;
      }
    }
    return 0;
  }
  const compareTraces = (ta, tb) => compareKeys(ta.key, tb.key);

  /** 找到两个签名首次分出高低的层/位（用于讲解“远端才分出大小”）；相同返回 null。 */
  function findDecisiveLayer(keyA, keyB) {
    const n = Math.max(keyA.length, keyB.length);
    for (let d = 0; d < n; d++) {
      const A = keyA[d] || [];
      const B = keyB[d] || [];
      const m = Math.max(A.length, B.length);
      for (let k = 0; k < m; k++) {
        const va = k < A.length ? A[k] : 0;
        const vb = k < B.length ? B[k] : 0;
        if (va !== vb) return { layer: d, position: k, a: va, b: vb };
      }
    }
    return null;
  }

  /** 忽略原子 ID 的规范结构键：两支图完全同构（含元素与键级）时键相同。 */
  function canonicalGraphKey(graph) {
    if (!graph.rootId) return '<empty>';
    const tree = rootedTree(graph);
    function nodeKey(id, parentId) {
      const atom = findAtom(graph, id);
      const kids = [];
      for (const b of graph.bonds) {
        let child = null;
        if (b.a === id) child = b.b;
        else if (b.b === id) child = b.a;
        if (!child || child === parentId) continue;
        kids.push({ order: b.order, key: nodeKey(child, id) });
      }
      kids.sort((x, y) => (x.order - y.order) || (x.key < y.key ? -1 : x.key > y.key ? 1 : 0));
      return atom.element + '[' + kids.map((k) => k.order + ':' + k.key).join(',') + ']';
    }
    return nodeKey(graph.rootId, null);
  }

  /* ---------------- 整体分析：排名 + 手性 + 解释数据 ---------------- */

  function analyze(state, opts) {
    opts = opts || {};
    const mirrored = !!opts.mirror;
    const traces = state.slots.map((slot) => {
      const trace = ligandTrace(slot.graph);
      return { slotIndex: slot.id ? Number(slot.id.replace('slot-', '')) : state.slots.indexOf(slot), trace, canon: canonicalGraphKey(slot.graph) };
    });

    // 按优先级从高到低排序（比较器是字典序，构成全序；相等即并列）
    const order = traces.map((_, i) => i).sort((i, j) => compareKeys(traces[j].trace.key, traces[i].trace.key));

    const ranks = [0, 0, 0, 0]; // 每个槽位的优先级名次（1 最高）
    const tiedWith = [[], [], [], []];
    order.forEach((slotIdx, pos) => { ranks[slotIdx] = pos + 1; });
    const tieGroups = [];
    for (let a = 0; a < order.length; a++) {
      for (let b = a + 1; b < order.length; b++) {
        const ia = order[a], ib = order[b];
        if (compareKeys(traces[ia].trace.key, traces[ib].trace.key) === 0) {
          tiedWith[ia].push(ib);
          tiedWith[ib].push(ia);
        }
      }
    }
    // 合并并列组
    const seen = new Set();
    for (const i of order) {
      if (seen.has(i)) continue;
      if (tiedWith[i].length) {
        const group = [i].concat(tiedWith[i]).sort((x, y) => x - y);
        group.forEach((g) => seen.add(g));
        tieGroups.push(group);
      }
    }

    const chiral = tieGroups.length === 0 && state.slots.every((s) => s.graph.rootId);
    let label = null, orientation = 0, rankPositions = null;
    if (chiral) {
      rankPositions = [null, null, null, null]; // 名次 r -> 该基团所在四面体顶点
      traces.forEach((t) => {
        const r = ranks[t.slotIndex] - 1;
        const base = TETRA[t.slotIndex];
        rankPositions[r] = mirrored ? reflectX(base) : base.slice();
      });
      const c = chiralityFromPositions(rankPositions[0], rankPositions[1], rankPositions[2], rankPositions[3]);
      label = c.label;
      orientation = c.orientation;
    }

    // 相邻名次的决定性比较，供解释面板直接引用
    const comparisons = [];
    for (let k = 0; k < order.length - 1; k++) {
      const hi = order[k], lo = order[k + 1];
      const decisive = findDecisiveLayer(traces[hi].trace.key, traces[lo].trace.key);
      comparisons.push({
        higherSlot: hi, lowerSlot: lo,
        tied: compareKeys(traces[hi].trace.key, traces[lo].trace.key) === 0,
        decisive
      });
    }

    return {
      mirrored, traces, order, ranks, tiedWith, tieGroups,
      chiral, label, orientation, rankPositions, comparisons
    };
  }

  /** 供测试/界面使用的紧凑分析快照（撤销后可逐项比对）。 */
  function analysisSnapshot(a) {
    return {
      ranks: a.ranks.slice(),
      order: a.order.slice(),
      tieGroups: a.tieGroups.map((g) => g.slice()),
      chiral: a.chiral,
      label: a.label,
      orientation: a.orientation,
      keys: a.traces.map((t) => JSON.stringify(t.trace.key)),
      canons: a.traces.map((t) => t.canon)
    };
  }

  /* ---------------- 分子式 / 名称辅助 ---------------- */

  const SUBSCRIPT = { '0': '₀', '1': '₁', '2': '₂', '3': '₃', '4': '₄', '5': '₅', '6': '₆', '7': '₇', '8': '₈', '9': '₉' };
  function sub(n) { return String(n).split('').map((d) => SUBSCRIPT[d] || d).join(''); }
  function formulaText(graph) {
    const counts = {};
    for (const a of graph.atoms) counts[a.element] = (counts[a.element] || 0) + 1;
    const parts = [];
    if (counts.C) { parts.push('C' + (counts.C > 1 ? sub(counts.C) : '')); delete counts.C; }
    if (counts.H) { parts.push('H' + (counts.H > 1 ? sub(counts.H) : '')); delete counts.H; }
    for (const el of ELEMENT_LIST) {
      if (counts[el]) { parts.push(el + (counts[el] > 1 ? sub(counts[el]) : '')); delete counts[el]; }
    }
    for (const el of Object.keys(counts).sort()) parts.push(el + (counts[el] > 1 ? sub(counts[el]) : ''));
    return parts.join('');
  }

  /* ---------------- 示例预设（三个必测场景） ---------------- */

  function buildEthyl(state, si) {
    const c0 = addAtom(state, si, 'C', null);
    addAtom(state, si, 'H', c0, 1);
    addAtom(state, si, 'H', c0, 1);
    const c1 = addAtom(state, si, 'C', c0, 1);
    addAtom(state, si, 'H', c1, 1);
    addAtom(state, si, 'H', c1, 1);
    addAtom(state, si, 'H', c1, 1);
  }
  function buildPropyl(state, si) {
    const c0 = addAtom(state, si, 'C', null);
    addAtom(state, si, 'H', c0, 1);
    addAtom(state, si, 'H', c0, 1);
    const c1 = addAtom(state, si, 'C', c0, 1);
    addAtom(state, si, 'H', c1, 1);
    addAtom(state, si, 'H', c1, 1);
    const c2 = addAtom(state, si, 'C', c1, 1);
    addAtom(state, si, 'H', c2, 1);
    addAtom(state, si, 'H', c2, 1);
    addAtom(state, si, 'H', c2, 1);
  }
  function buildHydroxyl(state, si) {
    const o = addAtom(state, si, 'O', null);
    addAtom(state, si, 'H', o, 1);
  }
  function buildMethyl(state, si) {
    const c = addAtom(state, si, 'C', null);
    addAtom(state, si, 'H', c, 1);
    addAtom(state, si, 'H', c, 1);
    addAtom(state, si, 'H', c, 1);
  }
  function buildCarboxyl(state, si) {
    const c = addAtom(state, si, 'C', null);
    addAtom(state, si, 'O', c, 2);                 // C=O 双键（键级展开为两份 O）
    const oh = addAtom(state, si, 'O', c, 1);      // C–OH
    addAtom(state, si, 'H', oh, 1);
  }
  function buildHydrogen(state, si) { addAtom(state, si, 'H', null); }

  const PRESETS = {
    four: {
      id: 'four',
      tag: '示例一',
      title: '四个不同取代基（乳酸型）',
      short: '四组全不同',
      nicks: ['氢 H', '羟基 –OH', '甲基 –CH₃', '羧基 –COOH'],
      desc: '中心碳连 –H、–OH、–CH₃、–COOH 四个不同取代基。根原子序数 O(8) > C(6) > H(1)；两个碳支在第二层展开：羧基碳的双键氧按键级展开成三个 O 条目 [8,8,8]，甲基只有 [1,1,1]，故羧基优先于甲基。',
      build(state) {
        buildHydrogen(state, 0);
        buildHydroxyl(state, 1);
        buildMethyl(state, 2);
        buildCarboxyl(state, 3);
      }
    },
    remote: {
      id: 'remote',
      tag: '示例二',
      title: '远端才分出大小（乙基 vs 正丙基）',
      short: '远端分层决胜',
      nicks: ['氢 H', '羟基 –OH', '乙基 –CH₂CH₃', '正丙基 –CH₂CH₂CH₃'],
      desc: '中心碳连 –H、–OH、–乙基、–正丙基。乙基与正丙基的根都是 C（第0层 [6]），第1层邻居都是 [C,H,H]（[6,1,1]），直到第2层：乙基为端甲基的三个 H（[1,1,1]），正丙基为下一个碳带两个 H（[6,1,1]），正丙基才以 6>1 胜出。只看中心相邻原子会误判为相同。',
      build(state) {
        buildHydrogen(state, 0);
        buildHydroxyl(state, 1);
        buildEthyl(state, 2);
        buildPropyl(state, 3);
      }
    },
    identical: {
      id: 'identical',
      tag: '示例三',
      title: '两支完全相同（两个乙基）',
      short: '重复支取消手性',
      nicks: ['羟基 –OH', '氢 H', '乙基 –CH₂CH₃', '乙基 –CH₂CH₃'],
      desc: '中心碳连 –OH、–H 和两个结构完全相同的 –CH₂CH₃。两条乙基的逐层签名与规范结构键完全一致，优先级并列；中心碳不满足“四个不同取代基”，手性标记（R/S）取消。交换这两个相同支也不会产生任何构型变化。',
      build(state) {
        buildHydroxyl(state, 0);
        buildHydrogen(state, 1);
        buildEthyl(state, 2);
        buildEthyl(state, 3);
      }
    }
  };

  function buildPresetState(presetId) {
    const preset = PRESETS[presetId];
    if (!preset) throw new Error('未知示例：' + presetId);
    const state = createState();
    preset.build(state);
    state.slots.forEach((s, i) => { s.nick = preset.nicks[i] || ''; });
    return state;
  }

  /* ---------------- 历史 / 撤销重做 / 会话保存与回放 ---------------- */

  class History {
    constructor(initialState, initialLabel) {
      this.entries = [{
        label: initialLabel || '初始状态',
        kind: 'init',
        state: cloneState(initialState),
        data: null
      }];
      this.cursor = 0;
    }
    get state() { return this.entries[this.cursor].state; }
    get index() { return this.cursor; }
    get size() { return this.entries.length; }
    get current() { return this.entries[this.cursor]; }

    /** 在当前游标后追加一次操作快照；若此前撤销过，先丢弃被越过的分支。 */
    commit(label, kind, mutator) {
      const draft = cloneState(this.state);
      let data = null;
      if (typeof mutator === 'function') data = mutator(draft) || null;
      this.entries = this.entries.slice(0, this.cursor + 1);
      const entry = { label, kind: kind || 'edit', state: draft, data };
      this.entries.push(entry);
      this.cursor = this.entries.length - 1;
      return entry;
    }
    undo() { if (this.cursor > 0) this.cursor -= 1; return this.state; }
    redo() { if (this.cursor < this.entries.length - 1) this.cursor += 1; return this.state; }
    seek(i) {
      this.cursor = Math.max(0, Math.min(this.entries.length - 1, i | 0));
      return this.state;
    }
    canUndo() { return this.cursor > 0; }
    canRedo() { return this.cursor < this.entries.length - 1; }

    /** 序列化整个操作时间线（每一步都是完整快照，含全部稳定原子 ID）。 */
    toSession() {
      return {
        app: 'stereo-practice',
        format: 1,
        savedAt: new Date().toISOString(),
        cursor: this.cursor,
        steps: this.entries.map((e) => ({ label: e.label, kind: e.kind, state: e.state }))
      };
    }
    static fromSession(data) {
      const h = new History(createState(), '');
      if (!data || typeof data !== 'object' || !Array.isArray(data.steps) || data.steps.length === 0) {
        throw new Error('会话文件缺少 steps 操作序列');
      }
      h.entries = data.steps.map((s, i) => {
        const st = validateState(s.state);
        return { label: String(s.label || ('步骤 ' + (i + 1))), kind: String(s.kind || 'edit'), state: st, data: null };
      });
      h.cursor = Number.isInteger(data.cursor) ? Math.max(0, Math.min(data.cursor, h.entries.length - 1)) : h.entries.length - 1;
      return h;
    }
    static fromSessionText(text) { return History.fromSession(JSON.parse(text)); }
  }

  function validateState(s) {
    if (!s || typeof s !== 'object' || !Array.isArray(s.slots) || s.slots.length !== 4) {
      throw new Error('会话中的分子状态无效：需要 4 个槽位');
    }
    for (const slot of s.slots) {
      if (!slot.graph || !Array.isArray(slot.graph.atoms) || !Array.isArray(slot.graph.bonds)) {
        throw new Error('会话中的取代基图无效');
      }
      for (const a of slot.graph.atoms) {
        if (!a.id || !ELEMENTS[a.element]) throw new Error('会话中存在未知元素或缺少原子 id');
      }
      for (const b of slot.graph.bonds) {
        if (!b.id || ![1, 2, 3].includes(b.order)) throw new Error('会话中存在无效键');
      }
    }
    return cloneState(s);
  }

  const STORAGE_KEY = 'stereo-practice-session-v1';

  return {
    ELEMENTS, ELEMENT_LIST, RANK_COLORS,
    TETRA, ANCHOR_LENGTH,
    vadd, vsub, vscale, vdot, vcross, vnorm, rotateVec3, reflectX,
    chiralityFromPositions,
    SCHEMA, createState, cloneState,
    addAtom, addChildAtom, setAtomElement, setBondOrder, parentBond, deleteSubtree,
    swapSlots, rootedTree, findAtom, findBond, collectAtomIds,
    ligandTrace, compareKeys, compareTraces, findDecisiveLayer, canonicalGraphKey, zOf,
    analyze, analysisSnapshot,
    formulaText, sub,
    PRESETS, buildPresetState,
    History, validateState, STORAGE_KEY
  };
});
