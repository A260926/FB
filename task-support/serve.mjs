import http from 'node:http'
import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')
const types = { '.js': 'text/javascript', '.css': 'text/css', '.html': 'text/html' }
export function fixtureServer() {
  return http.createServer(async (req, res) => {
    try {
      const u = new URL(req.url, 'http://localhost')
      if (u.pathname === '/') {
        res.setHeader('Content-Type', 'text/html')
        return res.end(`<!doctype html><html><head><script src="/vendor/jquery-3.2.js"></script><script src="/vendor/qunit.js"></script><script>QUnit.config.testTimeout=5000;QUnit.done(function(result){window.__qunitResult=result});</script><script src="/jquery.pjax.js"></script><script src="/test/unit/helpers.js"></script><script src="/test/unit/pjax.js"></script></head><body><div id="qunit"></div><div id="qunit-fixture"></div></body></html>`)
      }
      if (/^\/[a-z_]+\.html$/.test(u.pathname)) {
        const name = u.pathname.slice(1, -5)
        const pjax = req.headers['x-pjax'] && !u.searchParams.has('layout')
        let title = ''
        let body = await readFile(path.join(root, 'test/views', name + '.erb'), 'utf8')
        body = body.replace(/<%= title '([^']*)' %>/g, (_, value) => { title = value; return pjax ? '<title>' + value + '</title>' : '' })
        if (/<%/.test(body)) throw new Error('This Node fixture adapter does not interpret arbitrary Ruby templates: ' + name)
        if (pjax) {
          res.setHeader('X-PJAX-URL', 'http://' + req.headers.host + req.url)
          res.setHeader('X-PJAX-Version', 'v1')
        } else {
          const layout = await readFile(path.join(root, 'test/views/layout.erb'), 'utf8')
          body = layout.replace('<%= @title %>', title).replaceAll('<%= jquery_version %>', '3.2').replace('<%= yield %>', body)
        }
        res.setHeader('Content-Type', 'text/html')
        return res.end(body)
      }
      let relative = decodeURIComponent(u.pathname).replace(/^\/+/, '')
      if (relative.startsWith('task/')) relative = 'task-support/fixtures/' + relative.slice(5)
      const file = path.resolve(root, relative)
      if (!file.startsWith(root + path.sep) || relative.includes('node_modules') || relative.startsWith('.')) { res.writeHead(403); return res.end() }
      const data = await readFile(file)
      res.setHeader('Content-Type', types[path.extname(file)] || 'application/octet-stream')
      res.end(data)
    } catch (e) {
      res.writeHead(404, { 'Content-Type': 'text/plain' }); res.end(String(e.message))
    }
  })
}
if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const server = fixtureServer()
  server.listen(Number(process.env.PORT || 19039), '127.0.0.1', () => console.log('PJAX fixture adapter ready'))
}
