import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

const STATIC_FILES = new Map([
  ['/', ['index.html', 'text/html; charset=utf-8']],
  ['/index.html', ['index.html', 'text/html; charset=utf-8']],
  ['/styles.css', ['styles.css', 'text/css; charset=utf-8']],
  ['/src/app.js', ['src/app.js', 'text/javascript; charset=utf-8']],
  ['/src/core.js', ['src/core.js', 'text/javascript; charset=utf-8']],
  ['/src/session.js', ['src/session.js', 'text/javascript; charset=utf-8']],
  ['/src/renderer.js', ['src/renderer.js', 'text/javascript; charset=utf-8']],
  ['/src/view.js', ['src/view.js', 'text/javascript; charset=utf-8']],
  ['/sample.json', ['fixtures/sample.json', 'application/json; charset=utf-8']],
  ['/request.txt', ['REQUEST.md', 'text/plain; charset=utf-8']],
]);

const server = http.createServer(async (req, res) => {
  const pathname = new URL(req.url, 'http://localhost').pathname;
  const target = STATIC_FILES.get(pathname);
  if (!target) {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Not found');
    return;
  }
  try {
    const body = await readFile(path.join(root, target[0]));
    res.writeHead(200, {
      'Content-Type': target[1],
      'Cache-Control': 'no-store',
    });
    res.end(body);
  } catch {
    res.writeHead(500, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Cannot read application file');
  }
});

server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () => {
  console.log('精馏教学页: http://127.0.0.1:' + server.address().port);
});
