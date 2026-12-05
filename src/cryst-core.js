// cryst-core.js
// 晶体学特殊位置实验室 —— 纯领域核心（无 DOM、无 WebGL 依赖）。
//
// 约定：
//  * 分数坐标为三维晶胞分数坐标 (x, y, z)，整数晶格平移即 (Z, Z, Z)。
//  * 仿射操作 g: p -> M·p + t，M 为 3x3 有理数矩阵，t 为有理平移。
//  * 群闭包在“平移按整数晶格取模”的商空间中计算：t 的每个分量规范到 [0,1)。
//  * 所有等价判定使用归一化 BigInt 有理数的精确相等，绝不使用浮点接近。
//  * 用户输入的有理系数约分后分母不得超过 MAX_INPUT_DENOM（12）；
//    复合产生的派生有理数不受此限，仍由 BigInt 精确表示。

export const MAX_GENERATORS = 12;
export const MAX_INPUT_DENOM = 12;
export const CLOSURE_LIMIT = 1024; // 闭包元素硬上限（超过即报告具体生成元/路径）
export const SNAP_DENOM = 12;     // 拖动吸附网格分母
export const PROJECT_FORMAT = 'cryst-special-position-project';
export const PROJECT_VERSION = 1;

/* ------------------------------------------------------------------ */
/* 精确有理数 Rat：冻结的 { n: bigint, d: bigint }，d > 0，gcd=1      */
/* ------------------------------------------------------------------ */

function bigGcd(a, b) {
  a = a < 0n ? -a : a;
  b = b < 0n ? -b : b;
  while (b) { const t = a % b; a = b; b = t; }
  return a;
}

export function rat(n, d = 1n) {
  if (typeof n === 'number') {
    if (!Number.isFinite(n)) throw new Error('有理数必须是有限数');
    // 仅用于内部已知安全的小整数场景；外部文本一律走 parseRat。
    n = BigInt(Math.trunc(n));
  }
  if (typeof d === 'number') d = BigInt(Math.trunc(d));
  if (typeof n === 'string') n = BigInt(n);
  if (typeof d === 'string') d = BigInt(d);
  if (d === 0n) throw new Error('有理数分母不能为 0');
  if (d < 0n) { n = -n; d = -d; }
  const g = bigGcd(n, d);
  return Object.freeze({ n: n / g, d: d / g });
}

export const R = {
  zero: () => rat(0n),
  one: () => rat(1n),
  add(a, b) { return rat(a.n * b.d + b.n * a.d, a.d * b.d); },
  sub(a, b) { return rat(a.n * b.d - b.n * a.d, a.d * b.d); },
  mul(a, b) { return rat(a.n * b.n, a.d * b.d); },
  div(a, b) { if (b.n === 0n) throw new Error('有理数除以 0'); return rat(a.n * b.d, a.d * b.n); },
  neg(a) { return rat(-a.n, a.d); },
  eq(a, b) { return a.n === b.n && a.d === b.d; },
  cmp(a, b) { const lhs = a.n * b.d, rhs = b.n * a.d; return lhs < rhs ? -1 : lhs > rhs ? 1 : 0; },
  isInt(a) { return a.d === 1n; },
  toNumber(a) { return Number(a.n) / Number(a.d); },
  toString(a) { return a.d === 1n ? `${a.n}` : `${a.n}/${a.d}`; },
  // 规范到 [0,1) 的模晶格余数
  mod1(a) {
    const q = a.n / a.d; // BigInt 除法向零截断
    const rem = a.n - q * a.d;
    if (rem >= 0n) return rat(rem, a.d);
    return rat(rem + a.d, a.d);
  },
  floor(a) {
    let q = a.n / a.d;
    const rem = a.n - q * a.d;
    if (rem !== 0n && a.n < 0n) q -= 1n;
    return q; // bigint
  },
  ceil(a) { return -R.floor(R.neg(a)); },
  fromNumberExact(x) {
    // 把 JS 浮点的“最短十进制表示”精确转成 Rat（拖动吸附后实际走整数网格）
    return parseRat(String(x)).value;
  },
};

/**
 * 解析分数输入。接受 "3"、"-2"、"1/3"、"-2/4"、"0.5"、"1.25" 与带空格形式。
 * 校验约分后分母 <= maxDenominator。返回 { ok:true, value } 或 { ok:false, error }。
 */
export function parseRat(input, { maxDenominator = MAX_INPUT_DENOM, label = '' } = {}) {
  const where = label ? `（${label}）` : '';
  if (input instanceof Object && typeof input.n === 'bigint' && typeof input.d === 'bigint') {
    const r = rat(input.n, input.d);
    if (r.d > BigInt(maxDenominator)) return { ok: false, error: `${where}约分后分母 ${r.d} 超过上限 ${maxDenominator}` };
    return { ok: true, value: r };
  }
  if (typeof input === 'number') {
    if (!Number.isFinite(input)) return { ok: false, error: `${where}不是有限数` };
    input = String(input);
  }
  if (input == null) return { ok: false, error: `${where}为空` };
  let s = String(input).trim().replace(/\s+/g, '');
  if (s === '') return { ok: false, error: `${where}为空分数` };
  let sign = 1n;
  if (s[0] === '-') { sign = -1n; s = s.slice(1); }
  else if (s[0] === '+') { s = s.slice(1); }
  let n, d;
  if (s.includes('/')) {
    const parts = s.split('/');
    if (parts.length !== 2 || !/^\d+$/.test(parts[0]) || !/^\d+$/.test(parts[1])) {
      return { ok: false, error: `${where}“${input}”不是合法分数，应为 a/b（整数分子分母）` };
    }
    n = BigInt(parts[0]) * sign;
    d = BigInt(parts[1]);
    if (d === 0n) return { ok: false, error: `${where}分母为 0` };
  } else if (s.includes('.')) {
    if (!/^\d*\.?\d+$/.test(s)) return { ok: false, error: `${where}“${input}”不是合法有理数` };
    const [intPart, fracPart = ''] = s.split('.');
    const digits = (intPart || '0') + fracPart;
    n = BigInt(digits) * sign;
    d = 10n ** BigInt(fracPart.length);
  } else if (/^\d+$/.test(s)) {
    n = BigInt(s) * sign;
    d = 1n;
  } else {
    return { ok: false, error: `${where}无法解析有理数“${input}”` };
  }
  const r = rat(n, d);
  if (r.d > BigInt(maxDenominator)) {
    return { ok: false, error: `${where}“${input}”约分后分母为 ${r.d}，超过允许上限 ${maxDenominator}` };
  }
  return { ok: true, value: r };
}

