// 看板趋势线复现：node examples/loess_report.mjs
// 用问卷评分（1–7 分）和处理时长的合成数据跑 regressionLoess，
// 对比同一张表换行序、整表复制一份、夹带空单元格时的输出，并统计大表耗时。
import {regressionLoess} from '../index.js';

function lcg(seed) {
  let s = seed >>> 0;
  return () => ((s = (Math.imul(s, 1664525) + 1013904223) >>> 0) / 4294967296);
}

function survey(n, seed) {
  const r = lcg(seed), rows = [];
  for (let i = 0; i < n; ++i) {
    const score = 1 + Math.floor(r() * 7);
    const minutes = 30 - 2.5 * score + (r() - 0.5) * 12 + (r() < 0.03 ? 90 * r() : 0);
    rows.push({id: i, score, minutes});
  }
  return rows;
}

function maxGap(a, b) {
  if (a.length !== b.length) return `点数不同 ${a.length} vs ${b.length}`;
  let m = 0;
  for (let i = 0; i < a.length; ++i) {
    m = Math.max(m, Math.abs(a[i][0] - b[i][0]), Math.abs(a[i][1] - b[i][1]));
  }
  return m.toPrecision(4);
}

const X = d => d.score, Y = d => d.minutes, bw = 0.1;
const rows = survey(3000, 42);
const curve = regressionLoess(rows, X, Y, bw);
console.log('评分 -> 平均处理时长（趋势线）');
for (const [x, y] of curve) console.log(`  ${x}\t${y.toFixed(4)}`);

const byMinutes = rows.slice().sort((a, b) => a.minutes - b.minutes);
const byIdDesc = rows.slice().reverse();
console.log('按时长排序后重算，最大差:', maxGap(curve, regressionLoess(byMinutes, X, Y, bw)));
console.log('倒序后重算，最大差:', maxGap(curve, regressionLoess(byIdDesc, X, Y, bw)));
console.log('整表复制一份后重算，最大差:', maxGap(curve, regressionLoess(rows.concat(rows), X, Y, bw)));

const withBlanks = rows.slice();
withBlanks.splice(100, 0, {id: -1, score: '', minutes: 12});
withBlanks.splice(200, 0, {id: -2, score: 4, minutes: Infinity});
const blankCurve = regressionLoess(withBlanks, X, Y, bw);
console.log('夹带 2 行坏单元格后：点数', blankCurve.length, '首点', JSON.stringify(blankCurve[0]));

const big = survey(20000, 7).map(d => ({...d, score: d.score * 10 + (d.id % 9)}));
const t0 = process.cpuUsage();
regressionLoess(big, X, Y, 0.3);
const t = process.cpuUsage(t0);
console.log(`2 万行、63 个取值、带宽 0.3：CPU ${((t.user + t.system) / 1000).toFixed(0)} ms`);
