import fs from 'node:fs';
import { pathToFileURL } from 'node:url';
import path from 'node:path';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { randomBytes } from 'node:crypto';
if (!process.argv.includes('--worker')) {
  const nonce = randomBytes(16).toString('hex');
  const child = spawnSync(process.execPath, [new URL(import.meta.url).pathname, '--worker'], { cwd: process.cwd(), env: { ...process.env, TASK_VERIFY_NONCE: nonce }, encoding: 'utf8', timeout: 60000 });
  process.stdout.write(child.stdout || ''); process.stderr.write(child.stderr || '');
  const finished = (child.stdout || '').split('\n').includes('TASK_VERIFIED:' + nonce);
  if (child.status !== 0 || !finished) { console.error('Runner did not finish all required assertions'); process.exit(1); }
  process.exit(0);
}
const cfg = JSON.parse(fs.readFileSync(new URL('./contract.json', import.meta.url)));
const root = path.resolve(path.dirname(new URL(import.meta.url).pathname), '..');
const base = spawnSync(process.execPath, [path.join(root, 'task_support/baseline.mjs')], { cwd: root, encoding: 'utf8', timeout: 20000 });
process.stdout.write(base.stdout || ''); process.stderr.write(base.stderr || '');
if (base.status !== 0) throw new Error('Starting production baseline failed');
const target = path.join(root, cfg.target);
if (!fs.existsSync(target) || !fs.readFileSync(target, 'utf8').trim()) throw new Error('Missing or empty target test');
const cases = (await import(pathToFileURL(target))).default;
if (!Array.isArray(cases) || !cases.length) throw new Error('Export a nonempty default case array');
const names = new Set();
for (const c of cases) {
  if (!cfg.groups.includes(c.group) || typeof c.name !== 'string' || !c.name || names.has(c.name) || typeof c.run !== 'function' || c.skip || c.todo) throw new Error('Invalid, duplicate, skipped or todo case');
  names.add(c.name);
}
for (const group of cfg.groups) if (!cases.some(c => c.group === group)) throw new Error('Missing group: ' + group);
let total = 0;
for (const c of cases) {
  let checks = 0;
  const check = Object.fromEntries(['ok','equal','notEqual','deepEqual','notDeepEqual','throws','rejects','strictEqual'].map(k => [k, (...args) => { checks++; return assert[k](...args); }]));
  let timer;
  try {
    await Promise.race([Promise.resolve().then(() => c.run(check)), new Promise((_, reject) => { timer = setTimeout(() => reject(new Error('Case timeout')), 5000); })]);
  } finally { clearTimeout(timer); }
  if (!checks) throw new Error('No assertions: ' + c.name);
  total += checks;
  console.log('CASE', c.group, c.name, 'checks=' + checks);
}
console.log('TARGET_OK cases=' + cases.length + ' assertions=' + total);

console.log('TASK_VERIFIED:' + process.env.TASK_VERIFY_NONCE);