export function snapToGrid(value, denom = SNAP_DENOM) {
  // value 为 number（射线求交结果）；吸附到 1/denom 网格并夹在 [0,1]
  let k = Math.round(value * denom);
  k = Math.max(0, Math.min(denom, k));
  return rat(BigInt(k), BigInt(denom));
}

/* ------------------------------------------------------------------ */
/* 3x3 有理矩阵与仿射操作                                              */
/* ------------------------------------------------------------------ */

export function matIdentity() {
  return [
    [R.one(), R.zero(), R.zero()],
    [R.zero(), R.one(), R.zero()],
    [R.zero(), R.zero(), R.one()],
  ];
}

export function matMul(a, b) {
  const out = Array.from({ length: 3 }, () => [R.zero(), R.zero(), R.zero()]);
  for (let i = 0; i < 3; i++) {
    for (let j = 0; j < 3; j++) {
      let s = R.zero();
      for (let k = 0; k < 3; k++) s = R.add(s, R.mul(a[i][k], b[k][j]));
      out[i][j] = s;
    }
  }
  return out;
}

export function matVec(m, v) {
  return [0, 1, 2].map((i) => {
    let s = R.zero();
    for (let j = 0; j < 3; j++) s = R.add(s, R.mul(m[i][j], v[j]));
    return s;
  });
}

export function matDet3(m) {
  const [a, b, c] = m[0];
  const [d, e, f] = m[1];
  const [g, h, i] = m[2];
  return R.add(
    R.sub(R.mul(a, R.sub(R.mul(e, i), R.mul(f, h))),
      R.mul(b, R.sub(R.mul(d, i), R.mul(f, g)))),
    R.mul(c, R.sub(R.mul(d, h), R.mul(e, g))),
  );
}

export function matInverse3(m) {
  const det = matDet3(m);
  if (R.eq(det, R.zero())) return null;
  const [a, b, c] = m[0];
  const [d, e, f] = m[1];
  const [g, h, i] = m[2];
  // 伴随矩阵 / det
  const adj = [
    [R.sub(R.mul(e, i), R.mul(f, h)), R.sub(R.mul(c, h), R.mul(b, i)), R.sub(R.mul(b, f), R.mul(c, e))],
    [R.sub(R.mul(f, g), R.mul(d, i)), R.sub(R.mul(a, i), R.mul(c, g)), R.sub(R.mul(c, d), R.mul(a, f))],
    [R.sub(R.mul(d, h), R.mul(e, g)), R.sub(R.mul(b, g), R.mul(a, h)), R.sub(R.mul(a, e), R.mul(b, d))],
  ];
  return adj.map((row) => row.map((x) => R.div(x, det)));
}

export function opIdentity() {
  return { M: matIdentity(), t: [R.zero(), R.zero(), R.zero()] };
}

/** 复合：返回 a ∘ b，即先施加 b 再施加 a。 */
export function composeOps(a, b) {
  return {
    M: matMul(a.M, b.M),
    t: matVec(a.M, b.t).map((v, i) => R.add(v, a.t[i])),
  };
}

export function inverseOp(op) {
  const Mi = matInverse3(op.M);
  if (!Mi) return null;
  return { M: Mi, t: matVec(Mi, op.t).map((v) => R.neg(v)) };
}

export function applyOp(op, p) {
  const mp = matVec(op.M, p);
  return mp.map((v, i) => R.add(v, op.t[i]));
}

/** 平移按整数晶格取模：t 各分量规范到 [0,1)；线性部分保持精确。 */
export function canonicalOp(op) {
  return { M: op.M, t: op.t.map((r) => R.mod1(r)) };
}

export function pointMod1(p) {
  return p.map((r) => R.mod1(r));
}

export function pointKey(p) {
  return p.map((r) => `${r.n}/${r.d}`).join('|');
}

export function opKey(op) {
  const t = op.t.map((r) => R.mod1(r));
  const m = op.M.map((row) => row.map((r) => `${r.n}/${r.d}`).join(',')).join(';');
  return `${m}#${t.map((r) => `${r.n}/${r.d}`).join(',')}`;
}

/** 两个点是否模整数晶格精确相等（逐分量差为整数）。 */
export function pointsEqualMod(a, b) {
  for (let i = 0; i < 3; i++) {
    const diff = R.sub(a[i], b[i]);
    if (!R.isInt(diff)) return false;
  }
  return true;
}

/** 把字符串/Rat/数字坐标数组解析为 Rat 数组（输入分母受限）。 */
export function parsePoint(input, { maxDenominator = MAX_INPUT_DENOM, label = '原子坐标' } = {}) {
  if (!Array.isArray(input) || input.length !== 3) {
    return { ok: false, error: `${label}必须是三个坐标` };
  }
  const value = [];
  for (let i = 0; i < 3; i++) {
    const res = parseRat(input[i], { maxDenominator, label: `${label}第 ${i + 1} 分量` });
    if (!res.ok) return res;
    value.push(res.value);
  }
  return { ok: true, value };
}

/* ------------------------------------------------------------------ */
/* 生成元校验                                                          */
/* ------------------------------------------------------------------ */

/**
 * 解析一个生成元来源（UI 行 / 工程 JSON）。
 * src.cells.M 为 3x3 文本，src.cells.t 为 3 文本；也接受 src.rotation/src.translation
 * （fixtures/sample.json 风格，数字或字符串）。
 * 返回 { ok, op?, errors: [{row, cell, raw, message}], warnings: [...] }
 */
