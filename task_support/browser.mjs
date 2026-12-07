import { spawnSync } from 'node:child_process';
import { existsSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { resolve, join } from 'node:path';
import { pathToFileURL } from 'node:url';
const mode = process.argv[2];
if (mode !== 'target') throw new Error('Usage: node task_support/browser.mjs target');
const page = resolve('task_support/target.html');
if (!existsSync(page)) throw new Error('Missing task_support/target.html: add executable browser regression tests');
const browser = process.env.BROWSER_BIN || ['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '/usr/bin/chromium', '/usr/bin/chromium-browser', '/usr/bin/google-chrome'].find(existsSync);
if (!browser) throw new Error('Set BROWSER_BIN to a local Chromium/Chrome executable');
const profile = mkdtempSync(join(tmpdir(), 'workbench-browser-'));
try {
  const result = spawnSync(browser, ['--headless', '--no-sandbox', '--no-first-run', '--disable-gpu',
    '--disable-background-networking', '--allow-file-access-from-files', '--user-data-dir=' + profile,
    '--virtual-time-budget=5000', '--dump-dom', pathToFileURL(page).href], { encoding: 'utf8', timeout: 30000, maxBuffer: 4 * 1024 * 1024 });
  process.stdout.write(result.stdout || ''); process.stderr.write(result.stderr || '');
  if (result.error) throw result.error;
  if (result.status !== 0) throw new Error('Browser terminated: ' + (result.status ?? result.signal));
  if (!/id="task-result"[^>]*data-status="pass"/.test(result.stdout)) throw new Error('Browser regression page did not report pass');
} finally { rmSync(profile, { recursive: true, force: true }); }
