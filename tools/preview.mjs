import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

const MIME = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.txt', 'text/plain; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
]);

// 仅放行白名单目录，避免把仓库任意文件暴露出去
const ALLOWED_PREFIXES = ['/', '/src/', '/test/', '/fixtures/', '/tools/'];

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, 'http://localhost');
  let pathname = decodeURIComponent(url.pathname);
  if (pathname === '/') pathname = '/index.html';
  if (pathname === '/request.txt') pathname = '/REQUEST.md';

  if (!ALLOWED_PREFIXES.some((p) => pathname === p || pathname.startsWith(p))) {
    res.writeHead(403); res.end('Forbidden'); return;
  }
  const ext = path.extname(pathname);
  if (!MIME.has(ext)) { res.writeHead(404); res.end(); return; }

  const filePath = path.normalize(path.join(root, pathname));
  if (!filePath.startsWith(root)) { res.writeHead(403); res.end('Forbidden'); return; }

  try {
    const body = await readFile(filePath);
    res.writeHead(200, { 'Content-Type': MIME.get(ext), 'Cache-Control': 'no-store' });
    res.end(body);
  } catch {
    res.writeHead(404);
    res.end('Not found');
  }
});

server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () => {
  console.log('Poincaré tiling app: http://127.0.0.1:' + server.address().port);
});
