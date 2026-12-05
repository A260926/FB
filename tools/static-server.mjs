/**
 * 静态文件服务器（仅监听 127.0.0.1）。
 * 供 tools/serve.mjs 与 tools/preview.mjs 共用。
 */

import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';

const MIME = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.md', 'text/plain; charset=utf-8'],
  ['.svg', 'image/svg+xml; charset=utf-8'],
  ['.png', 'image/png'],
  ['.ico', 'image/x-icon'],
]);

function resolveRequestPath(root, requestUrl) {
  const url = new URL(requestUrl, 'http://localhost');
  let pathname;
  try {
    pathname = decodeURIComponent(url.pathname);
  } catch {
    return null;
  }
  if (pathname === '/') pathname = '/index.html';
  if (pathname === '/request.txt') pathname = '/REQUEST.md';
  if (pathname === '/tests/') pathname = '/tests/README.md';
  const resolved = path.join(root, pathname);
  if (path.relative(root, resolved).startsWith('..')) return null;
  return resolved;
}

export function createStaticServer(root) {
  return http.createServer(async (request, response) => {
    if (request.method !== 'GET' && request.method !== 'HEAD') {
      response.writeHead(405, { Allow: 'GET, HEAD' });
      response.end('Method Not Allowed');
      return;
    }

    const target = resolveRequestPath(root, request.url || '/');
    if (!target) {
      response.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      response.end('Not Found');
      return;
    }

    let body;
    try {
      body = await readFile(target);
    } catch {
      response.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      response.end('Not Found');
      return;
    }

    const type = MIME.get(path.extname(target).toLowerCase()) || 'application/octet-stream';
    response.writeHead(200, {
      'Content-Type': type,
      'Cache-Control': 'no-store',
      'X-Content-Type-Options': 'nosniff',
    });
    if (request.method === 'HEAD') response.end();
    else response.end(body);
  });
}

export function startServer(root, port = Number(process.env.PORT || 8080), label = '偏振光路演示') {
  const server = createStaticServer(root);
  server.on('error', (error) => {
    if (error.code === 'EPERM') {
      console.error(`无法监听 127.0.0.1:${server.address()?.port ?? port}：${error.message}`);
      console.error('本沙箱禁止本地端口绑定；在普通终端运行同一命令即可预览。');
    } else {
      console.error(error.message);
    }
    process.exitCode = 1;
  });
  server.listen(port, '127.0.0.1', () => {
    console.log(`${label}: http://127.0.0.1:${server.address().port}/`);
    console.log('按 Ctrl+C 停止。');
  });
  return server;
}
