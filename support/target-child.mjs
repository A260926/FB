import {execute} from './cases.mjs';
import {resolve} from 'node:path';
import {pathToFileURL} from 'node:url';
await import(pathToFileURL(resolve(process.argv[2])).href);
const counts = await execute(['ordinary','retain','measure','release']);
if (!process.send) throw new Error('launch through support/run-future.mjs');
process.send({kind:'completed',counts});
process.disconnect();
