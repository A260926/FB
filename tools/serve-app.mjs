/*!
 * serve-app.mjs — 课堂演示用零依赖静态服务器（仅监听 127.0.0.1）
 * 用法：node tools/serve-app.mjs [port]   （默认 8123，也可用 PORT 环境变量）
 * 直接双击 index.html 也能运行（脚本均为经典脚本，无 ES module 跨域限制）；
 * 本服务器只是为了让教员台/受试页的跨标签同步在统一 http 源下更稳妥。
 */
import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const port = Number(process.env.PORT || process.argv[2] || 8123);

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon'
};

const server = http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://127.0.0.1');
    let rel = decodeURIComponent(url.pathname);
    if (rel === '/') rel = '/index.html';
    // 防路径穿越
    const filePath = path.normalize(path.join(root, rel));
    if (!filePath.startsWith(root)) { res.writeHead(403); res.end('Forbidden'); return; }
    const body = await readFile(filePath);
    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(200, { 'Content-Type': MIME[ext] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(body);
  } catch (e) {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('404 Not Found: ' + (req.url || ''));
  }
});

server.listen(port, '127.0.0.1', () => {
  console.log('自适应阶梯课堂演示已启动：');
  console.log('  入口     http://127.0.0.1:' + port + '/index.html');
  console.log('  教员台   http://127.0.0.1:' + port + '/instructor.html');
  console.log('  受试页   http://127.0.0.1:' + port + '/participant.html');
  console.log('按 Ctrl+C 停止。');
});
