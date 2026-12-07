// 离线依赖版本决议核心。
// 仅依赖 Node 内置能力（本文件无任何 import），可同时被 Node 服务与浏览器页面复用。
// 输入结构：{ catalog: {pkg:[{version, dependencies?, peerDependencies?}]},
//            roots: {pkg: range}, pins: {pkg: 'x.y.z'}, lock: {pkg: 'x.y.z'} }

'use strict';

// ---------- 基础工具 ----------

const isObject = (v) => typeof v === 'object' && v !== null && !Array.isArray(v);

// 严格 x.y.z：非负整数三段，禁止前导零（0 本身允许），拒绝预发布/build。
function parseVersion(str, where) {
  if (typeof str !== 'string') {
    return { error: { code: 'BAD_VERSION', where, text: String(str), message: `${where} 需要字符串版本 x.y.z` } };
  }
  const m = /^(\d+)\.(\d+)\.(\d+)$/.exec(str);
  if (!m) {
    return { error: { code: 'BAD_VERSION', where, text: str, message: `${where} 的版本 "${str}" 不是严格 x.y.z` } };
  }
  const parts = [m[1], m[2], m[3]];
  for (const p of parts) {
    if (p.length > 1 && p[0] === '0') {
      return { error: { code: 'BAD_VERSION', where, text: str, message: `${where} 的版本 "${str}" 含前导零` } };
    }
  }
  return { tuple: parts.map(Number) };
}

const cmpTuple = (a, b) => (a[0] - b[0]) || (a[1] - b[1]) || (a[2] - b[2]);

// 按 Unicode 码点逐字符比较包名（JS 字符串默认顺序是 UTF-16 码元，需自行处理代理对）。
function cmpName(a, b) {
  const pa = [...a]; const pb = [...b];
  const n = Math.min(pa.length, pb.length);
  for (let i = 0; i < n; i += 1) {
    const d = pa[i].codePointAt(0) - pb[i].codePointAt(0);
    if (d !== 0) return d;
  }
  return pa.length - pb.length;
}

// 范围：单个 "=x.y.z"，或由空格连接的 < <= > >= 比较（交集）。
function parseRange(str, where) {
  if (typeof str !== 'string') {
    return { error: { code: 'BAD_RANGE', where, text: String(str), message: `${where} 的范围必须是字符串` } };
  }
  const tokens = str.trim().split(/\s+/).filter(Boolean);
  if (tokens.length === 0) {
    return { error: { code: 'BAD_RANGE', where, text: str, message: `${where} 的范围为空` } };
  }
  const comparators = [];
  for (const tok of tokens) {
    const m = /^(=|<=|>=|<|>)(\d+\.\d+\.\d+)$/.exec(tok);
    if (!m) {
      return { error: { code: 'BAD_RANGE', where, text: str, message: `${where} 的范围 "${str}" 含非法比较 "${tok}"` } };
    }
    const op = m[1];
    if (op === '=') {
      if (tokens.length !== 1) {
        return { error: { code: 'BAD_RANGE', where, text: str, message: `${where} 的精确范围 =x.y.z 不能与其他比较连接` } };
      }
    }
    const v = parseVersion(m[2], `${where} 的比较 "${tok}"`);
    if (v.error) return v;
    comparators.push({ op, tuple: v.tuple });
  }
  return { comparators };
}

function tupleSatisfies(tuple, comparators) {
  for (const c of comparators) {
    const d = cmpTuple(tuple, c.tuple);
    switch (c.op) {
      case '=': if (d !== 0) return false; break;
      case '<': if (!(d < 0)) return false; break;
      case '<=': if (!(d <= 0)) return false; break;
      case '>': if (!(d > 0)) return false; break;
      case '>=': if (!(d >= 0)) return false; break;
    }
  }
  return true;
}

// ---------- 输入校验：把损坏输入定位为 invalid，而不是 unsat ----------

