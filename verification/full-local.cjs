'use strict';

// Local-only regression runner. The canonical suite is `browserify test/*.js |
// tape-run`; this harness gives every test file its own jsdom global so that
// undisposed drag instances from one file can't touch another file's DOM.
var path = require('path');
var spawnSync = require('child_process').spawnSync;
var fs = require('fs');

if (process.argv[2] === '--run') {
  runOne(process.argv[3]);
  return;
}

var testDir = path.join(__dirname, '..', 'test');
var files = fs.readdirSync(testDir)
  .filter(function (f) { return f.indexOf('.js') !== -1; })
  .map(function (f) { return path.join(testDir, f); });

var failed = 0;
files.forEach(function (file) {
  var result = spawnSync(process.execPath, [__filename, '--run', file], { encoding: 'utf8', timeout: 30000 });
  var out = (result.stdout || '') + (result.stderr || '');
  var summary = out.split('\n').filter(function (line) {
    return /^# (tests|pass|fail|todo|skip)\b/.test(line);
  }).join(' ');
  var status = result.error && result.error.code === 'ETIMEDOUT' ? 'TIMEOUT' : (result.status === 0 ? 'OK' : 'FAIL');
  console.log(path.basename(file) + ' -> ' + status + '  ' + summary);
  if (result.status !== 0) {
    failed++;
    console.log(out);
  }
});

process.exit(failed === 0 ? 0 : 1);

function runOne (file) {
  var JSDOM = require('jsdom').JSDOM;
  var dom = new JSDOM('<!doctype html><html><body></body></html>');
  global.window = dom.window;
  global.document = dom.window.document;
  Object.defineProperty(global, 'navigator', { value: dom.window.navigator, configurable: true });
  global.addEventListener = dom.window.addEventListener.bind(dom.window);
  global.removeEventListener = dom.window.removeEventListener.bind(dom.window);
  // jsdom has no layout engine; existing mouse-driven tests only need a defined result
  global.document.elementFromPoint = function () { return dom.window.document.documentElement; };
  var tape = require('tape');
  var failed = false;
  process.on('uncaughtException', function (err) {
    console.error('UNCAUGHT', err && err.stack ? err.stack : err);
    process.exitCode = 1;
  });
  tape.createStream({ objectMode: true }).on('data', function (r) {
    if (r.type === 'assert' && !r.ok) { failed = true; }
  });
  try {
    require(file);
  } catch (err) {
    console.error('REQUIRE_THREW', err && err.stack ? err.stack : err);
    process.exitCode = 1;
  }
  tape.onFinish(function () {
    process.exitCode = failed ? 1 : 0;
    dom.window.close();
  });
}
