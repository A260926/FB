import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import {fileURLToPath, pathToFileURL} from 'node:url';
import {spawn} from 'node:child_process';
import {bundle} from './bundle.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const mode = process.argv[2] || 'baseline';
if (!['baseline', 'target'].includes(mode)) throw new Error('Use baseline or target');
const fixture = mode === 'baseline' ? '/fixtures/baseline.html' : '/tests/clipping.html';
if (!fs.existsSync(path.join(root, fixture))) throw new Error(`Missing ${fixture}`);
const chrome = process.env.CHROME_BIN || [
  '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  '/usr/bin/chromium', '/usr/bin/chromium-browser', '/usr/bin/google-chrome'
].find(p => fs.existsSync(p));
if (!chrome) throw new Error('Install Chrome/Chromium or set CHROME_BIN');
const server = http.createServer((req, res) => {
  const pathname = new URL(req.url, 'http://localhost').pathname;
  if (pathname === '/bundle.js') {
    res.setHeader('Content-Type', 'text/javascript');
    res.end(bundle(root));
    return;
  }
  const name = path.resolve(root, '.' + pathname);
  if (!name.startsWith(root + path.sep)) {res.writeHead(403).end(); return;}
  try {
    res.setHeader('Content-Type', name.endsWith('.html') ? 'text/html' : 'text/javascript');
    res.end(fs.readFileSync(name));
  } catch {res.writeHead(404).end();}
});
let serverUrl;
try {
  await new Promise((resolve, reject) => {server.once('error', reject); server.listen(0, '127.0.0.1', resolve);});
  serverUrl = `http://127.0.0.1:${server.address().port}`;
} catch (error) {
  if (error.code !== 'EPERM') throw error;
  // Sandboxes without local port binding fall back to a self-contained file URL.
  server.removeAllListeners('error');
  serverUrl = null;
}
let fallbackDir;
if (!serverUrl) {
  fallbackDir = fs.mkdtempSync(path.join(os.tmpdir(), 'tether-fixture-'));
  const html = fs.readFileSync(path.join(root, fixture), 'utf8')
    .replaceAll('src="/bundle.js"', 'src="./bundle.js"');
  fs.writeFileSync(path.join(fallbackDir, 'index.html'), html);
  fs.writeFileSync(path.join(fallbackDir, 'bundle.js'), bundle(root));
  serverUrl = pathToFileURL(path.join(fallbackDir, 'index.html')).href;
}
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'tether-browser-'));
let child;
try {
  const url = serverUrl.startsWith('file:') ? serverUrl : `${serverUrl}${fixture}`;
  child = spawn(chrome, ['--headless=new', '--disable-gpu', '--no-first-run',
    '--single-process', '--no-zygote', '--no-sandbox', '--in-process-gpu',
    '--disable-background-networking', '--disable-default-apps', '--no-proxy-server',
    '--disable-component-update', '--disable-sync', '--metrics-recording-only',
    `--user-data-dir=${profile}`, '--window-size=1000,800', '--dump-dom',
    '--virtual-time-budget=2000', url], {stdio: ['ignore', 'pipe', 'pipe']});
  let out = '', err = '';
  child.stdout.on('data', x => {out += x;});
  child.stderr.on('data', x => {err += x;});
  const timer = setTimeout(() => child.kill('SIGKILL'), 20000);
  const code = await new Promise((resolve, reject) => {child.once('error', reject); child.once('close', resolve);});
  clearTimeout(timer);
  const raw = out.match(/<pre id="result">([\s\S]*?)<\/pre>/)?.[1];
  if (code !== 0 || !raw) throw new Error(`Chrome exit=${code}; ${err.slice(-1500)}; ${out.slice(-1500)}`);
  const report = JSON.parse(raw.replaceAll('&lt;', '<').replaceAll('&gt;', '>').replaceAll('&amp;', '&'));
  console.log(JSON.stringify(report, null, 2));
  if (!report.ok || !Array.isArray(report.observations) || report.observations.length < 2) throw new Error('Browser assertions failed or empty report');
  console.log(`BROWSER_${mode.toUpperCase()}_PASS`);
} finally {
  child?.kill();
  await new Promise(resolve => server.close(resolve));
  if (fallbackDir) fs.rmSync(fallbackDir, {recursive: true, force: true, maxRetries: 5, retryDelay: 100});
  fs.rmSync(profile, {recursive: true, force: true, maxRetries: 5, retryDelay: 100});
}
