// 本地静态预览：仅监听 127.0.0.1，服务项目根目录（教学应用为纯前端，无任何外部连接）。
// 用法：node tools/preview.mjs（可用 PORT 改端口，默认 8080）。
import http from 'node:http';
import { readFile, stat } from 'node:fs/promises';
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
  ['.svg', 'image/svg+xml'],
  ['.png', 'image/png'],
  ['.ico', 'image/x-icon'],
  ['.txt', 'text/plain; charset=utf-8'],
]);

const server = http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://localhost');
    let rel = decodeURIComponent(url.pathname);
    if (rel === '/') rel = '/index.html';
    // 路径收敛到项目根，禁止目录穿越
    const filePath = path.normalize(path.join(root, rel));
    if (!filePath.startsWith(root + path.sep) && filePath !== root) {
      res.writeHead(403); res.end('Forbidden'); return;
    }
    const info = await stat(filePath);
    if (info.isDirectory()) { res.writeHead(404); res.end(); return; }
    const body = await readFile(filePath);
    res.writeHead(200, {
      'Content-Type': MIME.get(path.extname(filePath)) || 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    res.end(body);
  } catch {
    res.writeHead(404);
    res.end('Not found');
  }
});

server.listen(PORT, '127.0.0.1', () => {
  console.log(`Smith 图教学应用预览: http://127.0.0.1:${PORT}/`);
});
