import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const defaultRoot = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

export const routeTable = new Map([
  ['/', ['index.html', 'text/html; charset=utf-8']],
  ['/index.html', ['index.html', 'text/html; charset=utf-8']],
  ['/styles.css', ['styles.css', 'text/css; charset=utf-8']],
  ['/ui.js', ['ui.js', 'text/javascript; charset=utf-8']],
  ['/src/engine.js', ['src/engine.js', 'text/javascript; charset=utf-8']],
  ['/data/savi.json', ['data/savi.json', 'application/json; charset=utf-8']],
  ['/sample.json', ['fixtures/sample.json', 'application/json; charset=utf-8']],
  ['/request.txt', ['REQUEST.md', 'text/plain; charset=utf-8']],
  ['/materials.json', ['materials.json', 'application/json; charset=utf-8']],
]);

/** Resolve a request path to a local file; unknown paths stay unresolved. */
export function resolveAsset(pathname) {
  return routeTable.get(pathname) ?? null;
}

export function createServer(root = defaultRoot) {
  return http.createServer(async (req, res) => {
    let pathname;
    try {
      pathname = new URL(req.url, 'http://localhost').pathname;
    } catch {
      res.writeHead(400, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('Bad request');
      return;
    }
    const target = resolveAsset(pathname);
    if (!target) {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('Not found');
      return;
    }
    try {
      const body = await readFile(path.join(root, target[0]));
      res.writeHead(200, { 'Content-Type': target[1], 'Cache-Control': 'no-store' });
      res.end(body);
    } catch {
      res.writeHead(500, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('Cannot read file');
    }
  });
}

const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  const port = Number(process.env.PORT || 8080);
  createServer().listen(port, '127.0.0.1', function () {
    console.log('Savi morphology practice: http://127.0.0.1:' + this.address().port);
  });
}
