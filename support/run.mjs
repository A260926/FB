import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import http from 'node:http';
import { spawn, spawnSync } from 'node:child_process';
const root = path.resolve(import.meta.dirname, '..');
process.chdir(root);
const mode = process.argv[2];
if (!['baseline', 'target', 'serve'].includes(mode)) throw Error('usage: node support/run.mjs baseline|target|serve');
const file = mode === 'target' ? 'test/default-layers.browser.js' : 'support/existing.browser.js';
if (mode !== 'serve' && (!fs.statSync(file).isFile() || !fs.readFileSync(file, 'utf8').trim())) throw Error('missing/empty browser test: ' + file);
const compiled = spawnSync(process.execPath, ['support/build.mjs'], { cwd: root, encoding: 'utf8' });
process.stdout.write(compiled.stdout + compiled.stderr);
if (compiled.status !== 0) process.exit(compiled.status || 1);
const map = fs.readFileSync('support/import-map.json', 'utf8');
const page = `<!doctype html><meta charset="utf-8"><title>Shoelace production browser checks</title><script type="importmap">${map}</script><script>globalThis.__SHOELACE_VERSION__='2.20.1'</script><script type="module">
const checks=[],logs=[];const original=console.log;console.log=(...args)=>{logs.push(args.join(' '));original(...args)};
try {
 const {run}=await import('/${file}');
 if(typeof run!=='function')throw Error('test must export run(check)');
 await run((condition,label)=>{if(typeof label!=='string'||!label)throw Error('label required');if(!condition)throw Error('assertion failed: '+label);if(checks.includes(label))throw Error('duplicate assertion: '+label);checks.push(label)});
 if(checks.length===0)throw Error('no assertions');
 await fetch('/__result',{method:'POST',body:JSON.stringify({ok:true,checks,logs})});
}catch(error){await fetch('/__result',{method:'POST',body:JSON.stringify({ok:false,error:String(error.stack||error),checks,logs})})}
</script>`;
let resolveResult;
const resultPromise = new Promise(resolve => { resolveResult = resolve; });
const types = { '.js':'text/javascript', '.mjs':'text/javascript', '.json':'application/json', '.html':'text/html', '.css':'text/css', '.svg':'image/svg+xml' };
const server = http.createServer((req, res) => {
  const url = new URL(req.url, 'http://localhost');
  if (url.pathname === '/__result' && req.method === 'POST') {
    let body = ''; req.on('data', c => { body += c; if (body.length > 1048576) req.destroy(); });
    req.on('end', () => { try { resolveResult(JSON.parse(body)); res.end('received'); } catch { res.writeHead(400); res.end(); } }); return;
  }
  if (url.pathname === '/__checks') { res.setHeader('Content-Type', 'text/html'); res.end(page); return; }
  const requested = path.resolve(root, '.' + decodeURIComponent(url.pathname));
  if (!requested.startsWith(root + path.sep)) { res.writeHead(403); res.end(); return; }
  try { if (!fs.statSync(requested).isFile()) throw Error('file required'); res.setHeader('Content-Type', types[path.extname(requested)] || 'application/octet-stream'); res.end(fs.readFileSync(requested)); }
  catch { res.writeHead(404); res.end('not found'); }
});
await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
const base = `http://127.0.0.1:${server.address().port}`;
if (mode === 'serve') { console.log(`Open ${base}/demo/existing.html or ${base}/demo/default-layers.html`); }
else {
  const candidates = [process.env.CHROME_BIN, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '/Applications/Chromium.app/Contents/MacOS/Chromium', '/usr/bin/chromium', '/usr/bin/chromium-browser', '/usr/bin/google-chrome'].filter(Boolean);
  const chrome = candidates.find(p => fs.existsSync(p));
  if (!chrome) { server.close(); throw Error('Set CHROME_BIN to a local Chrome/Chromium executable'); }
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'shoelace-production-'));
  const browser = spawn(chrome, ['--headless', '--single-process', '--no-zygote', '--no-sandbox', '--disable-gpu', '--disable-background-networking', '--disable-component-update', '--no-first-run', `--user-data-dir=${profile}`, base + '/__checks'], { stdio: ['ignore','pipe','pipe'] });
  let browserLog = ''; browser.stderr.on('data', c => { browserLog += c; }); browser.stdout.on('data', c => { browserLog += c; });
  let timer;
  try {
    const result = await Promise.race([resultPromise, new Promise((_, reject) => { timer = setTimeout(() => reject(Error('browser did not report in 45 seconds\n' + browserLog.slice(-4000))), 45000); browser.once('error', reject); browser.once('exit', code => reject(Error('browser exited before checks: ' + code + '\n' + browserLog.slice(-4000)))); })]);
    clearTimeout(timer);
    for (const line of result.logs || []) console.log(line);
    console.log(JSON.stringify(result, null, 2));
    if (!result.ok) throw Error(result.error);
    if (mode === 'target') {
      for (const group of ['layers/', 'revisions/', 'reset-plan/', 'ownership/', 'submission/']) {
        if (!result.checks.some(label => label.startsWith(group))) throw Error('missing assertions: ' + group);
      }
      if (result.checks.length < 20) throw Error('target requires at least 20 distinct assertions');
      console.log('DEFAULT_LAYERS_CONTRACT_PASS');
    } else console.log('SHOELACE_EXISTING_BROWSER_PASS');
  } finally {
    clearTimeout(timer); browser.kill('SIGTERM');
    if (browser.exitCode === null) await new Promise(resolve => { browser.once('exit', resolve); setTimeout(() => { browser.kill('SIGKILL'); resolve(); }, 2000).unref(); });
    server.closeAllConnections(); await new Promise(resolve => server.close(resolve));
    fs.rmSync(profile, { recursive: true, force: true });
  }
}