export function parseGenerator(src, index = 0, options = {}) {
  const row = index + 1;
  const errors = [];
  const warnings = [];
  const label = src?.label || `g${row}`;

  let Mraw, traw;
  if (src?.cells) {
    Mraw = src.cells.M;
    traw = src.cells.t;
  } else if (src && (src.rotation || src.translation)) {
    Mraw = src.rotation;
    traw = src.translation;
  } else {
    errors.push({ row, cell: '-', raw: JSON.stringify(src), message: `第 ${row} 个生成元缺少矩阵或平移数据` });
    return { ok: false, errors, warnings, label };
  }

  if (!Array.isArray(Mraw) || Mraw.length !== 3 || Mraw.some((r) => !Array.isArray(r) || r.length !== 3)) {
    errors.push({ row, cell: 'M', raw: JSON.stringify(Mraw), message: `第 ${row} 行（${label}）的旋转/线性部分必须是 3×3 矩阵` });
    return { ok: false, errors, warnings, label };
  }
  if (!Array.isArray(traw) || traw.length !== 3) {
    errors.push({ row, cell: 't', raw: JSON.stringify(traw), message: `第 ${row} 行（${label}）的平移必须是三个分量` });
    return { ok: false, errors, warnings, label };
  }

  const M = [[], [], []];
  for (let i = 0; i < 3; i++) {
    for (let j = 0; j < 3; j++) {
      const cellName = `M[${i}][${j}]`;
      const res = parseRat(Mraw[i][j], { label: `第 ${row} 行 ${label} 的 ${cellName}` });
      if (!res.ok) errors.push({ row, cell: cellName, raw: String(Mraw[i][j]), message: res.error });
      else M[i][j] = res.value;
    }
  }
  const t = [];
  for (let i = 0; i < 3; i++) {
    const cellName = `t[${i}]`;
    const res = parseRat(traw[i], { label: `第 ${row} 行 ${label} 的 ${cellName}` });
    if (!res.ok) errors.push({ row, cell: cellName, raw: String(traw[i]), message: res.error });
    else t.push(res.value);
  }

  if (errors.length) return { ok: false, errors, warnings, label };

  const op = { M, t };
  const det = matDet3(M);
  if (R.eq(det, R.zero())) {
    errors.push({
      row, cell: 'det(M)', raw: 'det = 0',
      message: `第 ${row} 行（${label}）线性部分行列式为 0：该仿射操作不可逆，不能作为对称群生成元`,
    });
    return { ok: false, errors, warnings, label };
  }
  // 教学性警告：非整数线性部分不一定保持整数晶格，闭包可能很大。
  let hasNonIntegerM = false;
  for (const rowM of M) for (const r of rowM) if (!R.isInt(r)) hasNonIntegerM = true;
  if (hasNonIntegerM) {
    warnings.push({
      row, cell: 'M',
      message: `第 ${row} 行（${label}）线性部分含非整数有理数：它未必保持整数晶格 Z³，闭包可能超限`,
    });
  }
  if (!R.eq(det, R.one()) && !R.eq(det, R.neg(R.one()))) {
    warnings.push({
      row, cell: 'det(M)', raw: R.toString(det),
      message: `第 ${row} 行（${label}）行列式为 ${R.toString(det)}（不是 ±1）：不是保持晶格的正交点操作，群闭包可能无限`,
    });
  }
  return { ok: true, op, errors: [], warnings, label, det };
}

export function parseGenerators(sources, options = {}) {
  const maxGenerators = options.maxGenerators ?? MAX_GENERATORS;
  if (!Array.isArray(sources)) {
    return { ok: false, errors: [{ row: 0, cell: '-', message: '生成元列表必须是数组' }] };
  }
  if (sources.length === 0) {
    return { ok: false, errors: [{ row: 0, cell: '-', message: '至少需要一个生成元（可使用恒等操作 I 之外的任意对称操作）' }] };
  }
  if (sources.length > maxGenerators) {
    return {
      ok: false,
      errors: [{
        row: maxGenerators + 1, cell: '-',
        message: `生成元数量为 ${sources.length}，超过上限 ${maxGenerators}；请删除或合并操作`,
      }],
    };
  }
  const parsed = [];
  const errors = [];
  const warnings = [];
  sources.forEach((src, i) => {
    const r = parseGenerator(src, i, options);
    if (r.ok) parsed.push({ ...r, index: i, source: src });
    else errors.push(...r.errors);
    warnings.push(...(r.warnings || []));
  });
  if (errors.length) return { ok: false, errors, warnings };
  return { ok: true, generators: parsed, warnings };
}

/* ------------------------------------------------------------------ */
/* 群闭包（BFS，含生成元逆元；平移模 Z³；带超限诊断）                  */
/* ------------------------------------------------------------------ */

function wordToString(path) {
  if (!path || path.length === 0) return 'I';
  return path.map((tok) => (tok.sign === -1 ? `g${tok.gen + 1}⁻¹` : `g${tok.gen + 1}`)).join(' ∘ ');
}

/**
 * 计算生成元的群闭包。
 * 返回 { ok:true, group:[{op,key,path,word,depth,parentKey}], generators }
 * 或 { ok:false, stage:'validate'|'closure', errors?, overflow? }
 */
export function buildGroup(sources, options = {}) {
  const limit = options.limit ?? CLOSURE_LIMIT;
  const parsed = parseGenerators(sources, options);
  if (!parsed.ok) return { ok: false, stage: 'validate', errors: parsed.errors };

  const generators = parsed.generators;
  const multipliers = [];
  generators.forEach((g, i) => {
    multipliers.push({ op: g.op, token: { gen: i, sign: 1 }, path: [{ gen: i, sign: 1 }] });
    const inv = inverseOp(g.op);
    if (!inv) {
      return {
        ok: false, stage: 'validate',
        errors: [{ row: i + 1, cell: 'M', message: `第 ${i + 1} 行（${g.label}）无法求逆（矩阵奇异）` }],
      };
    }
    multipliers.push({ op: inv, token: { gen: i, sign: -1 }, path: [{ gen: i, sign: -1 }] });
  });

  const idOp = opIdentity();
  const idEl = { op: idOp, key: opKey(idOp), path: [], word: 'I', depth: 0, parentKey: null, via: null };
  const byKey = new Map([[idEl.key, idEl]]);
  const queue = [idEl];
  const group = [idEl];

  while (queue.length) {
    const h = queue.shift();
    for (const m of multipliers) {
      const raw = composeOps(m.op, h.op);
      const op = canonicalOp(raw);
      const key = opKey(op);
      if (byKey.has(key)) continue;
      const path = [...m.path, ...h.path]; // op = m ∘ h；path 外层在前
      const el = {
        op, key, path, word: wordToString(path),
        depth: h.depth + 1,
        parentKey: h.key,
        via: { gen: m.token.gen, sign: m.token.sign, multiplierWord: wordToString(m.path), parentWord: h.word },
      };
      if (group.length >= limit) {
        const witness = {
          word: el.word,
          path: el.path,
          via: el.via,
          candidateKey: key,
          multiplierLabel: m.token.sign === -1 ? `g${m.token.gen + 1}⁻¹` : `g${m.token.gen + 1}`,
          parentWord: h.word,
        };
        const genIdx = m.token.gen;
        const g = generators[genIdx];
        const msg =
          `群闭包超过上限 ${limit} 个操作（已发现 ${group.length} 个，仍在扩展）。` +
          `首次触发超限的复合路径为 ${witness.word}（在 ${witness.parentWord} 上左乘 ${witness.multiplierLabel}）。` +
          `涉事生成元：第 ${genIdx + 1} 行（${g.label}）` +
          ` M=[${g.op.M.map((r) => r.map(R.toString).join(',')).join('];[')}] ` +
          `t=[${g.op.t.map(R.toString).join(',')}]。` +
          `常见原因：线性部分含无限阶剪切/扩张矩阵或非晶格有理矩阵，点群不是有限群。`;
        return {
          ok: false, stage: 'closure', limit, count: group.length,
          overflow: { witness, generatorIndex: genIdx, generatorLabel: g.label, message: msg },
          partialGroup: group,
        };
      }
      byKey.set(key, el);
      group.push(el);
      queue.push(el);
    }
  }
  return { ok: true, group, generators, warnings: parsed.warnings || [], byKey };
}

