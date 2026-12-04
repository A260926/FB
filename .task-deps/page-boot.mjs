import pkg from '../.task-deps/node_modules/jsdom/lib/api.js';
const { JSDOM } = pkg;
const errors = [];
const dom = await JSDOM.fromFile(path.resolve('task_support/feature.html'), {
    runScripts: 'dangerously',
    resources: 'usable',
    pretendToBeVisual: true,
    beforeParse(window) {
        window.addEventListener('error', e => errors.push(String(e.message)));
    }
});
import path from 'node:path';
await new Promise(r => setTimeout(r, 1500));
const result = dom.window.document.querySelector('#result').textContent;
console.log('result:', result.slice(0, 260));
console.log('page errors:', errors);
console.log('demo editor active:', !!dom.window.__demoEditor && dom.window.__demoEditor.isActive);
