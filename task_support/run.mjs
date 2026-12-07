import { statSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
const target='test/validation-groups.test.mjs';
try { if (!statSync(target).isFile() || statSync(target).size === 0) throw Error(); }
catch { console.error('Required nonempty test file missing: '+target); process.exit(2); }
const r=spawnSync(process.execPath,['--import','./task_support/register.mjs','--test','test/baseline.test.mjs',target],{stdio:'inherit'});
process.exit(r.status ?? 1);
