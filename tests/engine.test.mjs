// 核心领域测试：
// 1) 独立词序输入（任意词序解析 + 重排 + 公开 sample 参考值桥接）
// 2) 省音来源映射（省并槽指回两个原词、撤销省音、规则/停顿阻断）
// 3) 锁定后的候选集合（只筛不固定其余读法；身份未变保留）
// 以及最少偏离定位、会话保存恢复。
import { describe, test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  METERS, createState, createUidFactory, indexDictionary, defaultRules,
  parseLine, lessonToState, computeBoundaries, reconcileState,
  reorderItems, reorderItem, insertAt, removeUid, setElisionMark,
  toggleElisionAt, toggleLockReading, setMeterId, setRuleEnabled,
  scanState, resolveViewingId, saveSession, readSession, parseSessionText,
  sessionEnvelope, meterPattern
} from '../js/engine.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..');
const readJson = (p) => readFile(path.join(root, p), 'utf8').then(JSON.parse);

const data = await readJson('data/dictionary.json');
const materials = await readJson('data/lesson-materials.json');
const sample = await readJson('fixtures/sample.json');
const index = indexDictionary(data);
const lessonById = (id) => materials.groups.flatMap((g) => g.lessons).find((l) => l.id === id);

// 把 fixtures/sample.json 的抽象 stressOptions 适配成引擎通用读法形状。
function sampleState() {
  const adapted = {
    words: sample.words.map((w) => ({
      id: w.id,
      text: w.id,
      edgeVowels: { start: 'a', end: 'a' },
      readings: w.stressOptions.map((opt, i) => ({
        id: `${w.id}.opt${i}`,
        label: `stressOptions[${i}]=${JSON.stringify(opt)}`,
        syllables: opt.map((s, j) => ({ text: `${w.id}s${j}`, vowel: 'a', stress: s }))
      }))
    })),
    elisionRules: []
  };
  const state = createState({
    meter: { id: 'sample-meter', foot: sample.meter },
    rules: {},
    items: [
      { uid: 'inst-w1', kind: 'word', wordId: 'w1' },
      { uid: 'inst-w2', kind: 'word', wordId: 'w2' }
    ]
  });
  return { state, index: indexDictionary(adapted) };
}

describe('独立词序输入', () => {
  test('parseLine 按输入顺序映射词典词片，忽略标点与大小写', () => {
    const factory = createUidFactory('t');
    const parsed = parseLine('  Rosa, LUNA! in La ', data, factory);
    assert.deepEqual(parsed.items.map((i) => i.wordId), ['rosa', 'luna', 'in', 'la']);
    assert.deepEqual(parsed.unknown, []);
    assert.deepEqual(parsed.items.map((i) => i.uid), ['t1', 't2', 't3', 't4']);
  });

  test('未收录词进入 unknown，不自动生成词典', () => {
    const parsed = parseLine('rosa zzzq luna', data, createUidFactory('u'));
    assert.deepEqual(parsed.items.map((i) => i.wordId), ['rosa', 'luna']);
    assert.deepEqual(parsed.unknown, ['zzzq']);
  });

  test('同一组词不同词序得到不同的音节序列与对应参考读法', () => {
    const a = parseLine('rosa luna', data, createUidFactory('order-a'));
    const b = parseLine('luna rosa', data, createUidFactory('order-b'));
    const sa = scanState(createState({ meterId: 'iambic', rules: defaultRules(index), items: a.items }), index);
    const sb = scanState(createState({ meterId: 'trochaic', rules: defaultRules(index), items: b.items }), index);

    const ea = sa.exactCandidates[0];
    assert.deepEqual(ea.assignment.map((x) => [x.wordId, x.readingId]),
      [['rosa', 'rosa.iam'], ['luna', 'luna.iam']]);
    assert.deepEqual(ea.stresses, [0, 1, 0, 1]);

    const eb = sb.exactCandidates[0];
    assert.deepEqual(eb.assignment.map((x) => [x.wordId, x.readingId]),
      [['luna', 'luna.tro'], ['rosa', 'rosa.tro']]);
    assert.deepEqual(eb.stresses, [1, 0, 1, 0]);
  });

  test('reorderItems 纯函数按拖动落点重排且 uid 随行', () => {
    const items = [
      { uid: 'A', kind: 'word', wordId: 'la' },
      { uid: 'B', kind: 'word', wordId: 'rosa' },
      { uid: 'C', kind: 'word', wordId: 'luna' }
    ];
    assert.deepEqual(reorderItems(items, 'A', 2).map((i) => i.uid), ['B', 'A', 'C']); // A 拖到 C 前
    assert.deepEqual(reorderItems(items, 'C', 0).map((i) => i.uid), ['C', 'A', 'B']); // C 拖到最前
    assert.deepEqual(reorderItems(items, 'B', 3).map((i) => i.uid), ['A', 'C', 'B']); // B 拖到末尾
    assert.deepEqual(reorderItems(items, 'A', 1).map((i) => i.uid), ['A', 'B', 'C']); // 原位
    // 原数组不被修改
    assert.equal(items[0].uid, 'A');
  });

  test('公开 sample.json 参考值：meter=[0,1] 下 w1 必须取 stress=[0]', () => {
    const { state, index: si } = sampleState();
    const scan = scanState(state, si);
    assert.equal(scan.candidateCount, 2); // w1 两种读法 × w2 一种
    assert.equal(scan.exactCandidates.length, 1);
    const exact = scan.exactCandidates[0];
    const w1 = exact.assignment.find((a) => a.wordId === 'w1');
    const w2 = exact.assignment.find((a) => a.wordId === 'w2');
    assert.deepEqual(w1.stresses, sample.expectedFirstWordStress);
    assert.deepEqual(w2.stresses, [1]);
    assert.deepEqual(exact.stresses, sample.meter);
    assert.equal(meterPattern(METERS.iambic, 4).join(','), '0,1,0,1');
    assert.equal(meterPattern(METERS.trochaic, 4).join(','), '1,0,1,0');
  });
});

