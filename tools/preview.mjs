import http from 'node:http';
import { readFile, stat } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

// 课堂页面静态服务器：默认仅监听 127.0.0.1:8080，可用 PORT 覆盖。
// 同时保留开发输入材料的便捷路由（/sample.json、/request.txt、/materials.json）。
const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.md': 'text/plain; charset=utf-8',
  '.txt': 'text/plain; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.jpg': 'image/jpeg',
  '.ico': 'image/x-icon',
};

const ALIASES = new Map([
  ['/', 'index.html'],
  ['/index.html', 'index.html'],
  ['/materials.html', 'materials.html'],
  ['/sample.json', 'fixtures/sample.json'],
  ['/request.txt', 'REQUEST.md'],
  ['/materials.json', 'materials.json'],
]);

function safeJoin(rootDir, urlPath) {
  const decoded = decodeURIComponent(urlPath.split('?')[0]);
  const rel = ALIASES.get(decoded) ?? decoded.replace(/^\/+/, '');
  const target = path.normalize(path.join(rootDir, rel));
  if (target !== rootDir && !target.startsWith(rootDir + path.sep)) return null;
  return target;
}

const server = http.createServer(async (req, res) => {
  try {
    const target = safeJoin(root, new URL(req.url, 'http://localhost').pathname);
    if (!target) {
      res.writeHead(403, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('Forbidden');
      return;
    }
    const info = await stat(target).catch(() => null);
    if (!info || !info.isFile()) {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('Not found');
      return;
    }
    const body = await readFile(target);
    const ext = path.extname(target).toLowerCase();
    res.writeHead(200, {
      'Content-Type': MIME[ext] || 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    res.end(body);
  } catch (err) {
    res.writeHead(500, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Server error: ' + err.message);
  }
});

const port = Number(process.env.PORT || 8080);
server.listen(port, '127.0.0.1', () => {
  console.log('双矩阵博弈教学页: http://127.0.0.1:' + server.address().port + '/');
  console.log('开发输入材料页: http://127.0.0.1:' + server.address().port + '/materials.html');
});
