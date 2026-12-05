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
  ['.md', 'text/plain; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
  ['.txt', 'text/plain; charset=utf-8'],
  ['.ico', 'image/x-icon']
]);

// 兼容最初材料预览脚手架的别名路由。
const ALIASES = new Map([
  ['/sample.json', 'fixtures/sample.json'],
  ['/request.txt', 'REQUEST.md']
]);

function safeResolve(urlPath) {
  const rel = decodeURIComponent(urlPath.split('?')[0]);
  const normalized = path.normalize(rel.replace(/^\/+/, ''));
  if (normalized.startsWith('..') || path.isAbsolute(normalized)) return null;
  return path.join(root, normalized);
}

const server = http.createServer(async (req, res) => {
  const urlPath = new URL(req.url, 'http://localhost').pathname;
  let filePath;
  if (urlPath === '/') {
    filePath = path.join(root, 'index.html');
  } else if (ALIASES.has(urlPath)) {
    filePath = path.join(root, ALIASES.get(urlPath));
  } else {
    filePath = safeResolve(urlPath);
  }
  if (!filePath) {
    res.writeHead(400);
    res.end('Bad path');
    return;
  }
  try {
    const body = await readFile(filePath);
    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(200, {
      'Content-Type': MIME.get(ext) ?? 'application/octet-stream',
      'Cache-Control': 'no-store'
    });
    res.end(body);
  } catch {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Not found: ' + urlPath);
  }
});

const port = Number(process.env.PORT || 8080);
server.listen(port, '127.0.0.1', () => {
  console.log('格律扫描练习页: http://127.0.0.1:' + server.address().port);
  console.log('材料检查: node tools/check-materials.mjs  | 测试: npm test');
});