describe('省音与来源映射', () => {
  test('eli-la-amara：省并槽为一个音节但 sources 指回 la 与 amara 两个原词', () => {
    const state = lessonToState(lessonById('eli-la-amara'), data);
    const scan = scanState(state, index);
    assert.equal(scan.exactCandidates.length, 2);

    const cand = scan.exactCandidates.find((c) =>
      c.assignment.some((a) => a.readingId === 'amara.3a'));
    assert.ok(cand);
    const merged = cand.slots.filter((s) => s.kind === 'merged');
    assert.equal(merged.length, 1);
    const m = merged[0];
    assert.equal(m.sources.length, 2);
    assert.deepEqual(m.sources.map((s) => s.wordId), ['la', 'amara']);
    assert.deepEqual(m.sources.map((s) => s.syllableText), ['la', 'a']);
    assert.deepEqual(m.sources.map((s) => s.readingId), ['la.weak', 'amara.3a']);
    assert.equal(m.edges[0].ruleId, 'rule-standard');
    // strong-if-either：两个源音节都弱 -> 省并槽为弱
    assert.equal(m.stress, 0);
    // 所有音节单元都有出处（合并只是把两个单元收进同一个槽）
    const totalRefs = cand.slots.reduce((n, s) => n + s.sources.length, 0);
    assert.equal(totalRefs, 1 + 3); // la 1 音节 + amara.3a 3 音节
    // 序列 [省并弱, ma 强, ra 弱] == 弱强格三音节
    assert.deepEqual(cand.stresses, [0, 1, 0]);
    assert.deepEqual(cand.target, [0, 1, 0]);
  });

  test('eli-celo-or：省并保留重音，同一材料可跨模板匹配', () => {
    let state = lessonToState(lessonById('eli-celo-or'), data);
    let scan = scanState(state, index);
    const iambExact = scan.exactCandidates[0];
    assert.deepEqual(iambExact.assignment.map((a) => a.readingId), ['celo.iam', 'or.weak']);
    const merged = iambExact.slots.find((s) => s.kind === 'merged');
    // celo.iam 末音节 lo 重读(1)，or 弱(0)，strong-if-either -> 省并槽强
    assert.equal(merged.stress, 1);
    assert.deepEqual(iambExact.stresses, [0, 1]);

    scan = scanState(setMeterId(state, 'trochaic'), index);
    assert.equal(scan.exactCandidates.length, 1);
    assert.deepEqual(scan.exactCandidates[0].assignment.map((a) => a.readingId), ['celo.tro', 'or.weak']);
    assert.deepEqual(scan.exactCandidates[0].stresses, [1, 0]);
  });

  test('撤销省音后不再有省并槽，匹配退化为最少偏离', () => {
    let state = lessonToState(lessonById('eli-la-amara'), data);
    const key = Object.keys(state.elisions)[0];
    state = setElisionMark(state, key, null); // 学生手动撤销
    const rec = reconcileState(state, index);
    state = rec.state;
    const scan = scanState(state, index);
    assert.equal(scan.exactCandidates.length, 0);
    assert.equal(scan.bestScore, 1); // la + amara.3b = [0,0,0,1]，仅位置 1 偏离
    assert.ok(scan.candidates.every((c) => c.slots.every((s) => s.kind !== 'merged')));
    const best = scan.bestCandidates[0];
    assert.deepEqual(best.assignment.map((a) => a.readingId), ['la.weak', 'amara.3b']);
    assert.equal(best.mismatches[0].index, 1);
    assert.ok(best.slots[1].sources.some((s) => s.wordId === 'amara' && s.syllableText === 'a'));
  });

  test('插入停顿打断直接词边界并使既有省音被重算撤销', () => {
    let state = lessonToState(lessonById('eli-la-amara'), data);
    assert.equal(computeBoundaries(state.items, index, state.rules).length, 1);
    const laUid = state.items[0].uid;
    const amUid = state.items[1].uid;
    state = insertAt(state, 1, { uid: 'pause-new', kind: 'pause', pauseType: 'caesura' });
    const rec = reconcileState(state, index);
    assert.equal(rec.boundaries.length, 0); // la ‖ amara 不再直接相邻
    assert.equal(Object.keys(rec.state.elisions).length, 0);
    assert.ok(rec.notices.some((n) => n.type === 'elision-boundary-gone'));
    const scan = scanState(rec.state, index);
    assert.equal(scan.pauses.length, 1);
    assert.equal(scan.bestScore, 1); // 与 pau-la-amara 材料一致
    // 边界控件层面也查不到 la>>amara
    assert.equal(scan.boundaries.some((b) => b.aUid === laUid && b.bUid === amUid), false);
  });

  test('关闭教师规则会撤销依赖该规则的省音；严格规则不允许 o 收尾', () => {
    let state = lessonToState(lessonById('eli-celo-or'), data);
    assert.equal(Object.keys(state.elisions).length, 1);
    state = setRuleEnabled(state, 'rule-standard', false);
    const rec = reconcileState(state, index);
    assert.equal(Object.keys(rec.state.elisions).length, 0);
    assert.ok(rec.notices.some((n) => n.type === 'elision-rule-disallowed'));

    // 只启用严格 a 规则时，celo（词尾 o）边界不合格；rosa（词尾 a）合格
    const rosaIn = lessonToState(lessonById('eli-rosa-in'), data);
    let strict = { ...rosaIn, rules: { 'rule-standard': false, 'rule-a-final': true } };
    const b = computeBoundaries(strict.items, index, strict.rules)[0];
    assert.equal(b.eligible, true);
    assert.deepEqual(b.matchRuleIds, ['rule-a-final']);
    const celoOr = lessonToState(lessonById('eli-celo-or'), data);
    const b2 = computeBoundaries({ ...celoOr, rules: { 'rule-standard': false, 'rule-a-final': true } }.items, index,
      { 'rule-standard': false, 'rule-a-final': true })[0];
    assert.equal(b2.eligible, false);
  });

  test('停顿材料 pau-la-rosa-luna-sol 的预置停顿与完全匹配', () => {
    const state = lessonToState(lessonById('pau-la-rosa-luna-sol'), data);
    const scan = scanState(state, index);
    assert.equal(scan.pauses.length, 1);
    assert.equal(scan.exactCandidates.length, 1);
    assert.deepEqual(scan.exactCandidates[0].stresses, [0, 1, 0, 1, 0, 1]);
  });
});

