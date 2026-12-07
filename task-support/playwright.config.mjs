import { defineConfig } from '@playwright/test'
import { existsSync } from 'node:fs'
import path from 'node:path'
const root = path.resolve(import.meta.dirname, '..')
const candidates = [process.env.CHROME_BIN, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '/usr/bin/chromium', '/usr/bin/chromium-browser', '/usr/bin/google-chrome'].filter(Boolean)
const executablePath = candidates.find(p => existsSync(p))
if (!executablePath) throw new Error('Install Chrome/Chromium and set CHROME_BIN to its executable')
export default defineConfig({
  testDir: path.join(root, 'src/tests'),
  testMatch: /(functional|integration)\/.*_tests\.js/,
  timeout: 15000,
  retries: 0,
  workers: 1,
  reporter: 'line',
  use: { baseURL: 'http://127.0.0.1:19038/', headless: true, hasTouch: true, launchOptions: { executablePath } },
  webServer: { command: 'node src/tests/server.mjs', cwd: root, env: { PORT: '19038' }, url: 'http://127.0.0.1:19038/src/tests/fixtures/test.js', timeout: 15000, reuseExistingServer: false }
})
