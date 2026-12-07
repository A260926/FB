// Minimal static server for the demo (no dependencies).
//
//   node tools/serve.mjs                 -> http://127.0.0.1:8080
//   PORT=9000 node tools/serve.mjs
//
// Serves index.html, app.js, styles.css, src/, artifacts/ and fixtures/.
// Directory traversal and unknown paths are rejected.

import http from 'node:http';
import { readFile, stat } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

const TYPES = new Map([
  ['.html', 'text/html; charset=utf-8'],
  ['.js', 'text/javascript; charset=utf-8'],
  ['.mjs', 'text/javascript; charset=utf-8'],
  ['.css', 'text/css; charset=utf-8'],
  ['.json', 'application/json; charset=utf-8'],
  ['.png', 'image/png'],
  ['.md', 'text/plain; charset=utf-8'],
  ['.csv', 'text/csv; charset=utf-8'],
]);

const ALLOWED_PREFIXES = ['src/', 'artifacts/', 'fixtures/'];
const ALLOWED_FILES = new Set(['index.html', 'app.js', 'styles.css', 'IMPLEMENTATION.md', 'materials.json']);

function resolveTarget(urlPath) {
  const clean = urlPath.split('?')[0];
  if (clean === '/' || clean === '/index.html') return path.join(root, 'index.html');
  const rel = clean.replace(/^\/+/, '');
  if (rel.includes('..')) return null;
  if (ALLOWED_FILES.has(rel)) return path.join(root, rel);
  if (ALLOWED_PREFIXES.some((p) => rel.startsWith(p))) return path.join(root, rel);
  return null;
}

const server = http.createServer(async (req, res) => {
  try {
    const target = resolveTarget(new URL(req.url, 'http://localhost').pathname);
    if (!target) { res.writeHead(404); res.end('Not found'); return; }
    const info = await stat(target);
    if (!info.isFile()) { res.writeHead(404); res.end('Not found'); return; }
    const body = await readFile(target);
    res.writeHead(200, {
      'Content-Type': TYPES.get(path.extname(target)) || 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    res.end(body);
  } catch {
    res.writeHead(404);
    res.end('Not found');
  }
});

const port = Number(process.env.PORT || 8080);
server.listen(port, '127.0.0.1', () => {
  console.log('浮雕砖墙演示: http://127.0.0.1:' + server.address().port);
});
