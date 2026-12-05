// 导入图静态校验：沙箱内无法启动浏览器/监听端口，
// 这里扫描所有模块的相对 import，断言目标文件真实存在，
// 保证页面在浏览器中加载时模块图不会 404。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readdir, readFile } from 'node:fs/promises';
import path from 'node:path';

const root = path.dirname(path.dirname(new URL(import.meta.url).pathname));
const SKIP_DIRS = new Set(['node_modules', '.git']);

async function walk(dir) {
  const out = [];
  for (const entry of await readdir(dir, { withFileTypes: true })) {
    if (SKIP_DIRS.has(entry.name)) continue;
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) out.push(...await walk(full));
    else if (entry.name.endsWith('.mjs') || entry.name.endsWith('.js')) out.push(full);
  }
  return out;
}

test('所有相对 import/export 路径都能解析到真实文件', async () => {
  const files = await walk(root);
  assert.ok(files.length >= 12, '应扫描到全部模块');
  const specRe = /(?:from|import)\s*['"]([^'"]+)['"]/g;
  const problems = [];
  for (const file of files) {
    const src = await readFile(file, 'utf8');
    let m;
    while ((m = specRe.exec(src))) {
      const spec = m[1];
      if (!spec.startsWith('.')) continue; // 裸模块（node: 内置等）跳过
      const target = path.resolve(path.dirname(file), spec);
      try {
        await readFile(target);
      } catch {
        problems.push(`${path.relative(root, file)} → ${spec}`);
      }
    }
  }
  assert.deepEqual(problems, [], '存在无法解析的相对导入');
});

test('页面引用的资源均在静态服务器白名单内', async () => {
  const { resolveTarget } = await import('../tools/preview.mjs');
  const html = await readFile(path.join(root, 'web/index.html'), 'utf8');
  const app = await readFile(path.join(root, 'web/app.mjs'), 'utf8');
  // HTML 中的根相对资源
  for (const ref of ['/web/styles.css', '/web/app.mjs']) {
    assert.ok(html.includes(`href="${ref}"`) || html.includes(`src="${ref}"`), `HTML 应引用 ${ref}`);
    assert.ok(resolveTarget(ref), `${ref} 不在白名单`);
  }
  // app.mjs fetch 的数据路由
  assert.ok(app.includes("fetch('/sample.json')"));
  assert.ok(resolveTarget('/sample.json'), '/sample.json 不在白名单');
});