/* ------------------------------------------------------------------ */
/* 轨道与稳定子（精确有理数 + 模 Z³ 去重，保留每个位置的产生操作）      */
/* ------------------------------------------------------------------ */

function cmpPoint(a, b) {
  for (let i = 0; i < 3; i++) {
    const c = R.cmp(a[i], b[i]);
    if (c !== 0) return c;
  }
  return 0;
}

/**
 * 计算原子 p 在群 group 作用下的等价位置。
 * group 为 buildGroup().group。p 可为 Rat 数组或文本数组（已解析亦可）。
 */
export function computeOrbit(group, pInput, options = {}) {
  let p0;
  if (Array.isArray(pInput) && pInput.length === 3 && pInput.every((x) => x && typeof x.n === 'bigint')) {
    p0 = pInput.map((r) => rat(r.n, r.d));
  } else {
    const res = parsePoint(pInput, options);
    if (!res.ok) return { ok: false, error: res.error };
    p0 = res.value;
  }
  const home = pointMod1(p0);
  const map = new Map();
  for (const el of group) {
    const raw = applyOp(el.op, p0);
    const q = pointMod1(raw);
    const key = pointKey(q);
    let bucket = map.get(key);
    if (!bucket) {
      bucket = { p: q, key, producers: [] };
      map.set(key, bucket);
    }
    bucket.producers.push({
      elementKey: el.key,
      word: el.word,
      path: el.path,
      isIdentity: el.key === opKey(opIdentity()),
    });
  }
  const points = [...map.values()].sort((a, b) => cmpPoint(a.p, b.p));
  const homeKey = pointKey(home);
  const homePoint = map.get(homeKey);
  if (!homePoint) {
    // 理论上不可能（群含恒等元）；保守处理。
    return { ok: false, error: '轨道计算内部错误：源位置未出现在轨道中' };
  }
  const stabilizer = homePoint.producers;
  const multiplicity = points.length;
  const stabilizerSize = stabilizer.length;
  return {
    ok: true,
    p: home,
    points,
    homeKey,
    homePoint,
    stabilizer,
    multiplicity,
    stabilizerSize,
    groupOrder: group.length,
    theoremOk: group.length === multiplicity * stabilizerSize,
  };
}

/** 轨道分合的状态摘要，供界面与测试使用。 */
export function orbitSummary(orbit) {
  if (!orbit || !orbit.ok) return null;
  return {
    multiplicity: orbit.multiplicity,
    stabilizerSize: orbit.stabilizerSize,
    groupOrder: orbit.groupOrder,
    theoremOk: orbit.theoremOk,
    stabilizerWords: orbit.stabilizer.map((s) => s.word),
  };
}

/** 比较两次轨道（可传 computeOrbit 结果或 orbitSummary 摘要），给出“合并/分裂/不变”的教学描述。 */
export function describeTransition(prev, next) {
  const cur = next && typeof next.multiplicity === 'number' ? next : null;
  if (!cur) return { kind: 'error', text: '当前轨道无法计算' };
  const before = prev && typeof prev.multiplicity === 'number' ? prev : null;
  if (!before) {
    return {
      kind: 'initial',
      text: `当前轨道重数 ${cur.multiplicity}，稳定子阶 ${cur.stabilizerSize}（群阶 ${cur.groupOrder} = ${cur.multiplicity}×${cur.stabilizerSize}）`,
    };
  }
  const dm = cur.multiplicity - before.multiplicity;
  const ds = cur.stabilizerSize - before.stabilizerSize;
  if (dm === 0 && ds === 0) {
    return { kind: 'same', text: `轨道未变化：重数 ${cur.multiplicity}，稳定子 ${cur.stabilizerSize}` };
  }
  if (dm < 0) {
    return {
      kind: 'merge',
      text: `轨道合并：等价位置 ${before.multiplicity} → ${cur.multiplicity}；稳定子 ${before.stabilizerSize} → ${cur.stabilizerSize}（原子进入对称元素，更多操作把它映到自身）`,
    };
  }
  return {
    kind: 'split',
    text: `轨道分裂：等价位置 ${before.multiplicity} → ${cur.multiplicity}；稳定子 ${before.stabilizerSize} → ${cur.stabilizerSize}（原子离开特殊位置，对称约束解除）`,
  };
}

/* ------------------------------------------------------------------ */
/* 固定集（对称轴 / 镜面 / 反演点）精确求解并裁剪到单位晶胞             */
/* ------------------------------------------------------------------ */

