// 本地预览服务器：静态托管整个仓库（教学台应用 + 材料）。
// 默认仅监听 127.0.0.1:8080，可用 PORT 覆盖端口。
// 用法：node tools/preview.mjs   然后打开 http://127.0.0.1:8080/
import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const PORT = Number(process.env.PORT || 8080);

const MIME = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.md', 'text/markdown; charset=utf-8'],
  ['.txt', 'text/plain; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
  ['.png', 'image/png'],
  ['.ico', 'image/x-icon'],
]);

// 旧材料查阅页的友好别名（保持初始环境文档中的路由可用）。
const ALIAS = new Map([
  ['/request.txt', '/REQUEST.md'],
  ['/sample.json', '/fixtures/sample.json'],
]);

function safeResolve(urlPath) {
  let rel = decodeURIComponent(urlPath.split('?')[0]);
  if (ALIAS.has(rel)) rel = ALIAS.get(rel);
  if (rel === '/') rel = '/index.html';
  const target = path.normalize(path.join(root, rel));
  if (!target.startsWith(root + path.sep) && target !== root) return null;
  return target;
}

const server = http.createServer(async (req, res) => {
  if (req.method !== 'GET' && req.method !== 'HEAD') {
    res.writeHead(405); res.end('Method Not Allowed'); return;
  }
  const target = safeResolve(new URL(req.url, 'http://localhost').pathname);
  if (!target) { res.writeHead(403); res.end('Forbidden'); return; }
  try {
    const body = await readFile(target);
    const ext = path.extname(target).toLowerCase();
    res.writeHead(200, {
      'Content-Type': MIME.get(ext) ?? 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    res.end(req.method === 'HEAD' ? undefined : body);
  } catch (err) {
    if (err.code === 'ENOENT') {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('404 Not Found: ' + path.relative(root, target));
    } else {
      res.writeHead(500); res.end('Cannot read file: ' + err.message);
    }
  }
});

server.listen(PORT, '127.0.0.1', () => {
  console.log('自动微分教学台：http://127.0.0.1:' + server.address().port + '/');
  console.log('材料：/materials/examples.json  /fixtures/sample.json  /REQUEST.md');
});
