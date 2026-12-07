import { defineConfig } from '@playwright/test'
import { existsSync } from 'node:fs'
import path from 'node:path'
const root = path.resolve(import.meta.dirname, '..')
const executablePath = [process.env.CHROME_BIN, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '/usr/bin/chromium', '/usr/bin/google-chrome'].filter(Boolean).find(p => existsSync(p))
if (!executablePath) throw new Error('Set CHROME_BIN to Chrome/Chromium executable')
export default defineConfig({ testDir: path.join(root, 'test/browser'), testMatch: '**/*_tests.js', timeout: 15000, retries: 0, workers: 1, reporter: 'line', use: { baseURL: 'http://127.0.0.1:19039/', headless: true, launchOptions: { executablePath } }, webServer: { command: 'node task-support/serve.mjs', cwd: root, url: 'http://127.0.0.1:19039/', timeout: 15000, reuseExistingServer: false } })