function validate(input) {
  const errors = [];
  if (!isObject(input)) {
    return { errors: [{ code: 'BAD_INPUT', where: '$', message: '输入必须是对象' }] };
  }
  const catalog = input.catalog;
  if (!isObject(catalog)) {
    errors.push({ code: 'BAD_CATALOG', where: 'catalog', message: 'catalog 必须是包名到版本数组的对象' });
    return { errors };
  }

  const names = Object.keys(catalog);
  if (names.length > 8) {
    errors.push({ code: 'CATALOG_TOO_LARGE', where: 'catalog', message: `目录最多 8 个包，实际 ${names.length} 个` });
  }
  const model = new Map(); // pkg -> [{tuple, version, deps:Map(pkg,range), peers:Map}]

  for (const name of names) {
    const list = catalog[name];
    if (!Array.isArray(list)) {
      errors.push({ code: 'BAD_PACKAGE', where: `catalog.${name}`, message: `包 ${name} 的版本列表必须是数组` });
      continue;
    }
    if (list.length > 3) {
      errors.push({ code: 'TOO_MANY_VERSIONS', where: `catalog.${name}`, message: `包 ${name} 最多 3 个版本，实际 ${list.length} 个` });
    }
    const seen = new Set();
    const versions = [];
    for (const [i, entry] of list.entries()) {
      const where = `catalog.${name}[${i}]`;
      if (!isObject(entry)) {
        errors.push({ code: 'BAD_VERSION_ENTRY', where, message: `${where} 必须是版本对象` });
        continue;
      }
      const pv = parseVersion(entry.version, where + '.version');
      if (pv.error) { errors.push(pv.error); continue; }
      if (seen.has(entry.version)) {
        errors.push({ code: 'DUP_VERSION', where, text: entry.version, message: `包 ${name} 的版本 ${entry.version} 重复` });
        continue;
      }
      seen.add(entry.version);
      const deps = new Map();
      const peers = new Map();
      for (const [field, sink] of [['dependencies', deps], ['peerDependencies', peers]]) {
        const block = entry[field];
        if (block === undefined) continue;
        if (!isObject(block)) {
          errors.push({ code: 'BAD_DEPS', where: `${where}.${field}`, message: `${where}.${field} 必须是对象` });
          continue;
        }
        for (const [dep, range] of Object.entries(block)) {
          const pr = parseRange(range, `${where}.${field}.${dep}`);
          if (pr.error) { errors.push(pr.error); continue; }
          sink.set(dep, pr.comparators);
        }
      }
      versions.push({ tuple: pv.tuple, version: entry.version, deps, peers });
    }
    versions.sort((a, b) => cmpTuple(a.tuple, b.tuple));
    model.set(name, versions);
  }

  // 依赖引用的包必须存在于目录（未知包是损坏输入）；
  // 范围本身合法但目录内无匹配版本属于求解层 unsat，不在此报错。
  for (const name of names) {
    for (const [i, v] of (model.get(name) || []).entries()) {
      for (const dep of v.deps.keys()) {
        if (!model.has(dep)) {
          errors.push({ code: 'UNKNOWN_PACKAGE', where: `catalog.${name}[${i}].dependencies.${dep}`, text: dep, message: `包 ${name}@${v.version} 依赖未知包 ${dep}` });
        }
      }
      for (const dep of v.peers.keys()) {
        if (!model.has(dep)) {
          errors.push({ code: 'UNKNOWN_PACKAGE', where: `catalog.${name}[${i}].peerDependencies.${dep}`, text: dep, message: `包 ${name}@${v.version} 的 peer 指向未知包 ${dep}` });
        }
      }
    }
  }

  const checkTable = (table, label, allowRange) => {
    if (table === undefined) return new Map();
    if (!isObject(table)) {
      errors.push({ code: 'BAD_TABLE', where: label, message: `${label} 必须是对象` });
      return new Map();
    }
    const out = new Map();
    for (const [pkg, spec] of Object.entries(table)) {
      const where = `${label}.${pkg}`;
      if (!model.has(pkg)) {
        errors.push({ code: 'UNKNOWN_PACKAGE', where, text: pkg, message: `${label} 引用未知包 ${pkg}` });
        continue;
      }
      if (allowRange) {
        const pr = parseRange(spec, where);
        if (pr.error) { errors.push(pr.error); continue; }
        // 合法范围但目录内无匹配版本：留给求解层判 unsat。
        out.set(pkg, pr.comparators);
      } else {
        const pv = parseVersion(spec, where);
        if (pv.error) { errors.push(pv.error); continue; }
        if (!model.get(pkg).some((cand) => cmpTuple(cand.tuple, pv.tuple) === 0)) {
          errors.push({ code: 'UNKNOWN_VERSION', where, text: spec, message: `${where} 固定/锁定的版本 ${spec} 不在目录中` });
        }
        out.set(pkg, pv.tuple);
      }
    }
    return out;
  };

  const roots = checkTable(input.roots, 'roots', true);
  const pinTuples = checkTable(input.pins, 'pins', false);
  const lockTuples = checkTable(input.lock, 'lock', false);

  if (errors.length) return { errors };
  return { model, names, roots, pinTuples, lockTuples };
}

// ---------- 求解 ----------

