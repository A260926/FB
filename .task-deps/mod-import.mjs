import pkg from '../.task-deps/node_modules/jsdom/lib/api.js';
const { JSDOM } = pkg;
const dom = await JSDOM.fromFile(path.resolve('task_support/feature.html'), {
    runScripts: 'dangerously', resources: 'usable', pretendToBeVisual: true
});
import path from 'node:path';
await new Promise(r => setTimeout(r, 1200));
const w = dom.window;
try {
    const mod = await w.eval("import('../tests/feature-cases.mjs')");
    console.log('imported run type:', typeof mod.run);
} catch (e) {
    console.log('import error (jsdom-only expected):', e.message);
}
