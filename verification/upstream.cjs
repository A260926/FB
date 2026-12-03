// Baseline: unchanged upstream Tape tests that use manual dragging, with a real jsdom tree.
// This runner does not model browser layout or pointer hit testing.
const {JSDOM} = require('jsdom');
const dom = new JSDOM('<!doctype html><html><body></body></html>');
global.window = dom.window;
global.document = dom.window.document;
global.addEventListener = dom.window.addEventListener.bind(dom.window);
global.removeEventListener = dom.window.removeEventListener.bind(dom.window);
Object.defineProperty(global, 'navigator', {value:dom.window.navigator, configurable:true});
const tape = require('tape');
let failed = false;
let assertions = 0;
tape.createStream({objectMode:true}).on('data', r => { if (r.type === 'assert') { assertions++; if (!r.ok) failed=true; } });
['public-api', 'drake-api', 'classes', 'containers', 'defaults', 'cancel', 'end'].forEach(name => require('../test/' + name + '.js'));
tape.onFinish(() => { if (failed) process.exitCode=1; else if (assertions < 30) { console.error('Too few assertions: ' + assertions); process.exitCode=1; } else console.log('UPSTREAM_MANUAL_DOM_PASS assertions=' + assertions); dom.window.close(); });
