import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const types = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.txt', 'text/plain; charset=utf-8'],
  ['.svg', 'image/svg+xml']
]);

// 静态资源处理器单独导出，便于在不绑定端口的环境下做路由测试。
export async function handler(req, res) {
  const url = new URL(req.url, 'http://localhost');
  let rel = decodeURIComponent(url.pathname);
  if (rel === '/') rel = '/index.html';
  // 防目录穿越：规范化后必须仍位于仓库根内
  const filePath = path.normalize(path.join(root, rel));
  if (!filePath.startsWith(root + path.sep) && filePath !== root) {
    res.writeHead(403); res.end(); return;
  }
  try {
    const body = await readFile(filePath);
    const mime = types.get(path.extname(filePath)) || 'application/octet-stream';
    res.writeHead(200, { 'Content-Type': mime, 'Cache-Control': 'no-store' });
    res.end(body);
  } catch {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('404 Not Found');
  }
}

// 仅在直接执行本文件时绑定端口；被测试导入时不监听。
const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  const server = http.createServer(handler);
  server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () =>
    console.log('离线眼图试验台：http://127.0.0.1:' + server.address().port));
}
