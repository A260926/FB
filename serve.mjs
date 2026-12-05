#!/usr/bin/env node
/* 零依赖静态服务器：node serve.mjs [port] （或 PORT=8080 node serve.mjs）
 * 用于本地预览完整应用（index.html 及其 js/css 资源）。
 * 默认仅监听 127.0.0.1；沙箱若禁止绑定端口，可直接用浏览器打开 index.html
 * （所有脚本均为普通 <script>，不依赖 ES module / fetch，file:// 亦可运行）。
 */
import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(fileURLToPath(import.meta.url));
const port = Number(process.env.PORT || process.argv[2] || 8080);
const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.md': 'text/markdown; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon'
};

const server = http.createServer(async (req, res) => {
  try {
    let urlPath = decodeURIComponent(new URL(req.url, 'http://localhost').pathname);
    if (urlPath === '/') urlPath = '/index.html';
    const filePath = path.normalize(path.join(root, urlPath));
    if (!filePath.startsWith(root)) { res.writeHead(403); res.end('Forbidden'); return; }
    const body = await readFile(filePath);
    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(200, { 'Content-Type': MIME[ext] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(body);
  } catch (err) {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('404 Not Found: ' + (err.message || ''));
  }
});

server.listen(port, '127.0.0.1', () => {
  console.log('立体构型练习器: http://127.0.0.1:' + port + '/');
  console.log('自检页:         http://127.0.0.1:' + port + '/selfcheck.html');
});
