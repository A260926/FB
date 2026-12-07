import test from 'node:test';
import assert from 'node:assert/strict';
import {createServer} from 'node:http';
import {readFile, access, mkdtemp, rm} from 'node:fs/promises';
import {spawn} from 'node:child_process';
import {tmpdir} from 'node:os';
import {resolve, extname, join} from 'node:path';

const root = resolve(import.meta.dirname, '..');
async function browser() {
  const candidates = process.env.CHROME_BIN ? [process.env.CHROME_BIN] : [
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
    '/usr/bin/chromium', '/usr/bin/chromium-browser', '/usr/bin/google-chrome'
  ];
  for (const path of candidates) {try {await access(path); return path;} catch {}}
  throw new Error('Set CHROME_BIN to an installed Chrome/Chromium executable');
}

test('upstream vanilla adapter in a real HTMLInputElement', {timeout: 45000}, async () => {
  const server = createServer(async (req, res) => {
    try {
      let path = resolve(root, '.' + decodeURIComponent(new URL(req.url, 'http://localhost').pathname));
      assert.ok(path.startsWith(root + '/'));
      if (!extname(path)) path += '.js';
      const body = await readFile(path);
      res.writeHead(200, {'content-type': extname(path) === '.html' ? 'text/html' : 'text/javascript', 'cache-control':'no-store'});
      res.end(body);
    } catch (err) {res.writeHead(404); res.end('File unavailable');}
  });
  await new Promise((resolve, reject) => {server.once('error', reject); server.listen(0, '127.0.0.1', resolve);});
  const profile = await mkdtemp(join(tmpdir(), 'text-mask-browser-'));
  try {
    const executable = await browser();
    console.log('BROWSER ' + executable);
    const url = `http://127.0.0.1:${server.address().port}/support/baseline.html`;
    const result = await new Promise((resolve, reject) => {
      const child = spawn(executable, ['--headless', '--no-sandbox', '--disable-gpu', '--no-first-run', '--disable-background-networking', '--disable-component-update', '--disable-extensions', '--disable-breakpad', '--password-store=basic', '--use-mock-keychain', '--user-data-dir=' + profile, '--dump-dom', '--virtual-time-budget=3000', url]);
      let stdout = '', stderr = '';
      const timer = setTimeout(() => {child.kill('SIGKILL'); reject(new Error('Chrome timed out'));}, 35000);
      child.stdout.on('data', data => stdout += data); child.stderr.on('data', data => stderr += data);
      child.once('error', err => {clearTimeout(timer); reject(err);});
      child.once('close', (code, signal) => {clearTimeout(timer); resolve({code, signal, stdout, stderr});});
    });
    assert.equal(result.code, 0, 'signal=' + result.signal + '\n' + result.stderr.slice(-3000));
    const observations = result.stdout.match(/<pre id="result"[^>]*>([\s\S]*?)<\/pre>/)?.[1];
    console.log((observations || result.stdout).slice(0, 6000));
    assert.match(result.stdout, /data-status="passed"/, result.stderr.slice(-2000));
  } finally {
    await new Promise(resolve => server.close(resolve));
    await rm(profile, {recursive: true, force: true, maxRetries: 3});
  }
});
