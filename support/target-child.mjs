import {execute} from './cases.mjs';
await import('./flow.test.mjs');
const counts = await execute(['ordinary', 'path', 'validation', 'transition']);
if (!process.send) throw new Error('launch through support/run-target.mjs');
process.send({kind: 'completed', counts});
process.disconnect();
