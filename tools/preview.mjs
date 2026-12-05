import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

// 受限静态映射：只暴露应用运行所需的白名单文件，禁止任意路径穿越。
// 保留最初的材料查阅路由（/、/sample.json、/request.txt）。
const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.txt': 'text/plain; charset=utf-8',
};

// URL 前缀 → 文件系统目录（均位于仓库根内）
const PREFIXES = ['/web/', '/src/', '/tests/materials/'];
const FILE_MAP = new Map([
  ['/', 'web/index.html'],
  ['/index.html', 'web/index.html'],
  ['/sample.json', 'fixtures/sample.json'],
  ['/request.txt', 'REQUEST.md'],
]);

// 纯函数：把 URL 路径解析为仓库根内的相对文件路径；不合法返回 null。
export function resolveTarget(urlPath) {
  if (FILE_MAP.has(urlPath)) return FILE_MAP.get(urlPath);
  if (PREFIXES.some((p) => urlPath.startsWith(p))) {
    // 规范化并拒绝任何穿越片段
    const clean = path.posix.normalize(urlPath);
    if (clean.includes('..') || !PREFIXES.some((p) => clean.startsWith(p))) return null;
    return clean.slice(1); // 去掉前导 '/'
  }
  return null;
}

export function contentType(absPath) {
  return MIME[path.extname(absPath)] || 'application/octet-stream';
}

export const handler = async (req, res) => {
  const urlPath = new URL(req.url, 'http://localhost').pathname;
  const rel = resolveTarget(urlPath);
  if (!rel) {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('404 Not Found');
    return;
  }
  // 二次校验：解析后的绝对路径必须仍在仓库根内
  const abs = path.resolve(root, rel);
  if (abs !== root && !abs.startsWith(root + path.sep)) {
    res.writeHead(403);
    res.end();
    return;
  }
  try {
    const body = await readFile(abs);
    res.writeHead(200, { 'Content-Type': contentType(abs), 'Cache-Control': 'no-store' });
    res.end(body);
  } catch {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('404 Not Found');
  }
};

// 仅在直接运行本文件时监听端口；被测试 import 时不绑定套接字。
const isMain = process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href;
if (isMain) {
  const server = http.createServer(handler);
  const port = Number(process.env.PORT || 8080);
  server.listen(port, '127.0.0.1', () => {
    console.log(`温控调参台: http://127.0.0.1:${port}/  (材料: /request.txt /sample.json)`);
  });
}
