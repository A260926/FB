import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const PORT = Number(process.env.PORT || 8080);
const HOST = process.env.HOST || '127.0.0.1';

const MIME = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.md', 'text/plain; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
  ['.png', 'image/png'],
  ['.ico', 'image/x-icon']
]);

// 公开材料快捷路由（保留任务环境最初的查阅入口）
const LEGACY_ROUTES = new Map([
  ['/sample.json', 'fixtures/sample.json'],
  ['/request.txt', 'REQUEST.md'],
  ['/materials.json', 'materials.json']
]);

async function serveFile(res, relPath, status = 200) {
  const filePath = path.join(root, relPath);
  // 防路径穿越：解析后必须仍在仓库根目录内
  if (!filePath.startsWith(root + path.sep) && filePath !== root) {
    res.writeHead(403); res.end('Forbidden'); return;
  }
  try {
    const body = await readFile(filePath);
    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(status, {
      'Content-Type': MIME.get(ext) || 'application/octet-stream',
      'Cache-Control': 'no-store'
    });
    res.end(body);
  } catch {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Not found: ' + relPath);
  }
}

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, `http://${HOST}:${PORT}`);
  let pathname = decodeURIComponent(url.pathname);

  if (pathname === '/') pathname = '/index.html';
  if (LEGACY_ROUTES.has(pathname)) {
    await serveFile(res, LEGACY_ROUTES.get(pathname));
    return;
  }
  // 只允许仓库内的静态资源路径
  const rel = pathname.replace(/^\/+/, '');
  if (rel.includes('..')) { res.writeHead(403); res.end('Forbidden'); return; }
  await serveFile(res, rel);
});

server.listen(PORT, HOST, () => {
  console.log(`训练台已启动: http://${HOST}:${server.address().port}/`);
  console.log(`浏览器自测页: http://${HOST}:${server.address().port}/tests/browser-tests.html`);
  console.log('公开材料: /fixtures/sample.json · /REQUEST.md · /materials.json');
});
