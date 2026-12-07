// 纯状态模型：浏览器界面与 tests/editor.test.mjs 共用。
// 不接触 DOM、不发请求；所有编辑操作返回新状态（不可变更新），
// 成布完全由 threading/tieup/treadling 计算，不使用任何预制图片。

export const LIMITS = { shafts: 4, treadles: 4, picks: 12, warps: 24 };

export function cloneProject(p) {
  return {
    ...p,
    threading: [...p.threading],
    treadling: [...p.treadling],
    tieup: p.tieup.map((row) => [...row]),
    target: p.target.map((row) => row.map((v) => v)),
    locks: {
      tieup: p.locks.tieup.map((l) => ({ ...l })),
      treadling: p.locks.treadling.map((l) => ({ ...l })),
    },
  };
}

// cloth[pick][warp] = tieup[treadling[pick]][threading[warp]]，1 经在上，0 纬在上。
export function computeCloth(p) {
  return p.treadling.map((treadle, pick) =>
    p.threading.map((shaft) => p.tieup[treadle][shaft]),
  );
}

// 解释一个成布格由哪根经线、哪个综框、本纬哪个踏板共同决定。
export function cellExplanation(p, pick, warp) {
  const shaft = p.threading[warp];
  const treadle = p.treadling[pick];
  const bit = p.tieup[treadle][shaft];
  return {
    pick,
    warp,
    shaft,
    treadle,
    bit,
    warpUp: bit === 1,
    text:
      `纬次 ${pick} × 经线 ${warp}：经线属综框 ${shaft}，本纬踩踏板 ${treadle}，` +
      `tieup[${treadle}][${shaft}]=${bit}（${bit === 1 ? '经线在上' : '纬线在上'}）`,
  };
}

export function setThreading(p, warp, shaft) {
  const q = cloneProject(p);
  q.threading[warp] = shaft;
  return q;
}

export function cycleThreading(p, warp) {
  return setThreading(p, warp, (p.threading[warp] + 1) % p.shafts);
}

export function setTieupBit(p, treadle, shaft, value) {
  if (value !== 0 && value !== 1) {
    throw new Error(`tieup bit must be 0 or 1, got ${String(value)}`);
  }
  const q = cloneProject(p);
  q.tieup[treadle][shaft] = value;
  return q;
}

export function toggleTieup(p, treadle, shaft) {
  return setTieupBit(p, treadle, shaft, p.tieup[treadle][shaft] === 1 ? 0 : 1);
}

export function setTreadling(p, pick, treadle) {
  const q = cloneProject(p);
  q.treadling[pick] = treadle;
  return q;
}

export function cycleTreadling(p, pick) {
  return setTreadling(p, pick, (p.treadling[pick] + 1) % p.treadles);
}

// 目标层取值循环：null（不约束）→ 1（经在上）→ 0（纬在上）→ null。
export function cycleTarget(p, pick, warp) {
  const cur = p.target[pick][warp];
  const next = cur === null ? 1 : cur === 1 ? 0 : null;
  return setTargetCell(p, pick, warp, next);
}

export function setTargetCell(p, pick, warp, value) {
  if (value !== null && value !== 0 && value !== 1) {
    throw new Error(`target cell must be null, 0 or 1, got ${String(value)}`);
  }
  const q = cloneProject(p);
  q.target[pick][warp] = value;
  return q;
}

export function tieupLockValue(p, treadle, shaft) {
  const hit = p.locks.tieup.find(
    (l) => l.treadle === treadle && l.shaft === shaft,
  );
  return hit ? hit.value : null;
}

export function treadlingLockValue(p, pick) {
  const hit = p.locks.treadling.find((l) => l.pick === pick);
  return hit ? hit.treadle : null;
}

// 切换踏盘位锁定：未锁则锁定当前值，已锁则解除。
export function toggleTieupLock(p, treadle, shaft) {
  const q = cloneProject(p);
  q.locks.tieup = q.locks.tieup.filter(
    (l) => !(l.treadle === treadle && l.shaft === shaft),
  );
  const existing = tieupLockValue(p, treadle, shaft);
  if (existing === null) {
    q.locks.tieup.push({ treadle, shaft, value: p.tieup[treadle][shaft] });
  }
  return q;
}

// 切换纬次踏板锁定：未锁则锁定当前踏板，已锁则解除。
export function toggleTreadlingLock(p, pick) {
  const q = cloneProject(p);
  q.locks.treadling = q.locks.treadling.filter((l) => l.pick !== pick);
  if (treadlingLockValue(p, pick) === null) {
    q.locks.treadling.push({ pick, treadle: p.treadling[pick] });
  }
  return q;
}

export function clothMatchesTarget(cloth, target) {
  for (let i = 0; i < target.length; i++) {
    for (let w = 0; w < target[i].length; w++) {
      const want = target[i][w];
      if (want !== null && cloth[i][w] !== want) return false;
    }
  }
  return true;
}

// 与 Go 端 validateProject 同口径的前端校验，返回错误字符串或 null。
export function validateProject(p) {
  if (!Number.isInteger(p.shafts) || p.shafts < 1 || p.shafts > LIMITS.shafts)
    return `shafts must be in 1..${LIMITS.shafts}`;
  if (!Number.isInteger(p.treadles) || p.treadles < 1 || p.treadles > LIMITS.treadles)
    return `treadles must be in 1..${LIMITS.treadles}`;
  const warps = p.threading.length;
  if (warps < 1 || warps > LIMITS.warps) return `warp count must be in 1..${LIMITS.warps}`;
  const picks = p.treadling.length;
  if (picks < 1 || picks > LIMITS.picks) return `pick count must be in 1..${LIMITS.picks}`;
  for (let w = 0; w < warps; w++) {
    const s = p.threading[w];
    if (!Number.isInteger(s) || s < 0 || s >= p.shafts)
      return `threading[${w}] shaft ${s} out of range`;
  }
  for (let i = 0; i < picks; i++) {
    const t = p.treadling[i];
    if (!Number.isInteger(t) || t < 0 || t >= p.treadles)
      return `treadling[${i}] treadle ${t} out of range`;
  }
  if (p.tieup.length !== p.treadles) return "tieup row count mismatch";
  for (let t = 0; t < p.treadles; t++) {
    if (p.tieup[t].length !== p.shafts) return `tieup[${t}] column count mismatch`;
    for (let s = 0; s < p.shafts; s++) {
      const v = p.tieup[t][s];
      if (v !== 0 && v !== 1) return `tieup[${t}][${s}] must be 0 or 1`;
    }
  }
  if (p.target.length !== picks) return "target row count mismatch";
  for (let i = 0; i < picks; i++) {
    if (p.target[i].length !== warps) return `target[${i}] column count mismatch`;
    for (let w = 0; w < warps; w++) {
      const v = p.target[i][w];
      if (v !== null && v !== 0 && v !== 1) return `target[${i}][${w}] must be 0, 1 or null`;
    }
  }
  return null;
}
