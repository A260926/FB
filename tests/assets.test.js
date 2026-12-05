import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile, access } from 'node:fs/promises';

const root = new URL('../', import.meta.url);

async function exists(relative) {
  try {
    await access(new URL(relative, root));
    return true;
  } catch {
    return false;
  }
}

test('index.html 引用的样式与脚本都存在', async () => {
  const html = await readFile(new URL('index.html', root), 'utf8');
  const refs = [...html.matchAll(/(?:href|src)="(\.\/[^"]+)"/g)].map((match) =>
    match[1].replace(/^\.\//, ''),
  );
  assert.ok(refs.length >= 2);
  for (const ref of refs) {
    assert.equal(await exists(ref), true, `缺少 ${ref}`);
  }
});

test('模块引用链完整且都是本地文件', async () => {
  for (const file of [
    'src/app.js',
    'src/core.js',
    'src/session.js',
    'src/renderer.js',
    'src/view.js',
  ]) {
    const source = await readFile(new URL(file, root), 'utf8');
    const imports = [...source.matchAll(/from '(\.\/[^']+)'/g)].map((match) => match[1]);
    for (const spec of imports) {
      const resolved = file.replace(/[^/]+$/, '') + spec.replace(/^\.\//, '');
      assert.equal(await exists(resolved), true, `${file} 引用了缺失的 ${spec}`);
    }
  }
});

test('预览服务提供的静态路径都在仓库中存在', async () => {
  const source = await readFile(new URL('tools/preview.mjs', root), 'utf8');
  const entries = [...source.matchAll(/\['([^']+)',\s*\['([^']+)'/g)];
  assert.ok(entries.length >= 5);
  for (const [, route, file] of entries) {
    assert.equal(await exists(file), true, `路由 ${route} 指向缺失文件 ${file}`);
  }
  assert.match(source, /127\.0\.0\.1/);
});
