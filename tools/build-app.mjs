import { readFile, writeFile, mkdir } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const read = (p) => readFile(path.join(root, p), 'utf8');

/**
 * 把 src/ui.js 里的 ES 模块 import/export 折成浏览器可直接运行的单文件脚本：
 * 顺序拼接 core.js、scenarios.js，再去掉它们与 ui.js 的 import/export 语句。
 * 不依赖打包器，方便课堂离线双击打开。
 */
function stripModuleSyntax(source) {
  return source
    .replace(/^\s*import\s+[^;]+from\s+['"][^'"]+['"];\s*$/gm, '')
    .replace(/^\s*import\s+['"][^'"]+['"];\s*$/gm, '')
    .replace(/^\s*export\s*\{[^}]*\};\s*$/gms, '')
    .replace(/^\s*export\s+(const|let|function|class)\s+/gm, '$1 ');
}

const build = async () => {
  const [css, shell, core, scenarios, ui] = await Promise.all([
    read('styles.css'),
    read('src/shell.html'),
    read('src/core.js'),
    read('src/scenarios.js'),
    read('src/ui.js'),
  ]);
  const script = [
    '/* ==== src/core.js ==== */',
    stripModuleSyntax(core),
    '/* ==== src/scenarios.js ==== */',
    stripModuleSyntax(scenarios),
    '/* ==== src/ui.js ==== */',
    stripModuleSyntax(ui),
  ].join('\n\n');
  const html = shell
    .replace('/*__STYLE__*/', css.trim())
    .replace('/*__SCRIPTS__*/', () => script);
  await mkdir(path.join(root, 'app'), { recursive: true });
  await writeFile(path.join(root, 'app', 'index.html'), html, 'utf8');
  console.log(
    `app/index.html written (${(html.length / 1024).toFixed(1)} KiB, script ${(script.length / 1024).toFixed(1)} KiB)`,
  );
};

build().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
