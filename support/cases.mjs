import assert from 'node:assert/strict';

export const cases = [];
export function scenario(group, name, body) {
  if (typeof group !== 'string' || typeof name !== 'string' || typeof body !== 'function') {
    throw new TypeError('scenario needs a group, name and function');
  }
  cases.push({group, name, body});
}

export async function execute(required) {
  const counts = Object.fromEntries(required.map(group => [group, 0]));
  for (const item of cases) {
    assert.ok(Object.hasOwn(counts, item.group), `unknown scenario group: ${item.group}`);
    let assertions = 0;
    const checks = Object.fromEntries(['equal', 'deepEqual', 'ok', 'throws', 'rejects', 'notEqual'].map(name => [name, (...args) => {
      assertions++;
      return assert[name](...args);
    }]));
    await item.body(checks);
    assert.ok(assertions > 0, `scenario has no checks: ${item.name}`);
    counts[item.group]++;
    console.log(`PASS ${item.group}: ${item.name} (${assertions} checks)`);
  }
  for (const group of required) assert.ok(counts[group] > 0, `missing scenario group: ${group}`);
  return counts;
}
