// 把内置样例导出为 examples/*.json，便于查看与外部校验。
// tests/examples.test.mjs 会断言这些文件与 src/examples-data.js 现场构建的结果一致（防漂移）。
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { buildExamples } from '../src/examples-data.js';
import { serializeProject } from '../src/project.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const dir = path.join(root, 'examples');
await mkdir(dir, { recursive: true });
for (const ex of buildExamples()) {
  const file = path.join(dir, ex.id + '.json');
  const payload = { id: ex.id, title: ex.title, description: ex.description, project: JSON.parse(serializeProject(ex.project)) };
  await writeFile(file, JSON.stringify(payload, null, 2) + '\n');
  console.log('已写出', path.relative(root, file));
}