function gaussSolve(A, b) {
  // 高斯-若尔当消元（Rat）。返回 { rank, particular: Rat[3]|null, nullspace: Rat[3][] }
  const m = A.map((row, i) => [...row, b[i]]);
  const n = 3;
  let row = 0;
  const pivotCol = [];
  for (let col = 0; col < n && row < n; col++) {
    let pivot = -1;
    for (let r = row; r < n; r++) if (!R.eq(m[r][col], R.zero())) { pivot = r; break; }
    if (pivot === -1) continue;
    [m[row], m[pivot]] = [m[pivot], m[row]];
    const pv = m[row][col];
    for (let c = col; c <= n; c++) m[row][c] = R.div(m[row][c], pv);
    for (let r = 0; r < n; r++) {
      if (r === row) continue;
      const factor = m[r][col];
      if (R.eq(factor, R.zero())) continue;
      for (let c = col; c <= n; c++) m[r][c] = R.sub(m[r][c], R.mul(factor, m[row][c]));
    }
    pivotCol.push(col);
    row++;
  }
  // 一致性
  for (let r = row; r < n; r++) {
    let allZero = true;
    for (let c = 0; c < n; c++) if (!R.eq(m[r][c], R.zero())) { allZero = false; break; }
    if (allZero && !R.eq(m[r][n], R.zero())) return { rank: row, consistent: false, particular: null, nullspace: [] };
  }
  const particular = [R.zero(), R.zero(), R.zero()];
  pivotCol.forEach((col, r) => { particular[col] = m[r][n]; });
  const freeCols = [];
  for (let c = 0; c < n; c++) if (!pivotCol.includes(c)) freeCols.push(c);
  const nullspace = freeCols.map((fc) => {
    const v = [R.zero(), R.zero(), R.zero()];
    v[fc] = R.one();
    pivotCol.forEach((pc, r) => { v[pc] = R.neg(m[r][fc]); });
    return v;
  });
  return { rank: row, consistent: true, particular, nullspace };
}

const CUBE_CORNERS = [
  [0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0],
  [0, 0, 1], [1, 0, 1], [1, 1, 1], [0, 1, 1],
].map((c) => c.map((x) => rat(BigInt(x))));
const CUBE_EDGES = [
  [0, 1], [1, 2], [2, 3], [3, 0],
  [4, 5], [5, 6], [6, 7], [7, 4],
  [0, 4], [1, 5], [2, 6], [3, 7],
];

function pointKeyRat(p) { return p.map((r) => R.toString(r)).join('|'); }
function insideCube(p, eps = 0) {
  return p.every((r) => R.cmp(r, R.zero()) >= 0 && R.cmp(r, R.one()) <= 0);
}

/**
 * 求仿射操作在分数环面/单位晶胞中的固定集：
 *   g(x) ≡ x (mod Z³)  <=>  (M-I)x + t = k, k∈Z³。
 * 枚举与晶胞相交的整数 k，精确求解仿射子空间并裁剪到 [0,1]^3。
 * 返回 { segments: [[Rat3,Rat3]...], polygons: [Rat3[]...], points: [Rat3...], truncated }
 */
export function fixedLoci(op, options = {}) {
  const maxCombos = options.maxCombos ?? 4096;
  const A = op.M.map((row, i) => row.map((r, j) => R.sub(r, i === j ? R.one() : R.zero())));

  // 每个 k_i 的枚举范围：k = A x + t, x∈[0,1]^3
  const ranges = [];
  let comboCount = 1n;
  for (let i = 0; i < 3; i++) {
    let lo = R.zero(), hi = R.zero();
    for (let j = 0; j < 3; j++) {
      const a = A[i][j];
      if (R.cmp(a, R.zero()) >= 0) { hi = R.add(hi, a); }
      else { lo = R.add(lo, a); }
    }
    lo = R.add(lo, op.t[i]);
    hi = R.add(hi, op.t[i]);
    const kMin = R.ceil(lo);
    const kMax = R.floor(hi);
    ranges.push([kMin, kMax]);
    const count = kMax - kMin + 1n;
    if (count <= 0n) { ranges[i] = null; break; }
    comboCount *= count;
  }

  const segments = new Map(); // key -> [p,q]
  const polygons = [];
  const points = new Map();
  let truncated = false;

  const addSegment = (p, q) => {
    if (!insideCube(p) || !insideCube(q)) return;
    if (pointKeyRat(p) === pointKeyRat(q)) return;
    const k1 = pointKeyRat(p), k2 = pointKeyRat(q);
    const key = k1 < k2 ? `${k1}>>${k2}` : `${k2}>>${k1}`;
    if (!segments.has(key)) segments.set(key, [p, q]);
  };
  const addPoint = (p) => {
    if (insideCube(p)) points.set(pointKeyRat(p), p);
  };
  const addPolygon = (verts) => {
    if (verts.length >= 3) polygons.push(verts);
  };

  if (ranges.some((r) => r === null)) {
    return { segments: [...segments.values()], polygons, points: [...points.values()], truncated: false };
  }
  if (comboCount > BigInt(maxCombos)) {
    truncated = true;
    return { segments: [...segments.values()], polygons, points: [...points.values()], truncated };
  }

  const [k0min, k0max] = ranges[0];
  const [k1min, k1max] = ranges[1];
  const [k2min, k2max] = ranges[2];

  for (let k0 = k0min; k0 <= k0max; k0 += 1n) {
    for (let k1 = k1min; k1 <= k1max; k1 += 1n) {
      for (let k2 = k2min; k2 <= k2max; k2 += 1n) {
        const k = [k0, k1, k2];
        const b = k.map((ki, i) => R.sub(rat(ki), op.t[i]));
        const sol = gaussSolve(A, b);
        if (!sol.consistent) continue;
        if (sol.rank === 3) {
          addPoint(sol.particular);
        } else if (sol.rank === 2) {
          // 直线 p0 + λ v，裁剪到立方体
          const p0 = sol.particular, v = sol.nullspace[0];
          let lo = null, hi = null; // λ 区间（Rat）
          let ok = true;
          for (let i = 0; i < 3; i++) {
            if (R.eq(v[i], R.zero())) {
              if (R.cmp(p0[i], R.zero()) < 0 || R.cmp(p0[i], R.one()) > 0) { ok = false; break; }
              continue;
            }
            // 0 <= p0_i + λ v_i <= 1
            const lamA = R.div(R.neg(p0[i]), v[i]); // = -p0/v
            const lamB = R.div(R.sub(R.one(), p0[i]), v[i]); // (1-p0)/v
            let l = lamA, h = lamB;
            if (R.cmp(l, h) > 0) { [l, h] = [h, l]; }
            if (lo === null || R.cmp(l, lo) > 0) lo = l;
            if (hi === null || R.cmp(h, hi) < 0) hi = h;
          }
          if (ok && lo !== null && hi !== null && R.cmp(lo, hi) <= 0) {
            const p = p0.map((r, i) => R.add(r, R.mul(lo, v[i])));
            const q = p0.map((r, i) => R.add(r, R.mul(hi, v[i])));
            addSegment(p, q);
          }
        } else if (sol.rank === 1) {
          // 平面：取 A 中第一个非零行 a 与对应的 b 分量（消元保证一致）
          let rowIdx = -1;
          for (let i = 0; i < 3; i++) if (A[i].some((r) => !R.eq(r, R.zero()))) { rowIdx = i; break; }
          if (rowIdx === -1) continue; // A=0 的情形：纯平移
          const a = A[rowIdx];
          const c = b[rowIdx];
          // 与立方体 12 条边求交
          const hits = new Map();
          const f = (x) => R.sub(R.add(R.mul(a[0], x[0]), R.add(R.mul(a[1], x[1]), R.mul(a[2], x[2]))), c);
          for (const [ei, ej] of CUBE_EDGES) {
            const u = CUBE_CORNERS[ei], v = CUBE_CORNERS[ej];
            const fu = f(u), fv = f(v);
            if (R.eq(fu, R.zero())) hits.set(pointKeyRat(u), u);
            if (R.eq(fv, R.zero())) hits.set(pointKeyRat(v), v);
            if (!R.eq(fu, R.zero()) && !R.eq(fv, R.zero())) {
              const opp = (R.cmp(fu, R.zero()) > 0) !== (R.cmp(fv, R.zero()) > 0);
              if (opp) {
                // λ = fu / (fu - fv)，交点 u + λ(v-u)
                const lam = R.div(fu, R.sub(fu, fv));
                const pt = u.map((r, i) => R.add(r, R.mul(lam, R.sub(v[i], u[i]))));
                hits.set(pointKeyRat(pt), pt);
              }
            }
          }
          const verts = [...hits.values()];
          if (verts.length >= 3) {
            // 在平面内按极角排序（浮点仅用于排序，几何判定均为精确）
            const n = a.map(R.toNumber);
            const nl = Math.hypot(...n) || 1;
            const normal = n.map((x) => x / nl);
            let helper = [0, 0, 1];
            if (Math.abs(normal[2]) > 0.9) helper = [1, 0, 0];
            const u = cross3(normal, helper);
            const ul = Math.hypot(...u) || 1;
            const ux = u.map((x) => x / ul);
            const vx = cross3(normal, ux);
            const center = [0, 0, 0];
            verts.forEach((p) => p.forEach((r, i) => { center[i] += R.toNumber(r) / verts.length; }));
            verts.sort((p, q) => {
              const ang = (pt) => {
                const d = pt.map((r, i) => R.toNumber(r) - center[i]);
                return Math.atan2(d.reduce((s, x, i) => s + x * vx[i], 0), d.reduce((s, x, i) => s + x * ux[i], 0));
              };
              return ang(p) - ang(q);
            });
            addPolygon(verts);
          }
        }
      }
    }
  }

  return { segments: [...segments.values()], polygons, points: [...points.values()], truncated };
}