// 对一份固定的根约束集合，枚举所有合法选择（目录 ≤8 包、每包 ≤3 版本，规模可控）。
// 合法选择 = 恰好是根沿普通依赖可达闭包，每包一个版本，满足所有普通依赖、
// peer（仅约束已引入包；缺 peer 即冲突，不自动补装）与 pins（仅约束已引入包）。
function enumerateSolutions(model, names, rootComps, pinTuples) {
  const rootNames = [...rootComps.keys()];
  const solutions = [];

  const rec = (idx, chosen) => {
    if (idx === names.length) {
      // 计算普通依赖可达闭包：只沿“已选”包的普通依赖行走；
      // 依赖目标未被选择时它不会进入 reach，随后的等值检查会拒绝该选择。
      const reach = new Set();
      const stack = rootNames.filter((p) => chosen.has(p));
      while (stack.length) {
        const pkg = stack.pop();
        if (reach.has(pkg)) continue;
        reach.add(pkg);
        for (const dep of chosen.get(pkg).deps.keys()) {
          if (chosen.has(dep) && !reach.has(dep)) stack.push(dep);
        }
      }
      // 闭包必须恰好等于已选集合：不可有不可达选择，也不可有未决的可达包。
      if (chosen.size !== reach.size) return;
      for (const pkg of chosen.keys()) if (!reach.has(pkg)) return;

      // 根范围、普通依赖范围、peer 与 pin 全部复核。
      for (const [pkg, comps] of rootComps) {
        if (!tupleSatisfies(chosen.get(pkg).tuple, comps)) return;
      }
      for (const [pkg, v] of chosen) {
        for (const [dep, comps] of v.deps) {
          if (!chosen.has(dep) || !tupleSatisfies(chosen.get(dep).tuple, comps)) return;
        }
        for (const [peer, comps] of v.peers) {
          if (!chosen.has(peer)) return; // 缺 peer 是冲突，不自动补装
          if (!tupleSatisfies(chosen.get(peer).tuple, comps)) return;
        }
        if (pinTuples.has(pkg) && cmpTuple(v.tuple, pinTuples.get(pkg)) !== 0) return;
      }
      solutions.push(new Map(chosen));
      return;
    }
    const pkg = names[idx];
    const versions = model.get(pkg);
    // 分支 1：缺席（根包不可缺席；缺席小于任何版本，作为字典序最小的分支先试）。
    if (!rootNames.includes(pkg)) {
      rec(idx + 1, chosen);
    }
    // 分支 2..：选某个版本，版本升序枚举。
    for (const v of versions) {
      chosen.set(pkg, v);
      rec(idx + 1, chosen);
      chosen.delete(pkg);
    }
  };
  rec(0, new Map());
  return solutions;
}

// 旧锁改动代价：锁中包被移除或版本变化各计一次；新引入未锁定包不计。
function changeCost(sol, lockTuples) {
  let cost = 0;
  for (const [pkg, tuple] of lockTuples) {
    const v = sol.get(pkg);
    if (!v || cmpTuple(v.tuple, tuple) !== 0) cost += 1;
  }
  return cost;
}

// 同代价平局：全目录包名按 Unicode 码点排序，每包版本按三段整数比较，
// 缺席小于任何版本，取版本序列字典序最大者。
function versionVector(sol, names, model) {
  const sorted = [...names].sort(cmpName);
  return sorted.map((name) => {
    const v = sol.get(name);
    if (!v) return null; // 缺席
    const rank = model.get(name).findIndex((c) => c.version === v.version);
    return rank + 1; // 缺席=0，版本按目录内升序排名 1..n
  });
}

function pickBest(solutions, names, model, lockTuples) {
  let best = null;
  let bestCost = Infinity;
  let bestVec = null;
  for (const sol of solutions) {
    const cost = changeCost(sol, lockTuples);
    const vec = versionVector(sol, names, model);
    if (best === null || cost < bestCost || (cost === bestCost && lexGreater(vec, bestVec))) {
      best = sol; bestCost = cost; bestVec = vec;
    }
  }
  return { best, bestCost };
}

function lexGreater(a, b) {
  for (let i = 0; i < a.length; i += 1) {
    const x = a[i] === null ? -1 : a[i];
    const y = b[i] === null ? -1 : b[i];
    if (x !== y) return x > y;
  }
  return false;
}

// conflictRoots：按包名顺序逐个尝试删根约束；剩余仍无解才真的删掉，
// 反复到不能再删。结果是删除极小集（删任何一项即恢复可解），不声称最小基数。
function findConflictRoots(model, names, rootComps, pinTuples) {
  const kept = new Map(rootComps);
  // eslint-disable-next-line no-constant-condition
  while (true) {
    let removedAny = false;
    for (const pkg of [...kept.keys()].sort(cmpName)) {
      const trial = new Map(kept);
      trial.delete(pkg);
      const sols = enumerateSolutions(model, names, trial, pinTuples);
      if (sols.length === 0) {
        kept.delete(pkg);
        removedAny = true;
      }
    }
    if (!removedAny) break;
  }
  // 空根必然可解（空选择）；kept 中剩余的根就是需要删除的冲突根。
  return [...kept.keys()].sort(cmpName);
}

