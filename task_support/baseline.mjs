import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const core = require('../lib/jasmine-core/jasmine.js');
const jasmine = core.core(core);
const env = new jasmine.Env();
env.configure({ random: false });
const api = core.interface(jasmine, env);
const events = [];
env.addReporter({ specStarted: r => events.push('start:' + r.description), specDone: r => events.push('done:' + r.status) });
api.describe('component', () => {
  api.it('updates asynchronously', async () => { const x = await Promise.resolve(42); api.expect(x).toBe(42); });
  api.it('reports real failures', () => { api.expect('actual').toBe('expected'); });
});
const result = await env.execute();
assert.equal(result.overallStatus, 'failed');
assert.deepEqual(events, ['start:updates asynchronously','done:passed','start:reports real failures','done:failed']);
console.log('BASELINE_OK real_jasmine_env async_spec_passed failing_spec_reported assertions=2');
console.log('GAP_OBSERVED no embeddable session or interaction evidence entry');