function cross3(a, b) {
  return [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0],
  ];
}

function collectLociGeometry(loci, sink) {
  for (const s of loci.segments) sink.segments.push({ a: s[0].map(R.toNumber), b: s[1].map(R.toNumber) });
  for (const poly of loci.polygons) sink.polygons.push({ points: poly.map((p) => p.map(R.toNumber)) });
  for (const pt of loci.points) sink.points.push(pt.map(R.toNumber));
}

/** 闭包中全部非恒等操作的固定集（拖动时不变，可按群签名缓存）。 */
export function buildGuideGeometry(group) {
  const segments = [];
  const polygons = [];
  const seenSeg = new Set();
  for (const el of group) {
    if (el.word === 'I') continue;
    const loci = fixedLoci(el.op);
    if (loci.truncated) continue;
    // 精确段键去重（不同操作常给出同一根轴）
    for (const [p, q] of loci.segments) {
      const key = [pointKeyRat(p), pointKeyRat(q)].sort().join('>>');
      if (seenSeg.has(key)) continue;
      seenSeg.add(key);
      segments.push({ a: p.map(R.toNumber), b: q.map(R.toNumber) });
    }
    for (const poly of loci.polygons) polygons.push({ points: poly.map((p) => p.map(R.toNumber)) });
  }
  return { guideSegments: segments, guidePolygons: polygons };
}

/** 当前源原子稳定子中各操作的固定集（高亮；随轨道变化）。 */
export function buildActiveGeometry(group, orbit) {
  const segments = [];
  const polygons = [];
  const points = [];
  if (orbit && orbit.ok) {
    for (const pr of orbit.stabilizer) {
      if (pr.isIdentity) continue;
      const el = group.find((g) => g.key === pr.elementKey);
      if (!el) continue;
      const loci = fixedLoci(el.op);
      if (loci.truncated) continue;
      collectLociGeometry(loci, { segments, polygons, points });
    }
  }
  return { activeSegments: segments, activePolygons: polygons, activePoints: points };
}

/**
 * 汇总一组操作的固定集（用于绘制对称元素）。
 * activeOps：当前源原子稳定子中的操作（高亮）；allOps：闭包全部操作（底纹引导）。
 */
export function buildSymmetryGeometry(group, orbit) {
  return { ...buildGuideGeometry(group), ...buildActiveGeometry(group, orbit) };
}

/* ------------------------------------------------------------------ */
/* 占位核算（解释必须由用户确认；绝不静默复制质量）                      */
/* ------------------------------------------------------------------ */

export function parseOccupancy(input) {
  const res = parseRat(input ?? '1', { maxDenominator: MAX_INPUT_DENOM, label: '占位率' });
  if (!res.ok) return res;
  if (R.cmp(res.value, R.zero()) < 0 || R.cmp(res.value, R.one()) > 0) {
    return { ok: false, error: '占位率必须在 0 到 1 之间' };
  }
  return res;
}

/**
 * 占位/质量核算（纯计算，不做确认状态）。
 * mode:
 *   'sites'  —— 每个等价位置是独立位点，每位点占位 occ：晶胞总占位 = m·occ（晶体学惯例）
 *   'images' —— 等价位置仅为同一源原子的对称映像：总占位 = occ，不复制
 */
