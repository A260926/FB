// Real-DOM verification for explicit foreach entry migration.
//
// Headless Chrome cannot launch inside this OS sandbox (its ProcessSingleton needs a Unix
// socket that Seatbelt denies), so this harness drives the same built knockout bundle against
// jsdom's DOM implementation: node identity, focus, disposal callbacks and async component
// loading are all exercised against real (non-mock) DOM objects.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const { JSDOM } = require('jsdom');

const repoRoot = path.resolve(__dirname, '..');
const bundlePath = path.join(repoRoot, 'build/output/knockout-latest.debug.js');
const scenarioPath = path.join(__dirname, 'foreach-migration.scenario.js');

const dom = new JSDOM('<!doctype html><html><body><div id="testNode"></div></body></html>', {
    url: 'https://example.test/app/',
    pretendToBeVisual: true,
    runScripts: 'outside-only'
});
const context = dom.getInternalVMContext();

// Load the built knockout bundle inside the window context (it reads window/document globals).
vm.runInContext(fs.readFileSync(bundlePath, 'utf8'), context, { filename: 'knockout-latest.debug.js' });
if (typeof context.ko === 'undefined' || !context.ko.utils.foreachMove) {
    throw new Error('ko.utils.foreachMove was not exported by the built bundle');
}
vm.runInContext(fs.readFileSync(scenarioPath, 'utf8'), context, { filename: 'foreach-migration.scenario.js' });

const waitFor = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

(async () => {
    // Allow the async component (ko.tasks / MutationObserver) work to finish.
    for (let i = 0; i < 50 && !dom.window.__MIGRATION_DONE; i++) {
        await waitFor(20);
    }
    const results = dom.window.__MIGRATION_RESULTS || [];
    const failed = results.filter((r) => !r.ok);
    for (const r of results) {
        console.log((r.ok ? 'PASS' : 'FAIL') + ' - ' + r.name + (r.ok ? '' : '\n        ' + r.error));
    }
    if (dom.window.__MIGRATION_FATAL) {
        console.log('\nFATAL (outside a named check):\n' + dom.window.__MIGRATION_FATAL);
    }
    console.log('\nChecks: ' + results.length + ', passed: ' + (results.length - failed.length) + ', failed: ' + failed.length);
    dom.window.close();
    process.exit(failed.length || dom.window.__MIGRATION_FATAL ? 1 : 0);
})();
