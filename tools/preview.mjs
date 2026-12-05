import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const MIME = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.txt', 'text/plain; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
]);

// 兼容旧的开发输入路由
const aliases = new Map([
  ['/sample.json', 'fixtures/sample.json'],
  ['/request.txt', 'REQUEST.md'],
]);

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, 'http://localhost');
  const rel = aliases.get(url.pathname) || decodeURIComponent(url.pathname).slice(1);
  const target = path.normalize(rel || 'index.html');
  if (target.startsWith('..') || path.isAbsolute(target)) {
    res.writeHead(403); res.end('Forbidden'); return;
  }
  const file = path.join(root, target);
  if (!file.startsWith(root)) { res.writeHead(403); res.end('Forbidden'); return; }
  try {
    const body = await readFile(file);
    const type = MIME.get(path.extname(file)) || 'application/octet-stream';
    res.writeHead(200, { 'Content-Type': type, 'Cache-Control': 'no-store' });
    res.end(body);
  } catch {
    res.writeHead(404);
    res.end('Not found');
  }
});

server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () => {
  console.log('练习板应用: http://127.0.0.1:' + server.address().port + '/');
});
