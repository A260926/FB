import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

// 任务最初的材料预览白名单路由（保持可用）
const allowed = new Map([['/', ['index.html', 'text/html; charset=utf-8']], ['/sample.json', ['fixtures/sample.json', 'application/json; charset=utf-8']], ['/request.txt', ['REQUEST.md', 'text/plain; charset=utf-8']]]);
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
    const pathname = new URL(req.url, 'http://localhost').pathname;
    // 1) 兼容旧的材料白名单映射
    const target = allowed.get(pathname);
    if (target) {
      const body = await readFile(path.join(root, target[0]));
      res.writeHead(200, { 'Content-Type': target[1], 'Cache-Control': 'no-store' });
      res.end(body);
      return;
    }
    // 2) 其余路径按仓库静态文件提供（应用的 js/css/selfcheck.html 等）
    let urlPath = decodeURIComponent(pathname);
    if (urlPath === '/') urlPath = '/index.html';
    const filePath = path.normalize(path.join(root, urlPath));
    if (!filePath.startsWith(root)) { res.writeHead(403); res.end('Forbidden'); return; }
    const body = await readFile(filePath);
    res.writeHead(200, { 'Content-Type': MIME[path.extname(filePath).toLowerCase()] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(body);
  } catch {
    res.writeHead(404); res.end('Cannot read file');
  }
});
server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () => console.log('StereoLab preview: http://127.0.0.1:' + server.address().port));
