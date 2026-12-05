// 两个内置教学样例。样例通过 project.js 的公开 API 现场构建，
// 因此与界面里手动操作走完全相同的代码路径；tools/dump-examples.mjs 把它们导出为 JSON。

import { createProject, applySolve, applyFeed, applyDilute, currentState } from './project.js';

// 样例一：资源竞争。A 同时被 R1 和 R2 争用；先求平衡，再补加 A 继续求解，
// 观察两个反应如何重新分配这份共享反应物。
export function resourceCompetitionExample() {
  const project = createProject(
    { n0: { A: 1.0, B: 0.8, C: 0.1, D: 0 }, V: 1, K1: 4, K2: 1 },
    '样例：资源竞争（两个反应争用 A）',
  );
  const r1 = applySolve(project);
  if (!r1.event) throw new Error('样例构建失败：第一次求解 ' + r1.report.status);
  const afterFirst = currentState(project);
  applyFeed(project, 'A', 0.5);
  const r2 = applySolve(project);
  if (!r2.event) throw new Error('样例构建失败：补料后求解 ' + r2.report.status);
  return {
    id: 'resource-competition',
    title: '资源竞争：A+B⇌C 与 A+C⇌D 争用 A',
    description:
      '初始 A=1.0、B=0.8、C=0.1、D=0 mol，V=1 L，K1=4、K2=1。先求平衡，再补加 0.5 mol A 继续求解：' +
      '两个反应共用同一份 A，补料后两个反应程度同时被拉动。对照栏保留补料前的平衡组成。' +
      `（补 A 前平衡时 n_D≈${afterFirst.n.D.toPrecision(3)} mol，补料再平衡后 n_D 增大。）`,
    project,
  };
}

// 样例二：连续稀释。每次加水后从当前真实物质量继续求解，
// 观察 Q 随 V 增大而越过 K、平衡向反应物方向回移（勒夏特列原理）。
export function serialDilutionExample() {
  const project = createProject(
    { n0: { A: 1, B: 1, C: 0.5, D: 0.2 }, V: 1, K1: 2, K2: 0.8 },
    '样例：连续稀释（Q 随容积变化）',
  );
  const r1 = applySolve(project);
  if (!r1.event) throw new Error('样例构建失败：第一次求解 ' + r1.report.status);
  applyDilute(project, 1); // 1 L → 2 L
  const r2 = applySolve(project);
  if (!r2.event) throw new Error('样例构建失败：第一次稀释后求解 ' + r2.report.status);
  applyDilute(project, 2); // 2 L → 4 L
  const r3 = applySolve(project);
  if (!r3.event) throw new Error('样例构建失败：第二次稀释后求解 ' + r3.report.status);
  return {
    id: 'serial-dilution',
    title: '连续稀释：两次加水后重新平衡',
    description:
      '初始 A=1、B=1、C=0.5、D=0.2 mol，V=1 L，K1=2、K2=0.8。求平衡后先加 1 L 水（V=2 L）再求解，' +
      '然后再加 2 L 水（V=4 L）再求解。两个反应的 Q 都正比于 V，稀释使 Q 超过 K，' +
      '平衡向反应物一侧移动；每次求解都从当前真实物质量出发，并保留前一次平衡作对照。',
    project,
  };
}

export const EXAMPLES = [resourceCompetitionExample, serialDilutionExample];

export function buildExamples() {
  return EXAMPLES.map((fn) => fn());
}
