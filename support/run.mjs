import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { spawnSync } from 'node:child_process';
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const mode = process.argv[2];
if (!['baseline','browser-baseline','target'].includes(mode)) throw Error('usage: node support/run.mjs baseline|target');
if (mode === 'baseline') {
  const child=spawnSync(process.execPath,[path.join(root,'support/baseline.node.mjs')],{stdio:'inherit',timeout:10000});
  process.exit(child.status ?? 1);
}
if (mode === 'target' && !fs.existsSync(path.join(root,'tests/scroll-margin.browser.js'))) throw Error('tests/scroll-margin.browser.js missing');
const chrome = process.env.CHROME_BIN || ['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'].find(file => fs.existsSync(file));
if (!chrome) throw Error('Chrome/Chromium required; set CHROME_BIN');
const profile = fs.mkdtempSync(path.join(os.tmpdir(),'workbench-browser-'));
const url = pathToFileURL(path.join(root,'support/runner.html')); url.searchParams.set('mode',mode === 'browser-baseline' ? 'baseline' : mode);
try {
  const version = spawnSync(chrome,['--version'],{encoding:'utf8',timeout:5000});
  console.log('BROWSER '+version.stdout.trim());
  const run = spawnSync(chrome,['--headless','--no-sandbox','--disable-gpu','--no-first-run','--no-default-browser-check','--disable-background-networking','--disable-component-update','--disable-sync','--allow-file-access-from-files','--host-resolver-rules=MAP * ~NOTFOUND','--window-size=1000,800','--virtual-time-budget=8000','--dump-dom',`--user-data-dir=${profile}`,url.href],{encoding:'utf8',timeout:30000,maxBuffer:4*1024*1024});
  if (run.error || run.status !== 0) throw Error(`browser failed status=${run.status} signal=${run.signal}: ${run.error || run.stderr}`);
  const found = /<pre id="result"[^>]*>([\s\S]*?)<\/pre>/.exec(run.stdout);
  if (!found) throw Error('result element missing: '+run.stdout.slice(-2000));
  const decoded = found[1].replace(/&lt;/g,'<').replace(/&gt;/g,'>').replace(/&quot;/g,'"').replace(/&#39;/g,"'").replace(/&amp;/g,'&');
  const report = JSON.parse(decoded);
  console.log(JSON.stringify(report,null,2));
  if (report.status !== 'passed') throw Error('browser checks did not pass');
  console.log(mode === 'target' ? 'CHECK_TARGET_TEST_EXECUTED' : 'CHECK_BROWSER_BASELINE_OK');
} finally { fs.rmSync(profile,{recursive:true,force:true}); }
