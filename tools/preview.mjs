/**
 * 保留原始材料检查工具的接口，并提示目标应用入口。
 * 输入材料说明见 README.md；应用预览见 tools/serve.mjs。
 */

import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { startServer } from './static-server.mjs';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

if (process.argv.includes('--serve')) {
  startServer(root, Number(process.env.PORT || 8080), '偏振光路演示');
} else {
  const materials = JSON.parse(await readFile(path.join(root, 'materials.json'), 'utf8'));
  console.log(`INPUT_MATERIAL_OK ${materials.id} fields=${Object.keys(materials).length}`);
  console.log('目标应用：打开 index.html，或运行 node tools/serve.mjs 后访问 http://127.0.0.1:8080/');
}
