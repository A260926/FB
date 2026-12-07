import assert from 'node:assert/strict'
import { spawn } from 'node:child_process'
import { mkdir } from 'node:fs/promises'
import { rollup } from 'rollup'
import resolve from '@rollup/plugin-node-resolve'
const root = new URL('../', import.meta.url)
await mkdir(new URL('.task-build/', root), { recursive: true })
const bundle = await rollup({ input: new URL('src/http/fetch_response.js', root).pathname, plugins: [resolve()] })
await bundle.write({ file: new URL('.task-build/fetch-response.mjs', root).pathname, format: 'es' })
await bundle.close()
const server = spawn(process.execPath, ['src/tests/server.mjs'], { cwd: root, env: { ...process.env, PORT: '19038' }, stdio: ['ignore', 'pipe', 'pipe'] })
let serverOutput = ''
server.stdout.on('data', x => { serverOutput += x })
server.stderr.on('data', x => { serverOutput += x })
const base = 'http://127.0.0.1:19038'
try {
  let ready = false
  for (let i = 0; i < 100; i++) {
    if (server.exitCode !== null) throw new Error(serverOutput)
    try { if ((await fetch(base + '/src/tests/fixtures/form.html')).ok) { ready = true; break } } catch {}
    await new Promise(r => setTimeout(r, 50))
  }
  assert.ok(ready, 'upstream fixture server starts')
  // FetchResponse.location uses the same URL expansion routine as browser code.
  // An explicit base URI is the only document context this HTTP-only baseline supplies.
  globalThis.document = { baseURI: base + '/src/tests/fixtures/form.html' }
  const { FetchResponse } = await import(new URL('.task-build/fetch-response.mjs', root))
  const send = (path, data) => fetch(base + '/__turbo/' + path, { method: 'POST', headers: { Accept: 'text/html' }, body: new URLSearchParams(data) })
  const redirected = new FetchResponse(await send('redirect', { path: '/src/tests/fixtures/one.html', greeting: 'seed' }))
  assert.equal(redirected.statusCode, 200)
  assert.equal(redirected.redirected, true)
  assert.equal(redirected.location.pathname, '/src/tests/fixtures/one.html')
  assert.equal(redirected.location.searchParams.get('greeting'), 'seed')
  assert.match(await redirected.responseHTML, /<h1>One<\/h1>/)
  console.log('UPSTREAM_303_RESPONSE_OK status=200 redirected=true location=one.html')
  const rejected = new FetchResponse(await send('reject', { status: '422' }))
  assert.equal(rejected.clientError, true)
  assert.equal(rejected.serverError, false)
  assert.equal(rejected.statusCode, 422)
  assert.equal(rejected.redirected, false)
  assert.ok(rejected.isHTML)
  assert.match(await rejected.responseHTML, /Unprocessable Content/)
  assert.match(await rejected.responseHTML, /turbo-frame/)
  console.log('UPSTREAM_422_RESPONSE_OK clientError=true html=true body-clones-readable')
  console.log('SEED_HTTP_BASELINE_OK checks=2 browser-rendering=not-covered')
} finally {
  server.kill('SIGTERM')
  if (server.exitCode === null) await new Promise(resolve => server.once('exit', resolve))
}
