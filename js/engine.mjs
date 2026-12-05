// 格律扫描核心引擎（纯 JavaScript，无 DOM / 网络依赖）。
// 浏览器页面与 Node 测试共用本模块：词序解析、跨词边界、省音来源映射、
// 读法组合枚举、格律模板联配、最小偏离、锁定过滤与会话序列化都在这里。

export const STRESS_WEAK = 0;
export const STRESS_STRONG = 1;
export const SESSION_KEY = 'vellanic-metric-scan:session:v1';
export const MAX_CANDIDATES = 120000;

// 格律模板：foot 为一个音步的重音序列，pattern(n) 把音步循环铺到 n 个音节。
export const METERS = {
  iambic: {
    id: 'iambic',
    name: '弱强格（抑扬格）',
    short: '弱 → 强',
    foot: [STRESS_WEAK, STRESS_STRONG]
  },
  trochaic: {
    id: 'trochaic',
    name: '强弱格（扬抑格）',
    short: '强 → 弱',
    foot: [STRESS_STRONG, STRESS_WEAK]
  }
};

export function meterPattern(meter, n) {
  const foot = meter?.foot ?? METERS.iambic.foot;
  return Array.from({ length: Math.max(0, n) }, (_, i) => foot[i % foot.length]);
}

export function readingStresses(reading) {
  if (Array.isArray(reading?.stresses)) return reading.stresses.slice();
  return (reading?.syllables ?? []).map((s) => s.stress);
}

export function boundaryKey(aUid, bUid) {
  return `${aUid}>>${bUid}`;
}

export function createUidFactory(prefix = 'u') {
  let n = 0;
  return () => `${prefix}${++n}`;
}

// ---------------------------------------------------------------------------
// 词典索引
// ---------------------------------------------------------------------------

export function indexDictionary(data) {
  if (data && data.byId instanceof Map) return data; // 已经是索引
  const words = data?.words ?? [];
  const rules = data?.elisionRules ?? [];
  const pauseTypes = data?.pauseTypes ?? [];
  const byId = new Map();
  const byText = new Map();
  for (const w of words) {
    byId.set(w.id, w);
    if (w.text) byText.set(String(w.text).toLowerCase(), w);
  }
  const rulesById = new Map(rules.map((r) => [r.id, r]));
  const pauseTypesById = new Map(pauseTypes.map((p) => [p.id, p]));
  return { data, words, rules, pauseTypes, byId, byText, rulesById, pauseTypesById };
}

export function defaultRules(index) {
  return Object.fromEntries((index.rules ?? []).map((r) => [r.id, r.enabledByDefault !== false]));
}

// ---------------------------------------------------------------------------
// 诗行解析（独立词序输入）
// ---------------------------------------------------------------------------

