'use strict';
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const {spawnSync} = require('node:child_process');
const {pathToFileURL} = require('node:url');
const root = path.resolve(__dirname, '..');
const mode = process.argv[2] || 'baseline';
if (!['baseline', 'target'].includes(mode)) throw Error('mode must be baseline or target');
if (mode === 'target') {
  const target = path.join(root, 'regression/scoped-sequences.js');
  if (!fs.existsSync(target) || !fs.statSync(target).size) throw Error('missing regression/scoped-sequences.js');
}
const candidates = [process.env.CHROME_BIN, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', 'chromium', 'chromium-browser', 'google-chrome'].filter(Boolean);
const chrome = candidates.find(bin => spawnSync(bin, ['--version'], {encoding: 'utf8', timeout:10000}).status === 0);
if (!chrome) throw Error('Chrome/Chromium unavailable; set CHROME_BIN');
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'mousetrap-scope-browser-'));
try {
  const page = pathToFileURL(path.join(root, 'task_support/browser.html'));
  page.searchParams.set('mode', mode);
  const args = ['--headless','--no-sandbox','--single-process','--no-zygote','--disable-gpu','--disable-dev-shm-usage','--disable-background-networking','--no-first-run','--allow-file-access-from-files','--dump-dom','--virtual-time-budget=10000',`--user-data-dir=${profile}`,page.href];
  const run = spawnSync(chrome, args, {encoding:'utf8', timeout:45000, maxBuffer:8*1024*1024});
  if (run.error || run.status !== 0) throw Error(`browser failed: ${run.error || run.status}\n${run.stderr}`);
  const match = run.stdout.match(/<pre id="task-result" data-result="([A-Za-z0-9+/=]+)"/);
  if (!match) throw Error(`browser produced no completion result\n${run.stderr}\n${run.stdout.slice(-2000)}`);
  const report = JSON.parse(Buffer.from(match[1], 'base64').toString('utf8'));
  for (const line of report.logs || []) console.log(line);
  if (!report.ok) throw Error(report.error || 'browser assertions failed');
  const groups = mode === 'baseline' ? ['existing'] : ['arbitration','focusPruning','lifecycle'];
  for (const group of groups) {
    if (!Number.isInteger(report.counts[group]) || report.counts[group]<1) throw Error(`no assertions for ${group}`);
    console.log(`BROWSER_GROUP_DONE ${group} checks=${report.counts[group]}`);
  }
  console.log(mode === 'baseline' ? 'BROWSER_BASELINE_PASS' : 'BROWSER_TARGET_PASS');
} finally { fs.rmSync(profile, {recursive:true,force:true}); }
