// Author support: serves unmodified runtime modules and runs a native browser.
// This runner contains no target feature or target assertions.
import { createServer } from 'node:http';
import { readFile, stat, mkdtemp, rm } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import { resolve, extname, sep } from 'node:path';
import { tmpdir } from 'node:os';
import { spawn } from 'node:child_process';

const [page, marker] = process.argv.slice(2);
if (!page || !marker || !/^[A-Z0-9_]+$/.test(marker)) {
  throw Error('usage: node test/support-browser.mjs relative-page.html RESULT_MARKER');
}
const root = process.cwd();
const target = resolve(root, page);
if (!target.startsWith(root + sep) || !(await stat(target)).isFile()) {
  throw Error('page must exist inside source root');
}
const choices = [process.env.CHROME_BIN, '/usr/bin/chromium', '/usr/bin/chromium-browser',
  '/usr/bin/google-chrome', '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'].filter(Boolean);
const browser = choices.find(p => existsSync(p));
if (!browser) throw Error('A Chromium browser is required; set CHROME_BIN to its executable');
const types = { '.js': 'text/javascript', '.mjs': 'text/javascript', '.html': 'text/html', '.css': 'text/css' };
const server = createServer(async (req, res) => {
  try {
    const path = resolve(root, '.' + decodeURIComponent(new URL(req.url, 'http://local').pathname));
    if (!path.startsWith(root + sep)) throw Error('outside root');
    const content = await readFile(path);
    res.writeHead(200, { 'Content-Type': types[extname(path)] || 'application/octet-stream' });
    res.end(content);
  } catch {
    res.writeHead(404); res.end('not found');
  }
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const profile = await mkdtemp(resolve(tmpdir(), 'workbench-browser-'));
let timer;
try {
  const url = `http://127.0.0.1:${server.address().port}/${page}`;
  const child = spawn(browser, ['--headless', '--no-sandbox', '--disable-gpu',
    '--no-first-run', '--no-default-browser-check', '--disable-background-networking',
    `--user-data-dir=${profile}`, '--virtual-time-budget=3000', '--dump-dom', url],
    { stdio: ['ignore', 'pipe', 'pipe'] });
  let stdout = '', stderr = '';
  child.stdout.on('data', x => { stdout += x; });
  child.stderr.on('data', x => { stderr += x; });
  timer = setTimeout(() => child.kill('SIGKILL'), 25000);
  const code = await new Promise((yes, no) => {
    child.once('error', no); child.once('close', yes);
  });
  const match = stdout.match(/<output\b[^>]*\bid="seed-result"[^>]*>([\s\S]*?)<\/output>/);
  if (code !== 0 || !match || match[1].trim() !== marker) {
    process.stderr.write(stdout + '\n' + stderr);
    throw Error(`browser checks failed, browser exit=${code}`);
  }
  console.log(marker);
  console.log(`page=${page}; browser_exit=${code}; no npm packages installed`);
} finally {
  clearTimeout(timer);
  await new Promise(r => server.close(r));
  await rm(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 });
}
