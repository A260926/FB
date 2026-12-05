/**
 * 本地预览服务器（零依赖）。
 * 历史上它只用于查阅开发输入材料；目标应用实现后，本服务器按扩展名提供整个仓库，
 * 因此同一个命令既可以看输入材料（/fixtures/sample.json、/REQUEST.md），
 * 也可以运行斗拱装配讲解器（/index.html + src/ + data/）。
 *
 * 用法：node tools/preview.mjs   （默认仅监听 127.0.0.1:8080，可用 PORT 覆盖）
 * 也可使用 npm start（tools/serve-app.mjs，默认 8080）。
 */
import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const PORT = Number(process.env.PORT || 8080);
const HOST = process.env.HOST || '127.0.0.1';

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
  '.md': 'text/markdown; charset=utf-8',
  '.txt': 'text/plain; charset=utf-8',
};

const server = http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url, `http://${HOST}`);
    let pathname = decodeURIComponent(url.pathname);
    if (pathname === '/') pathname = '/index.html';
    const filePath = path.normalize(path.join(root, pathname));
    if (!filePath.startsWith(root + path.sep) && filePath !== root) {
      res.writeHead(403); res.end('Forbidden'); return;
    }
    const body = await readFile(filePath);
    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(200, { 'Content-Type': MIME[ext] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(body);
  } catch (err) {
    if (err.code === 'ENOENT') {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('404 Not Found');
    } else {
      res.writeHead(500); res.end('Cannot read input material: ' + err.message);
    }
  }
});

server.listen(PORT, HOST, () => {
  console.log('斗拱装配讲解器 + 输入材料预览：http://127.0.0.1:' + server.address().port);
  console.log('  应用首页：/index.html    合成数据：/data/dougong.json');
  console.log('  公开样例：/fixtures/sample.json    开发请求：/REQUEST.md');
});
