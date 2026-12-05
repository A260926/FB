// 教学台静态预览服务器：默认 127.0.0.1:8080，可用 PORT 覆盖。
// 同时保留开发材料路由（/sample.json、/request.txt）与材料检查约定。
import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const PORT = Number(process.env.PORT || 8080);

const MIME = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.md', 'text/markdown; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
  ['.ico', 'image/x-icon'],
]);

// 旧材料页约定的显式映射
const LEGACY = new Map([
  ['/sample.json', 'fixtures/sample.json'],
  ['/request.txt', 'REQUEST.md'],
  ['/materials.json', 'materials.json'],
]);

function safeResolve(urlPath) {
  let rel = decodeURIComponent(new URL(urlPath, 'http://localhost').pathname);
  if (rel === '/') rel = '/index.html';
  const legacy = LEGACY.get(rel);
  if (legacy) return path.join(root, legacy);
  const filePath = path.normalize(path.join(root, rel));
  if (!filePath.startsWith(root + path.sep) && filePath !== root) return null;
  return filePath;
}

const server = http.createServer(async (req, res) => {
  try {
    const filePath = safeResolve(req.url || '/');
    if (!filePath) { res.writeHead(403); res.end('Forbidden'); return; }
    const body = await readFile(filePath);
    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(200, {
      'Content-Type': MIME.get(ext) || 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    res.end(body);
  } catch (err) {
    if (err.code === 'ENOENT') {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('404 Not Found: ' + req.url);
    } else {
      res.writeHead(500);
      res.end('Cannot read file: ' + err.message);
    }
  }
});

server.listen(PORT, '127.0.0.1', () => {
  console.log(`单纯形教学台: http://127.0.0.1:${server.address().port}`);
  console.log('静态根目录: ' + root);
});
