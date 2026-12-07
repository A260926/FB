const assert = require('node:assert/strict');
const {
  createWorkflowMachineBuilder, createActivitySet, createAtomActivityFromHandler,
  createForkActivity, branchName, skip, createSignalActivity, signalSignalActivity
} = require('../.baseline-build/index.js');
const task = (id, type = 'log') => ({ id, type, name: id, componentType: 'task', properties: {} });
const fork = { id: 'pick', type: 'pick', name: 'pick', componentType: 'switch', properties: {},
  branches: { alpha: [task('a'), task('wait', 'wait'), task('b')], beta: [task('x')] } };
const definition = { sequence: [task('before'), fork, task('after')], properties: {} };
const activities = createActivitySet([
  createAtomActivityFromHandler('log', async (s, g) => { g.logs.push(s.id); }),
  createForkActivity('pick', { init: () => ({}), handler: async (_, g) => {
    g.calls++;
    return g.mode === 'skip' ? skip() : branchName(g.mode);
  } }),
  createSignalActivity('wait', { init: () => ({}),
    beforeSignal: async (_, g) => { g.logs.push('waiting'); },
    afterSignal: async (_, g) => { g.logs.push('resumed'); }
  })
]);
const machine = createWorkflowMachineBuilder(activities).build(definition);
async function until(predicate) {
  for (let i = 0; i < 100; i++) {
    if (predicate()) return;
    await new Promise(resolve => setImmediate(resolve));
  }
  throw new Error('expected state was not reached');
}
async function run(mode) {
  const i = machine.create({ init: () => ({ logs: [], calls: 0, mode }) });
  i.start();
  await until(() => !i.isRunning());
  return i.getSnapshot();
}
(async () => {
  const single = await run('beta');
  assert.equal(single.isFinished(), true);
  assert.deepEqual(single.globalState.logs, ['before', 'x', 'after']);
  const skipped = await run('skip');
  assert.deepEqual(skipped.globalState.logs, ['before', 'after']);
  const bad = await run('missing');
  assert.equal(bad.isFailed(), true);
  assert.equal(bad.unhandledError.stepId, 'pick');
  assert.deepEqual(bad.globalState.logs, ['before']);
  const first = machine.create({ init: () => ({ logs: [], calls: 0, mode: 'alpha' }) });
  first.start();
  await until(() => first.getSnapshot().getStatePaths().some(p => p.includes('WAIT_FOR_SIGNAL')));
  const serialized = JSON.parse(JSON.stringify(first.serializeSnapshot()));
  assert.equal(first.tryStop(), true);
  const second = machine.deserializeSnapshot(serialized);
  second.start();
  assert.deepEqual(second.getSnapshot().globalState.logs, ['before', 'a', 'waiting']);
  signalSignalActivity(second, {});
  await until(() => !second.isRunning());
  const final = second.getSnapshot();
  assert.equal(final.isFinished(), true);
  assert.equal(final.globalState.calls, 1);
  assert.deepEqual(final.globalState.logs, ['before', 'a', 'waiting', 'resumed', 'b', 'after']);
  console.log('BASELINE_OK single=before,x,after skip=before,after invalid=pick snapshot=before,a,waiting,resumed,b,after selector_calls=1');
})().catch(error => { console.error(error); process.exitCode = 1; });