describe('手动锁定后的候选集合', () => {
  test('锁定 rosa.iam 只筛掉不兼容候选，luna 的两种读法仍都在集合中', () => {
    let state = lessonToState(lessonById('var-rosa-luna'), data);
    const rosaUid = state.items[0].uid;
    const lunaUid = state.items[1].uid;

    let scan = scanState(state, index);
    assert.equal(scan.candidateCount, 4);
    assert.equal(scan.exactCandidates.length, 1);

    state = toggleLockReading(state, rosaUid, 'rosa.iam', 'rosa');
    scan = scanState(state, index);
    assert.equal(scan.candidateCount, 2); // rosa 固定 1 种 × luna 2 种
    assert.equal(scan.exactCandidates.length, 1);
    assert.deepEqual(scan.exactCandidates[0].assignment.map((a) => [a.wordId, a.readingId]),
      [['rosa', 'rosa.iam'], ['luna', 'luna.iam']]);
    // 未锁定的 luna 仍有两个读法候选
    const lunaReadings = [...new Set(scan.candidates.flatMap((c) =>
      c.assignment.filter((a) => a.uid === lunaUid).map((a) => a.readingId)))];
    assert.deepEqual(lunaReadings.sort(), ['luna.iam', 'luna.tro']);
    // 统计面板数据：luna.iam 完全匹配 1，luna.tro 仅普通候选 1
    assert.equal(scan.byWord[lunaUid]['luna.iam'].exact, 1);
    assert.equal(scan.byWord[lunaUid]['luna.tro'].exact, 0);
    assert.equal(scan.byWord[lunaUid]['luna.tro'].candidates, 1);

    // 再锁 luna -> 集合收敛为 1，但这是学生手动逐词锁定的结果
    state = toggleLockReading(state, lunaUid, 'luna.iam', 'luna');
    scan = scanState(state, index);
    assert.equal(scan.candidateCount, 1);
    assert.equal(scan.exactCandidates.length, 1);

    // 解锁 luna 后，rosa 的锁定仍然生效，luna 歧义恢复
    state = toggleLockReading(state, lunaUid, 'luna.iam', 'luna');
    scan = scanState(state, index);
    assert.equal(scan.candidateCount, 2);
    assert.equal(scan.words.find((w) => w.uid === rosaUid).lockActive, true);
    assert.equal(scan.words.find((w) => w.uid === lunaUid).lockActive, false);
  });

  test('拖动重排后已锁定且身份未变（uid+wordId）的词继续保留选择', () => {
    let state = lessonToState(lessonById('var-rosa-luna'), data);
    const rosaUid = state.items[0].uid;
    const lunaUid = state.items[1].uid;
    state = toggleLockReading(state, rosaUid, 'rosa.iam', 'rosa');

    state = reorderItem(state, lunaUid, 0); // luna 拖到 rosa 前面
    const rec = reconcileState(state, index);
    state = rec.state;
    assert.deepEqual(state.items.map((i) => i.wordId), ['luna', 'rosa']);
    assert.ok(state.locks[rosaUid]);
    assert.deepEqual(state.locks[rosaUid], { readingId: 'rosa.iam', wordId: 'rosa' });

    const scan = scanState(state, index);
    assert.equal(scan.candidateCount, 2);
    assert.equal(scan.exactCandidates.length, 1);
    // 重排后顺序为 luna + rosa，完全匹配仍是 luna.iam + rosa.iam
    assert.deepEqual(scan.exactCandidates[0].assignment.map((a) => [a.wordId, a.readingId]),
      [['luna', 'luna.iam'], ['rosa', 'rosa.iam']]);
  });

  test('锁的身份与词片不符（导入/异常状态）时忽略该锁并给出警告，不缩减候选', () => {
    const state = lessonToState(lessonById('var-rosa-luna'), data);
    const rosaUid = state.items[0].uid;
    state.locks[rosaUid] = { readingId: 'rosa.iam', wordId: 'WRONG-WORD' };
    const scan = scanState(state, index);
    assert.equal(scan.candidateCount, 4);
    assert.ok(scan.warnings.some((w) => w.type === 'lock-identity-mismatch'));
  });

  test('移除词片会清理对应锁；删除停顿不影响词锁', () => {
    let state = lessonToState(lessonById('pau-rosa-luna'), data);
    const rosaUid = state.items[0].uid;
    state = toggleLockReading(state, rosaUid, 'rosa.iam', 'rosa');
    const pauseUid = state.items.find((i) => i.kind === 'pause').uid;
    state = removeUid(state, pauseUid);
    let rec = reconcileState(state, index);
    assert.ok(rec.state.locks[rosaUid]);
    state = removeUid(rec.state, rosaUid);
    rec = reconcileState(state, index);
    assert.equal(rec.state.locks[rosaUid], undefined);
  });
});

