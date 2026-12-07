import http from 'node:http';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { resolve, extname, sep } from 'node:path';
import { renderDocument } from './render.mjs';

const root = resolve(fileURLToPath(new URL('../', import.meta.url)));
export function createAppServer() {
  const server = http.createServer(async (req, res) => {
    const url = new URL(req.url, 'http://localhost');
    try {
      if (url.pathname === '/api/render') {
        res.setHeader('Content-Type', 'application/json');
        res.end(JSON.stringify(renderDocument(url.searchParams.get('text') || '',url.searchParams.get('theme') || 'light')));
      } else {
        const path = resolve(root, '.' + (url.pathname === '/' ? '/index.html' : url.pathname));
        if (!path.startsWith(root + sep)) { res.writeHead(403).end(); return; }
        const content = await readFile(path);
        res.setHeader('Content-Type', ({'.mjs':'text/javascript','.js':'text/javascript','.html':'text/html','.json':'application/json'})[extname(path)] || 'text/plain');
        res.end(content);
      }
    } catch { res.writeHead(404).end('missing'); }
  });
  return {server};
}
if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const {server} = createAppServer();
  server.listen(8080, '127.0.0.1', () => console.log('http://127.0.0.1:8080'));
}