export function computeAccounting(doc, orbit) {
  const occRes = parseOccupancy(doc?.atom?.occupancy);
  if (!occRes.ok) return { ok: false, error: occRes.error };
  const occ = occRes.value;
  const m = orbit?.ok ? orbit.multiplicity : 0;
  const mass = Number.isFinite(Number(doc?.atom?.mass)) ? Number(doc.atom.mass) : 0;
  const totalOccupancyRat = R.mul(occ, rat(BigInt(m)));
  const confirmed = doc?.occupancyConfirm || null;
  const current = !!confirmed
    && confirmed.mode === (confirmed.mode || 'sites')
    && R.eq(parseOccupancy(confirmed.occupancy).value || occ, occ)
    && Number(confirmed.multiplicity) === m;
  return {
    ok: true,
    occupancy: occ,
    occupancyText: R.toString(occ),
    multiplicity: m,
    stabilizerSize: orbit?.ok ? orbit.stabilizerSize : 0,
    groupOrder: orbit?.ok ? orbit.groupOrder : 0,
    totalOccupancyText: R.toString(totalOccupancyRat),
    totalOccupancyNumber: R.toNumber(totalOccupancyRat),
    mass,
    sitesModeTotalMass: mass * R.toNumber(totalOccupancyRat),
    imagesModeTotalMass: mass * R.toNumber(occ),
    confirmed,
    confirmationCurrent: current,
  };
}

/** 生成一条用户确认记录（解释必须由用户显式确认；acknowledged 必须为 true）。 */
export function buildConfirmation(doc, mode, orbit, acknowledged = false) {
  if (mode !== 'sites' && mode !== 'images') {
    return { ok: false, error: `未知占位解释模式：${mode}` };
  }
  if (!acknowledged) return { ok: false, error: '必须勾选“已核对稳定子不重复计数”才能确认' };
  if (!orbit || !orbit.ok) return { ok: false, error: '轨道尚未计算，无法确认' };
  const occRes = parseOccupancy(doc.atom?.occupancy);
  if (!occRes.ok) return { ok: false, error: occRes.error };
  return {
    ok: true,
    confirmation: {
      mode,
      occupancy: R.toString(occRes.value),
      multiplicity: orbit.multiplicity,
      stabilizerSize: orbit.stabilizerSize,
      groupOrder: orbit.groupOrder,
      confirmedAt: new Date().toISOString(),
      acknowledgedStabilizer: true,
    },
  };
}

/* ------------------------------------------------------------------ */
/* 预设材料：一般位置 / 轴上位置（样例）/ 半晶格平移 / 拓展             */
/* ------------------------------------------------------------------ */

const cell = (M, t) => ({ M, t });
const I3 = () => [[1, 0, 0], [0, 1, 0], [0, 0, 1]];

export const PRESETS = [
  {
    id: 'general-c4',
    name: '一般位置 · C4 旋转',
    short: '一般位置',
    tagline: '四阶旋转群；原子在一般位置时重数 = 群阶 4，稳定子为 1。把原子拖到 c 轴上即可看到 4 个位置合并为 1 个。',
    doc: {
      title: '一般位置：C4 绕 c 轴',
      generators: [
        {
          id: 'g1', label: 'g1', enabled: true,
          cells: cell(
            [['0', '-1', '0'], ['1', '0', '0'], ['0', '0', '1']],
            ['0', '0', '0'],
          ),
        },
      ],
      atom: { position: ['1/6', '1/4', '1/3'], occupancy: '1', mass: '12' },
      occupancyConfirm: null,
    },
    expect: { groupOrder: 4, orbitSize: 4, stabilizerSize: 1 },
  },
  {
    id: 'axis-c2-sample',
    name: '轴上位置 · C2（公开样例）',
    short: '轴上位置',
    tagline: '与 fixtures/sample.json 同构：C2 操作 (−x,−y,z)，原子在 (0,0,1/3) 位于 c 轴上，参考轨道重数 1、稳定子阶 2。把原子拖离轴会立即分裂成 2 个位置。',
    doc: {
      title: '轴上位置：样例 C2 与 (0,0,1/3)',
      generators: [
        {
          id: 'g1', label: 'g1', enabled: true,
          cells: cell(
            [['-1', '0', '0'], ['0', '-1', '0'], ['0', '0', '1']],
            ['0', '0', '0'],
          ),
        },
      ],
      atom: { position: ['0', '0', '1/3'], occupancy: '1', mass: '12' },
      occupancyConfirm: null,
    },
    expect: { groupOrder: 2, orbitSize: 1, stabilizerSize: 2, sampleFixture: true },
  },
  {
    id: 'half-translation',
    name: '半晶格平移 · (½,½,0)',
    short: '半晶格平移',
    tagline: '生成元是平移 (1/2,1/2,0)，复合两次回到整数晶格平移（模晶格为恒等）。一般位置轨道重数为 2：半晶格向量复制出第二个等价位点；注意纯平移作用自由，任何点都不会被它固定。',
    doc: {
      title: '半晶格平移材料：t=(1/2,1/2,0)',
      generators: [
        {
          id: 'g1', label: 'g1', enabled: true,
          cells: cell(I3(), ['1/2', '1/2', '0']),
        },
      ],
      atom: { position: ['1/4', '1/4', '1/4'], occupancy: '1', mass: '14' },
      occupancyConfirm: null,
    },
    expect: { groupOrder: 2, orbitSize: 2, stabilizerSize: 1 },
  },
  {
    id: 'axis-plus-half',
    name: '拓展 · C2 轴 + ½c 平移',
    short: '轴+半晶格',
    tagline: 'C2 绕 c 轴与沿 c 的半晶格平移共同生成 4 阶群。轴上原子的轨道合并为 2：纯旋转稳定子保留，半晶格平移把轴位点复制到半个周期外。',
    doc: {
      title: 'C2 轴与半晶格 c 平移',
      generators: [
        {
          id: 'g1', label: 'g1 (C2)', enabled: true,
          cells: cell([['-1', '0', '0'], ['0', '-1', '0'], ['0', '0', '1']], ['0', '0', '0']),
        },
        {
          id: 'g2', label: 'g2 (½c)', enabled: true,
          cells: cell(I3(), ['0', '0', '1/2']),
        },
      ],
      atom: { position: ['0', '0', '1/3'], occupancy: '1', mass: '12' },
      occupancyConfirm: null,
    },
    expect: { groupOrder: 4, orbitSize: 2, stabilizerSize: 2 },
  },
  {
    id: 'offset-mirror',
    name: '拓展 · 偏移镜面 y=¼',
    short: '偏移镜面',
    tagline: '操作 (x, −y+1/2, z) 是位于 y=1/4 的镜面（法向半平移把镜面移到 1/4）。把原子 y 坐标吸附到 1/4 时轨道合并为 1，并显示半透明镜面。',
    doc: {
      title: '偏移镜面：(x, −y+1/2, z)',
      generators: [
        {
          id: 'g1', label: 'g1 (m)', enabled: true,
          cells: cell([['1', '0', '0'], ['0', '-1', '0'], ['0', '0', '1']], ['0', '1/2', '0']),
        },
      ],
      atom: { position: ['1/3', '1/6', '2/3'], occupancy: '1', mass: '16' },
      occupancyConfirm: null,
    },
    expect: { groupOrder: 2, orbitSize: 2, stabilizerSize: 1 },
    expectSpecial: { position: ['1/3', '1/4', '2/3'], orbitSize: 1, stabilizerSize: 2 },
  },
];

