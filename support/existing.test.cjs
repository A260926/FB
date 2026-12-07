'use strict'
const { test } = require('node:test')
const assert = require('node:assert/strict')
const http = require('node:http')
const Koa = require('../lib/application')
async function withApp(app, fn) {
  const server = http.createServer(app.callback())
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve))
  const get = (headers = {}, method = 'GET', url = '/') => new Promise((resolve, reject) => {
    const request = http.request({ hostname: '127.0.0.1', port: server.address().port, path: url, headers, method }, res => {
      let body = ''; res.setEncoding('utf8'); res.on('data', c => { body += c }); res.on('end', () => resolve({ status: res.statusCode, headers: res.headers, body }))
    }); request.on('error', reject); request.end()
  })
  try { await fn(get) } finally { await new Promise(resolve => server.close(resolve)) }
}
test('production negotiation and onion headers', async () => {
  const app = new Koa(); const steps = []
  app.use(async (ctx, next) => {
    steps.push('outer-in'); ctx.vary('X-Tenant'); await next(); steps.push('outer-out'); ctx.append('Vary', 'X-Theme')
  })
  app.use(ctx => {
    steps.push('inner')
    const result = [ctx.accepts(['json', 'html']), ctx.request.acceptsLanguages('en', 'fr'), ctx.acceptsCharsets('utf-8', 'iso-8859-1'), ctx.request.acceptsEncodings('gzip', 'identity')]
    assert.equal(ctx.accepts('png'), false)
    ctx.body = result
  })
  await withApp(app, async get => {
    const r = await get({ Accept: 'text/html;q=0.9,application/json;q=0.4', 'Accept-Language': 'fr,en;q=0.2', 'Accept-Charset': 'utf-8', 'Accept-Encoding': 'gzip' })
    assert.equal(r.status, 200); assert.deepEqual(JSON.parse(r.body), ['html', 'fr', 'utf-8', 'gzip'])
    assert.match(r.headers.vary, /X-Tenant/); assert.match(r.headers.vary, /X-Theme/)
    assert.deepEqual(steps, ['outer-in', 'inner', 'outer-out'])
    console.log('BASELINE_NEGOTIATION_ONION_ASSERTED')
  })
})
test('production conditional HEAD and error exit', async () => {
  const app = new Koa(); app.silent = true
  app.use(ctx => {
    ctx.accepts('json', 'html'); ctx.vary('X-Tenant')
    if (ctx.path === '/fail') { const e = new Error('unsupported'); e.status = 406; e.expose = true; e.headers = { Vary: 'X-Error' }; throw e }
    ctx.etag = 'page-v1'; ctx.body = 'page'; if (ctx.fresh) ctx.status = 304
  })
  await withApp(app, async get => {
    const normal = await get(); assert.equal(normal.body, 'page')
    const cached = await get({ 'If-None-Match': normal.headers.etag }); assert.equal(cached.status, 304); assert.equal(cached.body, ''); assert.equal(cached.headers.vary, 'X-Tenant')
    const head = await get({}, 'HEAD'); assert.equal(head.status, 200); assert.equal(head.body, ''); assert.equal(head.headers.etag, normal.headers.etag)
    const failed = await get({}, 'GET', '/fail'); assert.equal(failed.status, 406); assert.equal(failed.body, 'unsupported'); assert.equal(failed.headers.vary, 'X-Error')
    console.log('BASELINE_HEAD_FRESH_ERROR_ASSERTED')
  })
})
test('production flush and concurrent request contexts', async () => {
  const app = new Koa(); let arrive; let release
  const entered = new Promise(r => { arrive = r }); const gate = new Promise(r => { release = r })
  app.use(async ctx => {
    if (ctx.path === '/slow') { ctx.state.branch = ctx.acceptsLanguages('en', 'fr'); arrive(); await gate; ctx.body = ctx.state.branch }
    else { ctx.state.branch = ctx.acceptsCharsets('utf-8'); ctx.status = 200; ctx.vary('X-Immediate'); ctx.response.flushHeaders(); ctx.res.end(ctx.state.branch) }
  })
  await withApp(app, async get => {
    const slow = get({ 'Accept-Language': 'fr' }, 'GET', '/slow'); await entered
    const fast = await get({ 'Accept-Charset': 'utf-8' }, 'GET', '/fast'); assert.equal(fast.body, 'utf-8'); assert.equal(fast.headers.vary, 'X-Immediate')
    release(); assert.equal((await slow).body, 'fr'); console.log('BASELINE_FLUSH_CONTEXT_ISOLATION_ASSERTED')
  })
})