describe('最少偏离定位与来源', () => {
  test('var-la-rosa 切到强弱格：唯一最优偏离在位置 0，来源是 la', () => {
    const state = setMeterId(lessonToState(lessonById('var-la-rosa'), data), 'trochaic');
    const scan = scanState(state, index);
    assert.equal(scan.exactCandidates.length, 0);
    assert.equal(scan.bestScore, 1);
    const best = scan.bestCandidates[0];
    assert.deepEqual(best.assignment.map((a) => a.readingId), ['la.weak', 'rosa.iam']);
    assert.equal(best.mismatches.length, 1);
    assert.equal(best.mismatches[0].index, 0);
    const slot0 = best.slots[0];
    assert.equal(slot0.sources[0].wordId, 'la');
    assert.equal(best.target[0], 1); // 强弱格首位要求强
    assert.equal(best.stresses[0], 0); // la 弱读 -> 偏离
  });

  test('resolveViewingId 优先保留有效选择，否则落到完全匹配/最优', () => {
    const state = lessonToState(lessonById('var-amara-luna'), data);
    const scan = scanState(state, index);
    const vid = resolveViewingId(state, scan);
    assert.ok(scan.exactCandidates.some((c) => c.id === vid));
    const weird = { ...state, viewingId: 'c:does-not-exist' };
    assert.equal(resolveViewingId(weird, scan), scan.exactCandidates[0].id);
  });
});

