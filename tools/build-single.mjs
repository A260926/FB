/* 构建单文件离线版：把 ES 模块按依赖顺序拼接为经典脚本，内联进 HTML。
 * 输出 dist/oral-motor-board.html，可直接双击打开（file:// 也能运行）。
 */

import { readFile, writeFile, mkdir } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const order = [
  'src/model.js',
  'src/samples.js',
  'src/render.js',
  'src/practice.js',
  'src/ui.js',
];

const importRe = /^import\s*\{[\s\S]*?\}\s*from\s*['"][^'"]+['"];\s*/gm;
const bareImportRe = /^import\s+[^;]+;\s*/gm;

function stripModuleSyntax(source) {
  return source
    .replace(importRe, '')
    .replace(bareImportRe, '')
    .replace(/^export\s+/gm, '');
}

async function build() {
  const parts = [];
  for (const rel of order) {
    const src = await readFile(path.join(root, rel), 'utf8');
    parts.push(`/* ===== ${rel} ===== */\n${stripModuleSyntax(src).trim()}\n`);
  }
  const script = `(() => {\n'use strict';\n${parts.join('\n')}\n\nboot();\n})();\n`;

  const html = await readFile(path.join(root, 'app.html'), 'utf8');
  const replaced = html.replace(
    /<script type="module">[\s\S]*?<\/script>/,
    `<script>\n${script}</script>`,
  );
  if (replaced === html) throw new Error('未找到 app.html 中的模块脚本块');
  if (/<script type="module">/.test(replaced)) throw new Error('仍残留模块脚本');

  await mkdir(path.join(root, 'dist'), { recursive: true });
  const out = path.join(root, 'dist', 'oral-motor-board.html');
  await writeFile(out, replaced, 'utf8');
  console.log('built ' + path.relative(root, out) + ' (' + replaced.length + ' bytes)');
  return out;
}

build().catch((err) => {
  console.error(err);
  process.exit(1);
});
