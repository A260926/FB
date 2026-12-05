// 校验浏览器共用的纯路由核心 web/routing-core.js：
//  1. 与 fixtures/sample.json 的公开参考值对齐（en->de->fr->en）；
//  2. 覆盖自环、双环、链上汇入环、flowChain 与草稿合并。
// 运行：node tools/check-routing.mjs
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { findCycles, flowChain, candidateRoutes, rebaseDraft, diffEdits } from '../web/routing-core.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const sample = JSON.parse(await readFile(path.join(root, 'fixtures/sample.json'), 'utf8'));

const ORDER = ['en', 'ja', 'fr', 'de', 'ru', 'es'];
const floorRoutes = Object.fromEntries(ORDER.map((id) => [id, 'floor']));

// 1) 公开 fixture：sources {en:floor, fr:en, de:fr} + proposal {en:de}
const candidate = { ...floorRoutes, ...sample.sources, ...sample.proposal };
const cycles = findCycles(candidate, ORDER);
assert.deepEqual(cycles, [sample.expectedCycle],
  `fixture 环路应对齐 expectedCycle，实际 ${JSON.stringify(cycles)}`);
console.log('FIXTURE_CYCLE_OK', JSON.stringify(cycles[0]));

// 2) 相互接力 2 环（页面剧本 P2）
const two = findCycles({ ...floorRoutes, en: 'ja', ja: 'en' }, ORDER);
assert.deepEqual(two, [['en', 'ja', 'en']]);
console.log('TWO_CYCLE_OK', JSON.stringify(two[0]));

// 3) 同一候选图中两个独立环，必须全部报出且按席位顺序排序
const multi = findCycles({ ...floorRoutes, en: 'ja', ja: 'en', ru: 'es', es: 'ru' }, ORDER);
assert.deepEqual(multi, [['en', 'ja', 'en'], ['ru', 'es', 'ru']]);
console.log('MULTI_CYCLE_OK', multi.length, 'cycles');

// 4) 自环
const self = findCycles({ ...floorRoutes, de: 'de' }, ORDER);
assert.deepEqual(self, [['de', 'de']]);
console.log('SELF_LOOP_OK');

// 5) 环外的链汇入环时，只报环本身
const incoming = findCycles({ ...floorRoutes, en: 'de', de: 'fr', fr: 'en', ja: 'en' }, ORDER);
assert.deepEqual(incoming, [['en', 'de', 'fr', 'en']]);
console.log('INCOMING_CHAIN_OK');

// 6) 无环的接力链
const acyclic = findCycles({ ...floorRoutes, ja: 'en', fr: 'ja' }, ORDER);
assert.deepEqual(acyclic, []);
assert.deepEqual(flowChain({ ...floorRoutes, ja: 'en', fr: 'ja' }, 'fr'),
  ['floor', 'en', 'ja', 'fr']);
console.log('ACYCLIC_CHAIN_OK');

// 7) 草稿叠加 / 差异 / 冲突后 rebase 保留修改
const current = { ...floorRoutes, de: 'en' };
const edits = { de: 'ja' };
assert.deepEqual(candidateRoutes(current, edits).de, 'ja');
assert.deepEqual(diffEdits(current, edits), [{ seat: 'de', source: 'ja' }]);
const rebased = rebaseDraft(edits, 3);
assert.deepEqual(rebased.edits, { de: 'ja' });
assert.equal(rebased.baseRevision, 3);
console.log('DRAFT_REBASE_OK');

console.log('ROUTING_CORE_OK all routing-core assertions passed');