describe('保存后继续课堂修订', () => {
  test('localStorage 桩保存/恢复后，候选签名完全一致', () => {
    const mem = new Map();
    const storage = {
      getItem: (k) => (mem.has(k) ? mem.get(k) : null),
      setItem: (k, v) => mem.set(k, String(v)),
      removeItem: (k) => mem.delete(k)
    };
    let state = lessonToState(lessonById('var-rosa-luna'), data);
    state = toggleLockReading(state, state.items[0].uid, 'rosa.iam', 'rosa');
    state = reorderItem(state, state.items[1].uid, 0);
    const rec = reconcileState(state, index);
    state = rec.state;

    const savedAt = saveSession(storage, state);
    assert.ok(typeof savedAt === 'string');
    const restored = readSession(storage);
    assert.ok(restored);
    assert.equal(restored.items.length, state.items.length);
    assert.deepEqual(Object.keys(restored.locks), Object.keys(state.locks));

    const before = scanState(state, index);
    const after = scanState(restored, index);
    assert.deepEqual(
      before.candidates.map((c) => c.id).sort(),
      after.candidates.map((c) => c.id).sort()
    );
    assert.equal(after.exactCandidates.length, before.exactCandidates.length);
  });

  test('导出/导入 JSON 信封（parseSessionText）可往返', () => {
    const state = lessonToState(lessonById('eli-rosa-in'), data);
    const text = JSON.stringify(sessionEnvelope(state));
    const imported = parseSessionText(text);
    assert.equal(imported.meterId, 'trochaic');
    assert.equal(Object.keys(imported.elisions).length, 1);
    const scan = scanState(imported, index);
    assert.equal(scan.exactCandidates.length, 1);
  });

  test('normalizeState 对残缺/空输入安全', () => {
    assert.equal(parseSessionText('{}').meterId, 'iambic');
    assert.deepEqual(parseSessionText('{"state":{"items":[{"uid":"x","kind":"word","wordId":"rosa"}],"meterId":"bogus"}}').meterId,
      'iambic');
  });
});
