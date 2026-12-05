#!/usr/bin/env node
/*!
 * 导出“两个方案 + 完整计算依据”的仓库内证据产物：
 *   examples/saved-plans-basis.json   结构化依据（可被其他工具读取）
 *   examples/saved-plans-report.md    课堂可读对照报告
 * 运行：node tools/export-basis.mjs
 * 与页面内“保存两个方案与依据”使用同一个核心（js/core.js），保证一致。
 */
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const Core = require('../js/core.js');

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const outDir = path.join(root, 'examples');
await mkdir(outDir, { recursive: true });

const params = Core.clone(Core.DEFAULT_PARAMS);
const scene = Core.clone(Core.DEFAULT_SCENE);
const result = Core.generateCandidates(scene, params);

// 与页面默认装入的两个方案一致：A=左舷先对称近舷；B=绕岸界端点 B
const candA = result.candidates.find((c) => c.kind === 'symmetric' && c.order === 1) || result.candidates[0];
const candB =
  result.candidates.find((c) => c.kind === 'endpoint' && c.endpoint === 'B') ||
  result.candidates.find((c) => c.kind === 'symmetric' && c.order === -1) ||
  result.candidates[1];

const plans = {
  A: { name: '方案 A · 对称近舷（左舷先）', tacks: Core.clone(candA.tacks) },
  B: { name: '方案 B · 绕岸界端点 B', tacks: Core.clone(candB.tacks) }
};
const evA = Core.evaluatePlan(plans.A, scene, params);
const evB = Core.evaluatePlan(plans.B, scene, params);

const comparison = Core.buildComparisonBasis({ state: { ...params, scene, plans }, evA, evB });

const artifact = {
  schema: 'tack-board/saved-two-plans@1',
  generatedAt: new Date().toISOString(),
  generator: 'tools/export-basis.mjs (js/core.js)',
  note: '这是“保存两个方案及其计算依据”的离线样例产物；页面内保存写入浏览器 localStorage 并可导出同样结构的 JSON/Markdown。',
  fixtureAlignment: {
    source: 'fixtures/sample.json',
    noGoHalfAngleDeg: 40,
    relativeHeadingDeg: 20,
    expected: 'invalid-upwind-segment',
    tackPenaltySeconds: 8
  },
  comparison
};

await writeFile(path.join(outDir, 'saved-plans-basis.json'), JSON.stringify(artifact, null, 2) + '\n', 'utf8');
await writeFile(path.join(outDir, 'saved-plans-report.md'), Core.renderComparisonMarkdown(comparison), 'utf8');

console.log('WROTE examples/saved-plans-basis.json');
console.log('WROTE examples/saved-plans-report.md');
console.log('VERDICT ' + comparison.verdict);
console.log('PLAN_A ' + plans.A.name + ' -> ' + Core.formatClock(evA.totalTimeSec) + ' valid=' + evA.valid);
console.log('PLAN_B ' + plans.B.name + ' -> ' + Core.formatClock(evB.totalTimeSec) + ' valid=' + evB.valid);
