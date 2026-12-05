import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const types = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.md', 'text/plain; charset=utf-8'],
]);
// 静态根：index.html 即工作台；另保留开发输入材料的查阅路由。
const aliases = new Map([['/sample.json', 'fixtures/sample.json'], ['/request.txt', 'REQUEST.md']]);
const server = http.createServer(async (req, res) => {
  let pathname = decodeURIComponent(new URL(req.url, 'http://localhost').pathname);
  if (pathname === '/') pathname = '/index.html';
  const rel = aliases.get(pathname) || pathname.replace(/^\/+/, '');
  const file = path.join(root, rel);
  if (!file.startsWith(root) || rel.includes('..')) { res.writeHead(403); res.end(); return; }
  try {
    const body = await readFile(file);
    res.writeHead(200, { 'Content-Type': types.get(path.extname(file)) || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(body);
  } catch {
    res.writeHead(404); res.end('Not found');
  }
});
server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () => console.log('Lambda workbench: http://127.0.0.1:' + server.address().port));
