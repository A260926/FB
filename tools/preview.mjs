import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const port = Number(process.env.PORT || 8080);

const TYPES = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.txt', 'text/plain; charset=utf-8'],
  ['.md', 'text/plain; charset=utf-8'],
  ['.svg', 'image/svg+xml'],
]);

// 纯函数：把 URL 路径解析为允许访问的静态资源；不可访问返回 null。供测试直接调用。
export function resolveAsset(pathname) {
  let p = decodeURIComponent(pathname);
  if (p === '/') p = '/index.html';
  if (p === '/request.txt') p = '/REQUEST.md';
  const ext = path.extname(p).toLowerCase();
  if (!TYPES.has(ext)) return null;
  const filePath = path.normalize(path.join(root, p));
  if (!filePath.startsWith(root + path.sep) && filePath !== root) return null;
  return { filePath, type: TYPES.get(ext) };
}

const server = http.createServer(async (req, res) => {
  const asset = resolveAsset(new URL(req.url, 'http://localhost').pathname);
  if (!asset) { res.writeHead(404); res.end('Not found'); return; }
  try {
    const body = await readFile(asset.filePath);
    res.writeHead(200, { 'Content-Type': asset.type, 'Cache-Control': 'no-store' });
    res.end(body);
  } catch {
    res.writeHead(404); res.end('Not found');
  }
});

// 仅在直接运行时监听端口，被测试导入时不绑定端口
const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  server.listen(port, '127.0.0.1', () => console.log(`连杆装配工作台: http://127.0.0.1:${port}`));
}
