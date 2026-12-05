// 本地预览服务器：仅监听 127.0.0.1，提供演示器静态资源。
// 用法：node tools/preview.mjs（PORT 环境变量可改端口，默认 8080）。
import http from 'node:http';
import { readFile, stat } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const MIME = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.txt', 'text/plain; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
  ['.png', 'image/png'],
]);

const server = http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://localhost');
    let rel = decodeURIComponent(url.pathname);
    if (rel === '/') rel = '/index.html';
    // 防目录穿越：规范化后必须仍位于 root 内。
    const filePath = path.normalize(path.join(root, rel));
    if (!filePath.startsWith(root + path.sep) && filePath !== root) {
      res.writeHead(403); res.end('Forbidden'); return;
    }
    const info = await stat(filePath);
    if (!info.isFile()) { res.writeHead(404); res.end('Not found'); return; }
    const body = await readFile(filePath);
    res.writeHead(200, {
      'Content-Type': MIME.get(path.extname(filePath)) ?? 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    res.end(body);
  } catch (err) {
    if (err.code === 'ENOENT') { res.writeHead(404); res.end('Not found'); return; }
    res.writeHead(500); res.end('Server error');
  }
});

server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () => {
  console.log('裸眼立体屏演示器: http://127.0.0.1:' + server.address().port);
  console.log('  演示器 /  校准材料 /  WebGL 自检: /index.html /calibration.html /selfcheck.html');
});
