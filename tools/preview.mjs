import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

const routes = {
  '/': ['index.html', 'text/html; charset=utf-8'],
  '/index.html': ['index.html', 'text/html; charset=utf-8'],
  '/src/sim.js': ['src/sim.js', 'text/javascript; charset=utf-8'],
  '/src/ui.js': ['src/ui.js', 'text/javascript; charset=utf-8'],
  '/sample.json': ['fixtures/sample.json', 'application/json; charset=utf-8'],
  '/request.txt': ['REQUEST.md', 'text/plain; charset=utf-8'],
  '/README.md': ['README.md', 'text/plain; charset=utf-8'],
};

const server = http.createServer(async (req, res) => {
  const pathname = new URL(req.url, 'http://localhost').pathname;
  const target = routes[pathname];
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
      'X-Content-Type-Options': 'nosniff',
    });
    res.end(body);
  } catch {
    res.writeHead(500, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Cannot read file');
  }
});

server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () => {
  console.log(`演练器页面：http://127.0.0.1:${server.address().port}`);
  console.log('教学模拟，不提供真实飞行导航建议。');
});

function shutdown() {
  server.close(() => process.exit(0));
}
process.on('SIGINT', shutdown);
process.on('SIGTERM', shutdown);
