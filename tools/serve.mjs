import http from 'node:http';
import { readFile, stat } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const port = Number(process.env.PORT || 8080);

const types = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
  '.md': 'text/plain; charset=utf-8',
};

function safeJoin(base, urlPath) {
  const cleaned = urlPath.split('?')[0].split('#')[0];
  const requested = cleaned === '/' ? '/index.html' : cleaned;
  const full = path.join(base, path.normalize(requested).replace(/^\/+/, ''));
  if (!full.startsWith(base)) return null;
  return full;
}

const server = http.createServer(async (req, res) => {
  const target = safeJoin(root, req.url ?? '/');
  if (!target) {
    res.writeHead(403);
    res.end('forbidden');
    return;
  }
  try {
    const info = await stat(target);
    if (info.isDirectory()) throw new Error('directory');
    const body = await readFile(target);
    const type = types[path.extname(target)] || 'application/octet-stream';
    res.writeHead(200, { 'Content-Type': type, 'Cache-Control': 'no-store' });
    res.end(body);
  } catch {
    // allow /request.txt and /sample.json aliases used by the preview material
    const aliases = { '/request.txt': 'REQUEST.md', '/sample.json': 'fixtures/sample.json' };
    const alias = aliases[new URL(req.url, 'http://localhost').pathname];
    if (alias) {
      try {
        const body = await readFile(path.join(root, alias));
        res.writeHead(200, { 'Content-Type': types[path.extname(alias)] || 'text/plain; charset=utf-8', 'Cache-Control': 'no-store' });
        res.end(body);
        return;
      } catch { /* fall through */ }
    }
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('not found');
  }
});

server.listen(port, '127.0.0.1', () => {
  console.log(`逻辑门冒险实验台: http://127.0.0.1:${server.address().port}`);
});
