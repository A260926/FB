import http from 'node:http';
import path from 'node:path';
import { readFile } from 'node:fs/promises';
import { root } from './build.mjs';
export async function serve(buildDir) {
  const server = http.createServer(async (req, res) => {
    try {
      const pathname = new URL(req.url, 'http://localhost').pathname;
      const relative = pathname === '/' ? '/test/baseline.html' : pathname;
      const directory = relative.startsWith('/build/') ? buildDir : root;
      const name = relative.startsWith('/build/') ? relative.slice(7) : relative.slice(1);
      const file = path.resolve(directory, name);
      if (!file.startsWith(directory + path.sep)) { res.writeHead(403).end(); return; }
      const body = await readFile(file);
      res.setHeader('Content-Type', file.endsWith('.html') ? 'text/html; charset=utf-8' : 'text/javascript; charset=utf-8');
      res.end(body);
    } catch { res.writeHead(404).end(); }
  });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  return { server, url: `http://127.0.0.1:${server.address().port}` };
}
