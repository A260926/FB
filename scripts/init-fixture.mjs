// scripts/init-fixture.mjs — 从 fixtures/staging.json 构造/重建演示小仓。
// 用法：node scripts/init-fixture.mjs [repoDir]
// 默认位置：<项目根>/runtime/fixture-repo（server.mjs 首次启动时也会自动构造）。

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join, resolve } from 'node:path';
import { resetFixtureRepo, readState, gitVersion } from '../src/git-store.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..');
const fixture = JSON.parse(readFileSync(join(root, 'fixtures', 'staging.json'), 'utf8'));
const repoDir = resolve(process.argv[2] ?? join(root, 'runtime', 'fixture-repo'));

resetFixtureRepo(repoDir, fixture);
const state = readState(repoDir, fixture.path);
console.log('[init-fixture] 夹具仓已就绪:', repoDir);
console.log('[init-fixture] 目标路径:', fixture.path, '模式:', state.modes.index);
console.log('[init-fixture] HEAD 块数(HEAD→index):', state.staged.length);
console.log('[init-fixture] 未暂存块数(index→worktree):', state.remaining.length);
console.log('[init-fixture] Git:', gitVersion(repoDir));