export function defaultDoc() {
  return structuredCloneSafe(PRESETS[0].doc);
}

function structuredCloneSafe(obj) {
  return JSON.parse(JSON.stringify(obj));
}

/* ------------------------------------------------------------------ */
/* 工程保存 / 恢复：保存来源操作的原始文本，恢复后重新闭包             */
/* ------------------------------------------------------------------ */

export function serializeProject(doc, extra = {}) {
  const project = {
    format: PROJECT_FORMAT,
    version: PROJECT_VERSION,
    savedAt: new Date().toISOString(),
    title: doc.title || '未命名工程',
    generators: (doc.generators || []).map((g) => ({
      id: g.id,
      label: g.label,
      enabled: g.enabled !== false,
      // 来源操作以用户输入的分数文本原样保存
      cells: {
        M: g.cells.M.map((row) => row.map((v) => String(v))),
        t: g.cells.t.map((v) => String(v)),
      },
    })),
    atom: {
      position: (doc.atom?.position || ['0', '0', '0']).map((v) => String(v)),
      occupancy: String(doc.atom?.occupancy ?? '1'),
      mass: Number(doc.atom?.mass ?? 1),
    },
    occupancyConfirm: doc.occupancyConfirm || null,
    view: extra.camera || doc.camera || null,
  };
  return JSON.stringify(project, null, 2);
}

/**
 * 解析并校验工程文件。返回 { ok, doc?, errors? }。
 * 恢复时只重建来源操作文本与原子输入；群闭包由应用重新精确计算。
 */
export function parseProject(text) {
  let data;
  try { data = JSON.parse(text); }
  catch (e) { return { ok: false, errors: [`工程文件不是合法 JSON：${e.message}`] }; }
  if (!data || typeof data !== 'object') return { ok: false, errors: ['工程文件内容为空'] };
  // 兼容 fixtures/sample.json 风格的裸输入
  if (Array.isArray(data.operations) && !data.format) {
    const gens = data.operations.map((op, i) => ({
      id: `g${i + 1}`, label: `g${i + 1}`, enabled: true,
      cells: { M: op.rotation, t: op.translation },
    }));
    const doc = {
      title: data.title || '从样例输入恢复',
      generators: gens,
      atom: {
        position: Array.isArray(data.position) ? data.position.map(String) : ['0', '0', '0'],
        occupancy: '1', mass: '12',
      },
      occupancyConfirm: null,
    };
    const check = parseGenerators(doc.generators);
    if (!check.ok) return { ok: false, errors: check.errors.map((e) => `${e.message}`) };
    const p = parsePoint(doc.atom.position);
    if (!p.ok) return { ok: false, errors: [p.error] };
    return { ok: true, doc, migratedFromSample: true, expectedOrbitSize: data.expectedOrbitSize ?? null };
  }
  if (data.format !== PROJECT_FORMAT) {
    return { ok: false, errors: [`无法识别的工程格式（format=${String(data.format)}）；请打开本应用保存的 .cryst.json 工程`] };
  }
  if (!Array.isArray(data.generators)) return { ok: false, errors: ['工程缺少 generators 数组'] };
  const generators = data.generators.map((g, i) => ({
    id: g.id || `g${i + 1}`,
    label: g.label || `g${i + 1}`,
    enabled: g.enabled !== false,
    cells: {
      M: Array.isArray(g.cells?.M) ? g.cells.M : [],
      t: Array.isArray(g.cells?.t) ? g.cells.t : [],
    },
  }));
  const check = parseGenerators(generators);
  if (!check.ok) {
    return { ok: false, errors: check.errors.map((e) => `第 ${e.row} 行：${e.message}`) };
  }
  const position = Array.isArray(data.atom?.position) ? data.atom.position.map(String) : ['0', '0', '0'];
  const p = parsePoint(position);
  if (!p.ok) return { ok: false, errors: [p.error] };
  const occ = parseOccupancy(data.atom?.occupancy ?? '1');
  if (!occ.ok) return { ok: false, errors: [occ.error] };
  const doc = {
    title: typeof data.title === 'string' ? data.title : '未命名工程',
    generators,
    atom: {
      position,
      occupancy: String(data.atom?.occupancy ?? '1'),
      mass: Number.isFinite(Number(data.atom?.mass)) ? Number(data.atom.mass) : 1,
    },
    occupancyConfirm: data.occupancyConfirm || null,
    camera: data.view || null,
  };
  return { ok: true, doc };
}

/** 供 UI/测试使用：从当前 doc 构建完整计算模型。 */
export function computeModel(doc, options = {}) {
  const enabled = (doc.generators || []).filter((g) => g.enabled !== false);
  const groupResult = buildGroup(enabled, options);
  if (!groupResult.ok) return { ok: false, groupError: groupResult };
  const orbitResult = computeOrbit(groupResult.group, doc.atom?.position || ['0', '0', '0']);
  if (!orbitResult.ok) return { ok: false, orbitError: orbitResult.error, group: groupResult.group };
  const geo = buildSymmetryGeometry(groupResult.group, orbitResult);
  const accounting = computeAccounting(doc, orbitResult);
  return {
    ok: true,
    group: groupResult.group,
    generators: groupResult.generators,
    warnings: groupResult.warnings || [],
    orbit: orbitResult,
    geometry: geo,
    accounting,
  };
}