function selectionToObject(sol) {
  const out = {};
  for (const [pkg, v] of [...sol.entries()].sort((a, b) => cmpName(a[0], b[0]))) {
    out[pkg] = v.version;
  }
  return out;
}

// ---------- 公开入口 ----------

// 一次校验 + 全量枚举，供 resolveVersions 与 explainCandidates 共用。
function analyze(input) {
  const v = validate(input);
  if (v.errors) return { invalid: v.errors };
  const { model, names, roots, pinTuples, lockTuples } = v;
  const solutions = enumerateSolutions(model, names, roots, pinTuples);
  return { model, names, roots, pinTuples, lockTuples, solutions };
}

export function resolveVersions(input) {
  const a = analyze(input);
  if (a.invalid) {
    return { status: 'invalid', selection: null, changedCount: 0, conflictRoots: [], errors: a.invalid };
  }
  const { model, names, roots, pinTuples, lockTuples, solutions } = a;
  if (solutions.length === 0) {
    return {
      status: 'unsat',
      selection: null,
      changedCount: 0,
      conflictRoots: findConflictRoots(model, names, roots, pinTuples),
      errors: [],
    };
  }
  const { best, bestCost } = pickBest(solutions, names, model, lockTuples);
  return {
    status: 'resolved',
    selection: selectionToObject(best),
    changedCount: bestCost,
    conflictRoots: [],
    errors: [],
  };
}

// 供 UI/测试复用的解释工具：给出每个候选版本被排除的原因。
export function explainCandidates(input) {
  const a = analyze(input);
  if (a.invalid) return { status: 'invalid', errors: a.invalid, packages: [] };
  const { model, names, roots, pinTuples, lockTuples, solutions } = a;
  const result = resolveVersions(input);

  // 每个 (包, 版本) 是否出现在至少一个合法完整解中。
  const feasible = new Map();
  for (const sol of solutions) {
    for (const [pkg, ver] of sol) {
      const key = `${pkg}@${ver.version}`;
      feasible.set(key, (feasible.get(key) || 0) + 1);
    }
  }

  const packages = names.map((name) => {
    const versions = model.get(name).map((cand) => {
      const reasons = [];
      if (roots.has(name) && !tupleSatisfies(cand.tuple, roots.get(name))) {
        reasons.push('不满足根范围约束');
      }
      if (pinTuples.has(name) && cmpTuple(cand.tuple, pinTuples.get(name)) !== 0) {
        reasons.push('被 pin 排除（pin 只约束被引入的包）');
      }
      for (const [dep, comps] of cand.deps) {
        if (!model.get(dep).some((c) => tupleSatisfies(c.tuple, comps))) {
          reasons.push(`其依赖 ${dep} 的范围在目录中无匹配版本`);
        }
      }
      for (const [peer, comps] of cand.peers) {
        if (!model.get(peer).some((c) => tupleSatisfies(c.tuple, comps))) {
          reasons.push(`其 peer ${peer} 的范围在目录中无匹配版本`);
        }
      }
      if (lockTuples.has(name) && cmpTuple(cand.tuple, lockTuples.get(name)) === 0) {
        reasons.push('与旧锁一致（零改动候选）');
      }
      const key = `${name}@${cand.version}`;
      const inAnySolution = feasible.has(key);
      if (!inAnySolution && !reasons.some((r) => r.includes('无匹配版本') || r.includes('根范围') || r.includes('pin'))) {
        reasons.push('不存在包含该候选的合法完整解（依赖闭包或 peer 联合约束下被排除）');
      }
      return {
        version: cand.version,
        selected: result.status === 'resolved' && result.selection[name] === cand.version,
        reachableInResult: result.status === 'resolved' && Object.prototype.hasOwnProperty.call(result.selection, name),
        inAnySolution,
        reasons,
        dependencies: [...cand.deps.keys()],
        peerDependencies: [...cand.peers.keys()],
      };
    });
    return {
      name,
      isRoot: roots.has(name),
      locked: lockTuples.has(name) ? model.get(name).find((c) => cmpTuple(c.tuple, lockTuples.get(name)) === 0).version : null,
      pinned: pinTuples.has(name) ? model.get(name).find((c) => cmpTuple(c.tuple, pinTuples.get(name)) === 0).version : null,
      versions,
    };
  });
  return { status: result.status, result, packages };
}
