// 从 src/presets.js 导出三份教学材料为 materials/examples.json，
// 并附上引擎计算的参考值，供课堂材料包与测试交叉核对。
// 运行：node tools/dump-examples.mjs
import { writeFile, mkdir } from 'node:fs/promises';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { PRESETS } from '../src/presets.js';
import { computeRun, diffCheckAll } from '../src/ad.js';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');

const materials = PRESETS.map((p) => {
  const graph = p.build();
  const run = computeRun(graph, { seq: 1, reason: p.title });
  const diffs = diffCheckAll(run, { includeConstants: true }).map((d) => ({
    input: d.tag,
    status: d.status,
    ad: d.ad,
    centralDifference: d.cd,
    reason: d.reason ?? null,
  }));
  return {
    id: p.id,
    title: p.title,
    subtitle: p.subtitle,
    hint: p.hint,
    reference: p.reference,
    graph,
    computed: {
      L: run.L,
      values: run.values,
      adjoints: run.adjoints,
      tieEvents: run.tieEvents.map((t) => ({ nodeId: t.nodeId, tag: t.tag, a: t.a, b: t.b })),
    },
    diffChecks: diffs,
  };
});

const out = {
  manifest: 'autodiff-teaching-station/examples',
  version: 1,
  note: '三份课堂材料：共享节点累加、双输出加权 VJP、max 分段函数折点。图为纯 JSON，可被教学台导入或由 src/presets.js 重建。',
  examples: materials,
};

await mkdir(join(root, 'materials'), { recursive: true });
await writeFile(join(root, 'materials/examples.json'), JSON.stringify(out, null, 2) + '\n', 'utf8');
console.log(`WROTE materials/examples.json (${materials.length} examples)`);
for (const m of materials) {
  console.log(`- ${m.id}: L=${m.computed.L} adjoints=${JSON.stringify(m.computed.adjoints)}`);
}
