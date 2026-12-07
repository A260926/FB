import './build.mjs';
import assert from 'node:assert/strict';
import { stat } from 'node:fs/promises';
const groups = ['baseline', 'refresh_race', 'session_switch', 'body_replay', 'abort_and_errors'];
const target = new URL('../test/auth-session.mjs', import.meta.url);
assert.ok((await stat(target)).size > 0, 'target file must not be empty');
const suite = (await import(target.href)).default;
assert.equal(typeof suite, 'function', 'export default async function(run) required');
const seen = new Set();
await suite(async (name, fn) => {
  assert.ok(groups.includes(name) && !seen.has(name), 'unknown or duplicate scenario: ' + name);
  assert.equal(typeof fn, 'function');
  let assertions = 0;
  const counted = new Proxy(assert, {
    apply(fn, receiver, args) { const result = Reflect.apply(fn, receiver, args); assertions++; return result; },
    get(target, key) {
      const value = Reflect.get(target, key);
      return typeof value === 'function' ? (...args) => {
        const result = Reflect.apply(value, target, args); assertions++; return result;
      } : value;
    }
  });
  await fn(counted);
  assert.ok(assertions > 0, 'scenario needs an executed assertion: ' + name);
  seen.add(name);
  console.log('TARGET', name, 'ASSERTIONS', assertions);
});
assert.equal(seen.size, groups.length, 'all scenarios must run');
console.log('TARGET_COMPLETE');
