// 本地静态预览：默认仅监听 127.0.0.1:8080，可用 PORT 环境变量改端口。
// 提供应用页面（index.html、src/、css/、examples/）以及开发输入材料（/sample.json、/request.txt）。
import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.md': 'text/plain; charset=utf-8',
  '.txt': 'text/plain; charset=utf-8',
};

// 显式别名 + 允许的前缀，防止目录穿越
const ALIASES = new Map([
  ['/', 'index.html'],
  ['/sample.json', 'fixtures/sample.json'],
  ['/request.txt', 'REQUEST.md'],
]);
const PREFIXES = ['/src/', '/css/', '/examples/'];

// 路径 → [仓库内相对路径, Content-Type]；不允许时返回 null。导出以便测试。
export function resolveRoute(pathname) {
  let rel = ALIASES.get(pathname);
  if (!rel && PREFIXES.some((p) => pathname.startsWith(p))) rel = pathname.slice(1);
  if (!rel || rel.includes('..')) return null;
  return [rel, MIME[path.extname(rel)] || 'application/octet-stream'];
}

export function createPreviewServer() {
  return http.createServer(async (req, res) => {
    const pathname = decodeURIComponent(new URL(req.url, 'http://localhost').pathname);
    const route = resolveRoute(pathname);
    if (!route) { res.writeHead(404); res.end(); return; }
    try {
      const body = await readFile(path.join(root, route[0]));
      res.writeHead(200, { 'Content-Type': route[1], 'Cache-Control': 'no-store' });
      res.end(body);
    } catch {
      res.writeHead(404); res.end('Not found');
    }
  });
}

// 仅当直接运行时监听（被 import 时不占用端口）
const isMain = process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href;
if (isMain) {
  const server = createPreviewServer();
  server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () =>
    console.log('预览：http://127.0.0.1:' + server.address().port + ' （应用主页；/sample.json 与 /request.txt 为开发输入）'));
}
