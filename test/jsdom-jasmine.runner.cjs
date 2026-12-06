// jsdom-based Jasmine runner for the DOM-heavy Knockout specs (normally executed by the
// Puppeteer/Chrome runner, which cannot launch inside this OS sandbox). Loads the same spec
// files as spec/runner.html into a jsdom window and reports pass/fail counts.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const { JSDOM } = require('jsdom');

const repoRoot = path.resolve(__dirname, '..');

// Parse the canonical spec list straight from spec/runner.html so this runner stays in sync.
const runnerHtml = fs.readFileSync(path.join(repoRoot, 'spec/runner.html'), 'utf8');
const defaultSpecFiles = Array.from(runnerHtml.matchAll(/src="([^"]+\.js)"/g))
    .map((m) => 'spec/' + m[1])
    .filter((p) => p.indexOf('spec/lib/') === -1); // Jasmine and loadDependencies are handled separately

// Subset may be overridden by passing paths as CLI args.
const specFiles = process.argv.slice(2).length ? process.argv.slice(2) : defaultSpecFiles;

const dom = new JSDOM('<!doctype html><html><body></body></html>', {
    url: 'https://example.test/app/',
    pretendToBeVisual: true,
    runScripts: 'outside-only'
});
const w = dom.window;
const context = dom.getInternalVMContext();

function load(rel) {
    vm.runInContext(fs.readFileSync(path.join(repoRoot, rel), 'utf8'), context, { filename: rel });
}

// Jasmine core + KO test extensions (no HTML reporter needed).
load('spec/lib/jasmine-1.2.0/jasmine.js');
load('spec/lib/jasmine.extensions.js');
// Knockout itself (the built debug bundle, same artifact Chrome would load).
load('build/output/knockout-latest.debug.js');
// The grunt bundle keeps DEBUG IIFE-local, but the debug-mode specs self-skip on window.DEBUG
// (mirroring build/knockout-raw.js, which declares it as a global script).
context.DEBUG = true;

// Spec files.
for (const spec of specFiles) {
    load(spec);
}

const env = context.jasmine.getEnv();
env.updateInterval = 0; // run without the reporter-driven timer pacing

const failures = [];
let total = 0, passed = 0, finished = false;
env.addReporter({
    reportSpecResults: function (spec) {
        total++;
        const results = spec.results();
        if (results.passed()) {
            passed++;
        } else {
            const messages = results.getItems().filter((i) => !i.passed()).map((i) => i.message);
            failures.push({ suite: spec.suite.description, spec: spec.description, messages });
        }
    },
    reportRunnerResults: function () {
        finished = true;
    }
});
env.execute();

const wait = (ms) => new Promise((r) => setTimeout(r, ms));
(async () => {
    for (let i = 0; i < 200 && !finished; i++) {
        await wait(25);
    }
    for (const f of failures.slice(0, 60)) {
        console.log('FAIL - ' + f.suite + ' :: ' + f.spec);
        for (const m of f.messages) {
            console.log('      ' + String(m).split('\n').join('\n      '));
        }
    }
    console.log('\nSpecs: ' + total + ', passed: ' + passed + ', failed: ' + (total - passed) +
        (finished ? '' : '  (RUNNER TIMED OUT)'));
    dom.window.close();
    process.exit(!finished || failures.length ? 1 : 0);
})();
