import { build, buildSync } from 'esbuild'
import { chromium } from 'playwright-core'
import { createServer } from 'node:http'
import { readFileSync, existsSync, mkdirSync, writeFileSync } from 'node:fs'
import { resolve, join, extname } from 'node:path'
import assert from 'node:assert/strict'

const target = process.argv.includes('--target')
const root = process.cwd()
const targetFile = 'test/merge-selection.spec.js'
if (target && !existsSync(targetFile)) throw new Error('Missing ' + targetFile)
const out = resolve('.support-out')
mkdirSync(out, { recursive: true })
const files = ['test/mergely.spec.js', 'test/markup.spec.js', 'test/merge.spec.js']
const entry = [
  `window.mocha = require('mocha/mocha.js');`,
  `window.expect = require('chai').expect;`,
  `mocha.setup({ui:'bdd',timeout:5000});`,
  `require('../src/mergely.css');`,
  ...files.map(file => `require(${JSON.stringify('../' + file)});`),
  ...(target ? [`describe('merge-selection-target',()=>require(${JSON.stringify('../' + targetFile)}));`] : []),
  `window.__failures=[];`,
  `window.__targetPasses=0;`,
  `const runner=mocha.run();`,
  `runner.on('pass',test=>{if(test.fullTitle().startsWith('merge-selection-target '))window.__targetPasses++;});`,
  `runner.on('fail',(test,error)=>window.__failures.push({name:test.fullTitle(),message:error.message}));`,
  `runner.on('end',()=>{window.__stats={...runner.stats};});`,
].join('\n')
writeFileSync(join(out, 'entry.js'), entry)
await build({
  entryPoints: [join(out, 'entry.js')], bundle: true, outfile: join(out, 'bundle.js'),
  platform: 'browser', nodePaths: [resolve('task_support/node_modules')],
  plugins: [{ name: 'upstream-worker-loader-equivalent', setup(builder) {
    builder.onLoad({ filter: /diff\.worker\.js$/ }, ({ path }) => {
      const worker = buildSync({ entryPoints: [path], bundle: true, write: false, platform: 'browser', format: 'iife' }).outputFiles[0].text
      return { contents: `module.exports={default:class extends Worker{constructor(){super(URL.createObjectURL(new Blob([${JSON.stringify(worker)}],{type:'text/javascript'})))}}}`, loader: 'js' }
    })
  } }],
})
writeFileSync(join(out, 'index.html'), '<!doctype html><html><head><link rel="stylesheet" href="/bundle.css"></head><body><div id="mocha"></div><script src="/bundle.js"></script></body></html>')
if (process.argv.includes('--build-only')) {
  console.log('BROWSER_BUNDLE_OK')
  process.exit(0)
}
const server = createServer((req, res) => {
  const name = req.url === '/' ? 'index.html' : req.url?.slice(1)
  if (!['index.html', 'bundle.js', 'bundle.css'].includes(name)) { res.writeHead(404).end(); return }
  const types = { '.html':'text/html', '.js':'text/javascript', '.css':'text/css' }
  res.setHeader('Content-Type', types[extname(name)])
  res.end(readFileSync(join(out, name)))
})
await new Promise(done => server.listen(0, '127.0.0.1', done))
let browser
try {
  browser = await chromium.launch({ channel: process.env.CHROME_BIN ? undefined : 'chrome', executablePath: process.env.CHROME_BIN || undefined, headless: true, args: ['--no-sandbox'] })
  const page = await browser.newPage()
  const errors = []
  page.on('pageerror', error => errors.push(error.message))
  await page.goto(`http://127.0.0.1:${server.address().port}`)
  await page.waitForFunction(() => !!window.__stats, undefined, { timeout: 120000 })
  const result = await page.evaluate(() => ({ stats: window.__stats, failures: window.__failures, targetPasses: window.__targetPasses }))
  console.log('UPSTREAM_BROWSER_RESULT ' + JSON.stringify(result))
  assert.equal(errors.length, 0, JSON.stringify(errors))
  assert.equal(result.stats.failures, 0, JSON.stringify(result.failures))
  assert.equal(result.stats.pending, 0)
  assert.ok(result.stats.passes > 0)
  if (target) {
    const body = readFileSync(targetFile, 'utf8')
    assert.ok(body.length > 0)
    assert.ok(result.targetPasses >= 4, 'Target must add at least four passing browser cases')
  } else {
    const merge = await page.evaluate(async () => {
      const host = document.createElement('div')
      host.id = 'single-merge-baseline'
      host.style.height = '300px'
      document.body.appendChild(host)
      const editor = new window.Mergely(host, { license: 'lgpl', change_timeout: 0, lhs: 'alpha\nleft\nomega', rhs: 'alpha\nright\nomega' })
      await new Promise(done => editor.once('updated', done))
      const before = { lhs: editor.get('lhs'), rhs: editor.get('rhs'), changes: editor.summary().numChanges }
      editor.scrollToDiff('next')
      editor.mergeCurrentChange('rhs')
      const after = { lhs: editor.get('lhs'), rhs: editor.get('rhs') }
      editor.unbind()
      host.remove()
      return { before, after }
    })
    assert.equal(merge.before.changes, 1)
    assert.equal(merge.before.rhs, 'alpha\nright\nomega')
    assert.equal(merge.after.lhs, 'alpha\nleft\nomega')
    assert.equal(merge.after.rhs, merge.after.lhs)
    console.log('BASELINE_SINGLE_MERGE ' + JSON.stringify(merge))
    console.log('BASELINE_OK')
  }
} finally {
  await browser?.close()
  await new Promise(done => server.close(done))
}
