/*
 * 控制台教学用例：打印每个场景的关键周期，并给出相对期望值的核对结果。
 * 用法：node tools/test-cases.mjs [场景 id]
 */
import { Machine, exportRecord, replayRecord } from '../src/core.js';
import { SCENARIOS, SCENARIO_BY_ID } from '../src/scenarios.js';

const only = process.argv[2];
const chosen = only ? [SCENARIO_BY_ID[only]].filter(Boolean) : SCENARIOS;

function pad(value, width) {
  const text = String(value);
  return text.length >= width ? text : text + ' '.repeat(width - text.length);
}

for (const scenario of chosen) {
  console.log(`\n========================================================================`);
  console.log(scenario.title, `[${scenario.id}]`, `(${scenario.category})`);
  console.log(`------------------------------------------------------------------------`);
  console.log(scenario.description);
  console.log('');
  const m = new Machine(scenario.program, scenario.config);
  console.log(pad('周期', 6) + pad('PC', 12) + pad('发射', 14) + pad('完成', 12) + pad('提交', 10) + pad('ROB', 6) + 'R1 映射');
  let snap;
  let last;
  while ((snap = m.step())) {
    const issue = snap.issue.map((i) => i.tag).join(' ');
    const done = snap.completions.map((c) => c.tag + (c.kind === 'trap' ? '(trapped)' : c.kind === 'branch' ? '(br)' : '')).join(' ');
    const commit = snap.commits.map((c) => c.tag + (c.kind === 'trap' ? '!' : c.kind === 'branch-mispredict' ? '✗' : '')).join(' ');
    const squash = snap.squashes.map((s) => s.victims.map((v) => v.tag).join(',')).join(' ');
    console.log(
      pad(snap.cycle, 6) +
        pad(snap.pc, 12) +
        pad(issue, 14) +
        pad(done, 12) +
        pad(commit, 10) +
        pad(snap.rob.length + '/' + snap.robCapacity, 6) +
        (snap.rename?.r1 ?? '') +
        (squash ? `   回退丢弃 ${squash}` : ''),
    );
    if (snap.report.status === 'reported') {
      console.log(`        报告异常：${snap.report.label}（指令 #${snap.report.index}）在周期 ${snap.report.cycle} 成为 ROB 队首并提交`);
    }
    if (snap.squashes.some((s) => s.victims.some((v) => v.trapArmed))) {
      console.log(`        注意：有已挂起异常的年轻 TRAP 被丢弃，不得报告`);
    }
    last = snap;
  }

  const summary = m.summary();
  const exp = scenario.expectations ?? {};
  const checks = [];
  if (exp.trapReported !== undefined) checks.push([`trapReported=${summary.trapReported}`, summary.trapReported === exp.trapReported]);
  if (exp.trapIndex !== undefined) checks.push([`异常位置 #${summary.trapReport?.index}`, summary.trapReport?.index === exp.trapIndex]);
  if (exp.committedProgramIndices) {
    checks.push([
      `提交序号 ${summary.committedProgramIndices.join(',')}`,
      JSON.stringify(summary.committedProgramIndices) === JSON.stringify(exp.committedProgramIndices),
    ]);
  }
  if (exp.discardedArmedTraps) {
    checks.push([
      `丢弃的挂起 TRAP ${summary.discardedArmedTraps.map((t) => t.tag).join(',') || '无'}`,
      JSON.stringify(summary.discardedArmedTraps.map((t) => t.tag)) === JSON.stringify(exp.discardedArmedTraps),
    ]);
  }
  if (exp.finalArch) {
    for (const [reg, value] of Object.entries(exp.finalArch)) {
      checks.push([`${reg}=${summary.finalArch[reg]} (期望 ${value})`, summary.finalArch[reg] === value]);
    }
  }
  const replay = replayRecord(exportRecord(m));
  checks.push([`保存重放一致 (${summary.traceDigest})`, replay.identical]);
  console.log('');
  console.log(`结果：${summary.cycleCount} 周期，提交标签 ${summary.committedTags.join(' ') || '无'}，` +
    `错预测 ${summary.branchMispredicts} 次，丢弃 ${summary.squashedCount} 条，ROB 峰值 ${summary.maxRobOccupancy}/${summary.robCapacity}`);
  console.log(`最终架构：${Object.entries(summary.finalArch).map(([r, v]) => `${r}=${v}`).join(' ')}`);
  console.log(`异常报告：${summary.trapReported ? `是（${summary.trapReport.label}）` : '否'}`);
  for (const [label, ok] of checks) console.log(`  ${ok ? '✓' : '✗'} ${label}`);
  if (checks.some(([, ok]) => !ok)) process.exitCode = 1;
}
