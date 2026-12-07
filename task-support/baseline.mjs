import assert from 'node:assert/strict'
import { JSDOM, VirtualConsole } from 'jsdom'
import { fixtureServer } from './serve.mjs'
const server = fixtureServer()
await new Promise(resolve => server.listen(0, '127.0.0.1', resolve))
const base = 'http://127.0.0.1:' + server.address().port
const names = ['pushes new url', 'url option accepts function', 'sets title to response title tag', 'popstate going back/forward in history']
let assertions = 0
try {
  for (const name of names) {
    const warnings = []
    const vc = new VirtualConsole()
    vc.on('jsdomError', e => warnings.push(e.message))
    const u = new URL('/', base); u.searchParams.set('filter', name)
    const dom = await JSDOM.fromURL(u.href.replaceAll('+', '%20'), { resources: 'usable', runScripts: 'dangerously', pretendToBeVisual: true, virtualConsole: vc })
    try {
      let result
      for (let i = 0; i < 200; i++) {
        result = dom.window.__qunitResult
        if (result) break
        await new Promise(resolve => setTimeout(resolve, 50))
      }
      assert.ok(result, 'existing QUnit test completed: ' + name + '; ' + warnings.join('; '))
      assert.ok(result.total > 0, 'nonempty assertion count')
      assert.equal(result.failed, 0, dom.window.document.querySelector('#qunit-tests')?.textContent)
      assertions += result.total
      console.log('UPSTREAM_QUNIT_OK ' + name + ' assertions=' + result.total)
      for (const warning of [...new Set(warnings)]) console.log('DOM_LIMITATION ' + warning)
    } finally { dom.window.close() }
  }
  console.log('PJAX_SEED_BASELINE_OK tests=' + names.length + ' assertions=' + assertions + ' layout=not-covered')
} finally {
  server.closeAllConnections()
  await new Promise(resolve => server.close(resolve))
}
