/* 构建产物自检：抽取 app/index.html 的内联脚本，做语法分析并跑一个无 DOM 的核心路径。 */
import { readFile, writeFile, rm } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const html = await readFile(path.join(root, 'app', 'index.html'), 'utf8');

const scripts = [...html.matchAll(/<script>([\s\S]*?)<\/script>/g)].map((m) => m[1]);
if (scripts.length !== 1) throw new Error(`期望 1 段内联脚本，实际 ${scripts.length}`);

new vm.Script(scripts[0], { filename: 'app/index.html#inline' });
console.log('app/index.html inline script syntax OK');

// 单文件里 core/scenarios 在 ui 之前拼接；单独抽出后用核心 API 跑一遍。
const coreOnly = scripts[0].split('/* ==== src/scenarios.js ==== */')[0];
const tmpFile = path.join(root, 'app', '.selfcheck-core.mjs');
await writeFile(tmpFile, `${coreOnly}\n\nexport { Machine, exportRecord, replayRecord };\n`);
const { Machine, exportRecord, replayRecord } = await import(`${tmpFile}?${Date.now()}`);
await rm(tmpFile, { force: true });
const m = new Machine('MOVI r1,2\nBRANCH true,out\nTRAP\nout: MUL r2,r1,r1', {
  latencies: { MOVI: 2, MUL: 6, BRANCH: 4, TRAP: 1, ADD: 2 },
});
m.runToEnd();
const summary = m.summary();
const replay = replayRecord(exportRecord(m));
console.log(
  `selfcheck: cycles=${summary.cycleCount} trapReported=${summary.trapReported} ` +
    `commits=${summary.committedTags.join(',')} replay=${replay.identical}`,
);
if (summary.trapReported !== false || !replay.identical || summary.finalArch.r2 !== 4) {
  throw new Error('自检失败');
}
console.log('app selfcheck OK');