const TOKEN_RE = /[A-Za-z]+(?:['’][A-Za-z]+)?/g;

export function tokenizeLine(text) {
  return String(text ?? '').match(TOKEN_RE) ?? [];
}

// 把学生输入的短诗行切成词片；词典中没有的词进入 unknown，不臆造读音。
export function parseLine(text, data, nextUid = createUidFactory('tok')) {
  const index = indexDictionary(data);
  const tokens = tokenizeLine(text).map((raw) => {
    const key = raw.toLowerCase();
    const entry = index.byText.get(key);
    return { raw, key, wordId: entry ? entry.id : null };
  });
  const items = [];
  const unknown = [];
  for (const t of tokens) {
    if (t.wordId) items.push({ uid: nextUid(), kind: 'word', wordId: t.wordId });
    else unknown.push(t.raw);
  }
  return { tokens, items, unknown };
}

// 课堂材料 -> 编辑状态。uid 由材料 id 与词序确定性生成，便于保存恢复与测试。
export function lessonToState(lesson, data = {}) {
  const index = indexDictionary(data);
  const items = [];
  const elisions = {};
  (lesson.words ?? []).forEach((wordId, i) => {
    const wuid = `${lesson.id}-w${i}`;
    items.push({ uid: wuid, kind: 'word', wordId });
    const pause = (lesson.pauses ?? []).find((p) => p.afterWord === i);
    if (pause) {
      items.push({
        uid: `${lesson.id}-p${i}`,
        kind: 'pause',
        pauseType: pause.type ?? 'caesura'
      });
    }
  });
  for (const e of lesson.elisions ?? []) {
    const [a, b] = e.betweenWords;
    elisions[boundaryKey(`${lesson.id}-w${a}`, `${lesson.id}-w${b}`)] = { ruleId: e.ruleId };
  }
  const rules = { ...defaultRules(index), ...(lesson.rules ?? {}) };
  return createState({
    meterId: lesson.meterId ?? 'iambic',
    rules,
    items,
    elisions,
    text: lesson.line ?? (lesson.words ?? []).join(' '),
    lessonId: lesson.id ?? null
  });
}

// ---------------------------------------------------------------------------
// 状态与纯编辑操作
// ---------------------------------------------------------------------------

export function createState(overrides = {}) {
  return {
    app: 'vellanic-metric-scan',
    version: 1,
    meterId: 'iambic',
    rules: {},
    items: [], // {uid, kind:'word', wordId} | {uid, kind:'pause', pauseType}
    elisions: {}, // boundaryKey -> { ruleId }
    locks: {}, // word uid -> { readingId, wordId }
    text: '',
    lessonId: null,
    selectedUid: null,
    viewingId: null,
    ...overrides
  };
}

export function cloneState(s) {
  return {
    ...s,
    rules: { ...(s.rules ?? {}) },
    items: (s.items ?? []).map((i) => ({ ...i })),
    elisions: Object.fromEntries(Object.entries(s.elisions ?? {}).map(([k, v]) => [k, { ...v }])),
    locks: Object.fromEntries(Object.entries(s.locks ?? {}).map(([k, v]) => [k, { ...v }]))
  };
}

// 计算当前排列中“相邻词片”形成的跨词边界。停顿片插在两词之间时，
// 两词不再直接相邻，省音边界自然消失。
export function computeBoundaries(items, index, rules = {}) {
  const out = [];
  for (let i = 0; i < items.length - 1; i += 1) {
    const a = items[i];
    const b = items[i + 1];
    if (a.kind !== 'word' || b.kind !== 'word') continue;
    const wa = index.byId.get(a.wordId);
    const wb = index.byId.get(b.wordId);
    if (!wa || !wb) continue;
    const endV = wa.edgeVowels?.end;
    const startV = wb.edgeVowels?.start;
    const matchRuleIds = index.rules
      .filter((r) => rules[r.id] !== false)
      .filter((r) => r.finalVowels.includes(endV) && r.initialVowels.includes(startV))
      .map((r) => r.id);
    out.push({
      key: boundaryKey(a.uid, b.uid),
      aUid: a.uid,
      bUid: b.uid,
      aWordId: a.wordId,
      bWordId: b.wordId,
      endVowel: endV,
      startVowel: startV,
      eligible: matchRuleIds.length > 0,
      matchRuleIds
    });
  }
  return out;
}

// 结构变化（拖动 / 插入停顿 / 改规则）后重算边界，清理失效省音与锁。
// 锁按 uid 保留：只要词片 uid 与 wordId 身份未变，选择就继续生效。
export function reconcileState(state, dataOrIndex) {
  const index = indexDictionary(dataOrIndex);
  const next = cloneState(state);
  const boundaries = computeBoundaries(next.items, index, next.rules ?? {});
  const valid = new Map(boundaries.map((b) => [b.key, b]));
  const notices = [];

  for (const key of Object.keys(next.elisions)) {
    const mark = next.elisions[key];
    const b = valid.get(key);
    if (!b) {
      delete next.elisions[key];
      notices.push({ type: 'elision-boundary-gone', key });
    } else if (!b.matchRuleIds.includes(mark?.ruleId)) {
      delete next.elisions[key];
      notices.push({ type: 'elision-rule-disallowed', key, ruleId: mark?.ruleId });
    }
  }
  const wordUids = new Set(next.items.filter((i) => i.kind === 'word').map((i) => i.uid));
  for (const uid of Object.keys(next.locks)) {
    if (!wordUids.has(uid)) {
      delete next.locks[uid];
      notices.push({ type: 'lock-dropped', uid });
    }
  }
  return { state: next, notices, boundaries };
}

export function setMeterId(state, meterId) {
  if (!METERS[meterId]) return state;
  return { ...state, meterId };
}

export function setRuleEnabled(state, ruleId, enabled) {
  return { ...state, rules: { ...(state.rules ?? {}), [ruleId]: !!enabled } };
}

export function replaceItems(state, items, text = state.text) {
  return { ...state, items: items.map((i) => ({ ...i })), text, elisions: {}, locks: {}, selectedUid: null, viewingId: null };
}

export function appendItem(state, item) {
  return { ...state, items: [...state.items, { ...item }] };
}

// 纯词序重排：uid 为被拖动的词片，beforeIndex 是拖动前 items 数组中
// “插入位置之前”的片下标（指针越过某片中心时取该片下标；末尾取 length）。
export function reorderItems(items, uid, beforeIndex) {
  const from = items.findIndex((i) => i.uid === uid);
  if (from < 0) return items.map((i) => ({ ...i }));
  const moved = items[from];
  const without = items.filter((i) => i.uid !== uid);
  let target = Number.isInteger(beforeIndex) ? beforeIndex : without.length;
  if (from < target) target -= 1; // 原下标位移修正
  target = Math.max(0, Math.min(target, without.length));
  const next = without.map((i) => ({ ...i }));
  next.splice(target, 0, { ...moved });
  return next;
}

export function reorderItem(state, uid, beforeIndex) {
  return { ...state, items: reorderItems(state.items, uid, beforeIndex) };
}

export function insertAt(state, index, item) {
  const items = state.items.map((i) => ({ ...i }));
  const at = Math.max(0, Math.min(index, items.length));
  items.splice(at, 0, { ...item });
  return { ...state, items };
}

export function removeUid(state, uid) {
  return { ...state, items: state.items.filter((i) => i.uid !== uid) };
}

export function setElisionMark(state, key, mark) {
  const elisions = { ...(state.elisions ?? {}) };
  if (mark == null) delete elisions[key];
  else elisions[key] = { ...mark };
  return { ...state, elisions };
}

// 在某个当前边界上切换省音；应用时选用第一条当前允许的规则。
export function toggleElisionAt(state, key, dataOrIndex) {
  const index = indexDictionary(dataOrIndex);
  const boundaries = computeBoundaries(state.items, index, state.rules ?? {});
  const b = boundaries.find((x) => x.key === key);
  if (!b || !b.eligible) return state;
  if (state.elisions?.[key]) return setElisionMark(state, key, null);
  const ruleId = b.matchRuleIds[0];
  return setElisionMark(state, key, { ruleId });
}

// 锁定/解锁某个词实例的具体读法。锁只约束该词，其余词仍参与全组合枚举。
export function toggleLockReading(state, uid, readingId, wordId) {
  const locks = { ...(state.locks ?? {}) };
  const cur = locks[uid];
  if (cur && cur.readingId === readingId && cur.wordId === wordId) delete locks[uid];
  else locks[uid] = { readingId, wordId };
  return { ...state, locks };
}

export function setViewingId(state, viewingId) {
  return { ...state, viewingId };
}

export function setSelectedUid(state, selectedUid) {
  return { ...state, selectedUid };
}

// ---------------------------------------------------------------------------
// 候选枚举与格律联配
// ---------------------------------------------------------------------------

function* cartesian(lists) {
  if (lists.length === 0) {
    yield [];
    return;
  }
  const [first, ...rest] = lists;
  for (const x of first) {
    for (const tail of cartesian(rest)) yield [x, ...tail];
  }
}

function mergeStress(units, policy) {
  if (policy === 'right') return units[units.length - 1].stress;
  if (policy === 'left') return units[0].stress;
  return Math.max(...units.map((u) => u.stress)); // strong-if-either
}

function sourceOf(u) {
  return {
    uid: u.uid,
    wordId: u.wordId,
    wordText: u.wordText,
    pos: u.pos ?? '',
    gloss: u.gloss ?? '',
    readingId: u.readingId,
    readingLabel: u.readingLabel,
    syllableIndex: u.syllableIndex,
    syllableText: u.syllableText,
    vowel: u.vowel,
    stress: u.stress
  };
}

// 依据一份读法组合与省音边，构造带双来源（或多来源）映射的音节槽序列。
function buildSlots(combo, boundaries, elisions, index, warnings) {
  const units = [];
  const unitKey = new Map();
  for (const choice of combo) {
    const { o, r } = choice;
    r.syllables.forEach((sy, si) => {
      const u = {
        order: units.length,
        uid: o.wi.uid,
        wordId: o.entry.id,
        wordText: o.entry.text,
        pos: o.entry.pos ?? '',
        gloss: o.entry.gloss ?? '',
        readingId: r.id,
        readingLabel: r.label,
        syllableIndex: si,
        syllableText: sy.text,
        vowel: sy.vowel,
        stress: sy.stress
      };
      units.push(u);
      unitKey.set(`${o.wi.uid}#${si}`, u);
    });
  }

  const parent = new Map(units.map((u) => [u, u]));
  const find = (u) => {
    let root = u;
    while (parent.get(root) !== root) root = parent.get(root);
    let cur = u;
    while (parent.get(cur) !== cur) {
      const next = parent.get(cur);
      parent.set(cur, root);
      cur = next;
    }
    return root;
  };
  const union = (a, b) => {
    const ra = find(a);
    const rb = find(b);
    if (ra !== rb) parent.set(rb, ra);
  };

  const appliedEdges = [];
  for (const b of boundaries) {
    const mark = elisions[b.key];
    if (!mark) continue;
    const leftChoice = combo.find((c) => c.o.wi.uid === b.aUid);
    const rightChoice = combo.find((c) => c.o.wi.uid === b.bUid);
    if (!leftChoice || !rightChoice) continue;
    const leftLast = leftChoice.r.syllables.length - 1;
    const rightFirst = 0;
    const uA = unitKey.get(`${b.aUid}#${leftLast}`);
    const uB = unitKey.get(`${b.bUid}#${rightFirst}`);
    if (!uA || !uB) continue;
    const rule = index.rulesById.get(mark.ruleId);
    const ruleOk = rule && b.matchRuleIds.includes(mark.ruleId);
    if (!ruleOk) {
      warnings.push({ type: 'elision-invalid', key: b.key, ruleId: mark.ruleId });
      continue;
    }
    union(uA, uB);
    appliedEdges.push({ key: b.key, ruleId: mark.ruleId, policy: rule.stressPolicy ?? 'strong-if-either', uA, uB });
  }

  const groups = [];
  const groupByRoot = new Map();
  for (const u of units) {
    const root = find(u);
    let g = groupByRoot.get(root);
    if (!g) {
      g = { units: [], edges: [] };
      groupByRoot.set(root, g);
      groups.push(g);
    }
    g.units.push(u);
  }
  for (const e of appliedEdges) {
    const g = groupByRoot.get(find(e.uA));
    if (g) g.edges.push({ key: e.key, ruleId: e.ruleId, policy: e.policy });
  }

  return groups.map((g, i) => ({
    index: i,
    kind: g.units.length > 1 ? 'merged' : 'single',
    text: g.units.map((u) => u.syllableText).join(''),
    stress: mergeStress(g.units, g.edges[0]?.policy),
    sources: g.units.map(sourceOf),
    edges: g.edges
  }));
}

// 主扫描：返回全部（受锁约束的）候选、最佳偏离、逐词读法统计与边界视图。
export function scanState(state, dataOrIndex) {
  const index = indexDictionary(dataOrIndex);
  const meter = state.meter ?? METERS[state.meterId] ?? METERS.iambic;
  const rules = state.rules ?? {};
  const warnings = [];

  const wordItems = (state.items ?? []).filter((i) => i.kind === 'word');
  const pauseItems = (state.items ?? []).filter((i) => i.kind === 'pause');
  const boundaries = computeBoundaries(state.items ?? [], index, rules);
  const boundaryViews = boundaries.map((b) => ({
    ...b,
    elided: !!state.elisions?.[b.key],
    elision: state.elisions?.[b.key] ?? null,
    ruleName: index.rulesById.get(state.elisions?.[b.key]?.ruleId)?.name ?? null
  }));

  const optionLists = [];
  const wordsView = [];
  for (const wi of wordItems) {
    const entry = index.byId.get(wi.wordId);
    if (!entry) {
      return { ok: false, error: `unknown-word:${wi.wordId}`, warnings, meter, boundaries: boundaryViews, words: [], candidates: [] };
    }
    const lock = state.locks?.[wi.uid] ?? null;
    let readings = entry.readings;
    let lockActive = false;
    let lockStale = false;
    if (lock) {
      if (lock.wordId === wi.wordId) {
        const filtered = entry.readings.filter((r) => r.id === lock.readingId);
        if (filtered.length > 0) {
          readings = filtered;
          lockActive = true;
        } else {
          warnings.push({ type: 'lock-reading-missing', uid: wi.uid, readingId: lock.readingId });
        }
      } else {
        lockStale = true;
        warnings.push({ type: 'lock-identity-mismatch', uid: wi.uid });
      }
    }
    optionLists.push({ wi, entry, readings });
    wordsView.push({
      uid: wi.uid,
      wordId: entry.id,
      text: entry.text,
      gloss: entry.gloss ?? '',
      pos: entry.pos ?? '',
      readings: entry.readings.map((r) => ({ id: r.id, label: r.label, stresses: readingStresses(r) })),
      lock: lock && lock.wordId === wi.wordId ? lock : null,
      lockActive,
      lockStale
    });
  }

  const pauseViews = pauseItems.map((p) => ({
    uid: p.uid,
    pauseType: p.pauseType ?? 'caesura',
    typeDef: index.pauseTypesById.get(p.pauseType ?? 'caesura') ?? null
  }));

  let totalCombos = 1;
  for (const o of optionLists) totalCombos *= Math.max(1, o.readings.length);

  const candidates = [];
  let truncated = false;
  const lists = optionLists.map((o) => o.readings.map((r) => ({ o, r })));
  for (const combo of cartesian(lists)) {
    if (candidates.length >= MAX_CANDIDATES) {
      truncated = true;
      break;
    }
    const slots = buildSlots(combo, boundaries, state.elisions ?? {}, index, warnings);
    const stresses = slots.map((s) => s.stress);
    const target = meterPattern(meter, slots.length);
    const mismatches = [];
    for (let i = 0; i < slots.length; i += 1) {
      if (stresses[i] !== target[i]) {
        mismatches.push({ index: i, actual: stresses[i], expected: target[i] });
      }
    }
    const assignment = combo.map((c) => ({
      uid: c.o.wi.uid,
      wordId: c.o.entry.id,
      wordText: c.o.entry.text,
      readingId: c.r.id,
      readingLabel: c.r.label,
      stresses: readingStresses(c.r)
    }));
    candidates.push({
      id: `c:${assignment.map((a) => `${a.uid}=${a.readingId}`).join('|')}`,
      assignment,
      slots,
      stresses,
      target,
      mismatches,
      score: mismatches.length,
      exact: mismatches.length === 0
    });
  }

  const exactCandidates = candidates.filter((c) => c.exact);
  const bestScore = candidates.length ? Math.min(...candidates.map((c) => c.score)) : null;
  const bestCandidates = candidates.filter((c) => c.score === bestScore);

  const byWord = {};
  for (const wv of wordsView) {
    byWord[wv.uid] = Object.fromEntries(wv.readings.map((r) => [r.id, { candidates: 0, exact: 0, best: 0 }]));
  }
  for (const c of candidates) {
    for (const a of c.assignment) {
      const st = byWord[a.uid]?.[a.readingId];
      if (!st) continue;
      st.candidates += 1;
      if (c.exact) st.exact += 1;
      if (c.score === bestScore) st.best += 1;
    }
  }

  return {
    ok: true,
    meter: { id: meter.id ?? state.meterId ?? 'custom', name: meter.name ?? meter.id, short: meter.short ?? '', foot: meter.foot ?? METERS.iambic.foot },
    words: wordsView,
    wordByUid: new Map(wordsView.map((w) => [w.uid, w])),
    pauses: pauseViews,
    boundaries: boundaryViews,
    candidates,
    exactCandidates,
    bestCandidates,
    bestScore,
    totalCombos,
    candidateCount: candidates.length,
    truncated,
    byWord,
    warnings
  };
}

// 当前应在 SVG 上检视的候选：优先保留仍存在的手动选择，否则取完全匹配，再取最少偏离。
export function resolveViewingId(state, scan) {
  if (!scan?.candidates?.length) return state?.viewingId ?? null;
  if (state.viewingId && scan.candidates.some((c) => c.id === state.viewingId)) return state.viewingId;
  return (scan.exactCandidates[0] || scan.bestCandidates[0] || scan.candidates[0]).id;
}

export function candidateById(scan, id) {
  return scan.candidates.find((c) => c.id === id) ?? null;
}

// ---------------------------------------------------------------------------
// 会话序列化与保存（localStorage 注入，便于 Node 测试用 Map 桩）
// ---------------------------------------------------------------------------

export function normalizeState(raw) {
  const base = createState();
  if (!raw || typeof raw !== 'object') return base;
  const s = raw.state && typeof raw.state === 'object' ? raw.state : raw;
  const state = { ...base, ...s };
  state.items = Array.isArray(s.items)
    ? s.items.filter((i) => i && (i.kind === 'word' || i.kind === 'pause')).map((i) => ({ ...i }))
    : [];
  state.elisions = s.elisions && typeof s.elisions === 'object' ? { ...s.elisions } : {};
  state.locks = s.locks && typeof s.locks === 'object' ? { ...s.locks } : {};
  state.rules = { ...defaultRules({ rules: [] }), ...(s.rules && typeof s.rules === 'object' ? s.rules : {}) };
  if (!METERS[state.meterId]) state.meterId = 'iambic';
  return state;
}

export function sessionEnvelope(state) {
  return { app: 'vellanic-metric-scan', format: 1, savedAt: new Date().toISOString(), state };
}

export function saveSession(storage, state) {
  const env = sessionEnvelope(state);
  storage.setItem(SESSION_KEY, JSON.stringify(env));
  return env.savedAt;
}

export function readSession(storage) {
  try {
    const raw = storage.getItem(SESSION_KEY);
    if (!raw) return null;
    const env = JSON.parse(raw);
    return normalizeState(env?.state ?? env);
  } catch {
    return null;
  }
}

export function parseSessionText(text) {
  const env = JSON.parse(text);
  return normalizeState(env?.state ?? env);
}
