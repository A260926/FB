// 仓库静态预览服务器（同时保留开发输入材料的专用路由）。
// 用法：node tools/preview.mjs          （默认 127.0.0.1:8080，可用 PORT 覆盖）
//   应用首页：        http://127.0.0.1:8080/
//   浏览器独立测试：  http://127.0.0.1:8080/test/browser-tests.html
//   输入材料页：      http://127.0.0.1:8080/materials.html
import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const port = Number(process.env.PORT || 8080);

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.md': 'text/markdown; charset=utf-8',
  '.txt': 'text/plain; charset=utf-8',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
};

// 早期输入材料页使用的绝对路径别名
const ALIAS = {
  '/request.txt': 'REQUEST.md',
  '/sample.json': 'fixtures/sample.json',
};

const server = http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://127.0.0.1');
    let rel = decodeURIComponent(url.pathname);
    if (ALIAS[rel]) rel = ALIAS[rel];
    if (rel === '/') rel = '/index.html';
    const filePath = path.normalize(path.join(root, rel));
    if (!filePath.startsWith(root)) {
      res.writeHead(403); res.end('Forbidden'); return;
    }
    const body = await readFile(filePath);
    res.writeHead(200, {
      'Content-Type': MIME[path.extname(filePath)] || 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    res.end(body);
  } catch {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('404 Not Found');
  }
});

server.listen(port, '127.0.0.1', () => {
  console.log(`CutLab 教学工作台: http://127.0.0.1:${port}/`);
  console.log(`浏览器独立测试:     http://127.0.0.1:${port}/test/browser-tests.html`);
  console.log('输入材料查阅页:     http://127.0.0.1:' + port + '/materials.html');
});
