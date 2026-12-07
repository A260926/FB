'use strict'
// Development module server only; no media scheduling or feature implementation.
const http = require('node:http')
const fs = require('node:fs')
const path = require('node:path')
const root = path.resolve(__dirname,'..')
const version = require('../package.json').version
const port = Number(process.argv[2] || 8080)
http.createServer((req,res) => {
  let pathname
  try { pathname = decodeURIComponent(new URL(req.url,'http://localhost').pathname) }
  catch { res.writeHead(400).end();return }
  if (pathname === '/support/debounce.mjs') {
    res.setHeader('Content-Type','text/javascript')
    res.end('const module={exports:{}};\n'+fs.readFileSync(path.join(__dirname,'vendor/debounce/index.js'),'utf8')+'\nexport default module.exports;\n'); return
  }
  if (pathname === '/support/version.js') {
    res.setHeader('Content-Type','text/javascript');res.end('globalThis.__VERSION__='+JSON.stringify(version)+';');return
  }
  let file = path.resolve(root,'.'+pathname)
  if (!file.startsWith(root+path.sep)) { res.writeHead(403).end();return }
  if (!fs.existsSync(file) && fs.existsSync(file+'.js')) file += '.js'
  if (fs.existsSync(file) && fs.statSync(file).isDirectory()) {
    res.writeHead(302,{Location:pathname.replace(/\/$/,'')+'/index.js'}).end();return
  }
  if (!fs.existsSync(file) || !fs.statSync(file).isFile()) {res.writeHead(404).end();return}
  const ext=path.extname(file)
  res.setHeader('Content-Type',ext==='.html'?'text/html':ext==='.json'?'application/json':'text/javascript')
  fs.createReadStream(file).pipe(res)
}).listen(port,'127.0.0.1',()=>console.log('Source modules available at http://127.0.0.1:'+port))
