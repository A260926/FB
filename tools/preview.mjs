import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

// 零依赖静态服务器：既提供开发输入材料（/sample.json、/request.txt），
// 也提供目标应用（/ -> index.html，/src/*.js|css）。
const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const port = Number(process.env.PORT || 8080);
const host = process.env.HOST || '127.0.0.1';

const MIME = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.txt', 'text/plain; charset=utf-8'],
  ['.md', 'text/markdown; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
  ['.ico', 'image/x-icon'],
  ['.png', 'image/png'],
]);

// 旧材料查阅页的显式路由
const LEGACY_ROUTES = new Map([
  ['/sample.json', 'fixtures/sample.json'],
  ['/request.txt', 'REQUEST.md'],
  ['/materials.json', 'materials.json'],
]);

const server = http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url, `http://${host}`);
    let pathname = decodeURIComponent(url.pathname);
    if (pathname === '/') pathname = '/index.html';

    let rel = LEGACY_ROUTES.get(pathname);
    if (!rel) {
      // 防路径穿越：解析后必须仍在 root 内
      rel = path.normalize(pathname.replace(/^\/+/, ''));
      const abs = path.join(root, rel);
      if (!abs.startsWith(root + path.sep) && abs !== root) {
        res.writeHead(403); res.end('Forbidden'); return;
      }
      rel = path.relative(root, abs);
    }

    const body = await readFile(path.join(root, rel));
    const ext = path.extname(rel).toLowerCase();
    res.writeHead(200, {
      'Content-Type': MIME.get(ext) || 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    res.end(body);
  } catch {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Cannot read requested file');
  }
});

server.listen(port, host, () => {
  console.log(`晶体学特殊位置实验室：http://${host}:${server.address().port}/`);
  console.log(`材料检查：node tools/check-materials.mjs　测试：npm test`);
});
