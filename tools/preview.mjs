import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const allowed = new Map([['/', ['index.html', 'text/html; charset=utf-8']], ['/sample.json', ['fixtures/sample.json', 'application/json; charset=utf-8']], ['/request.txt', ['REQUEST.md', 'text/plain; charset=utf-8']]]);
const server = http.createServer(async (req, res) => {
  const target = allowed.get(new URL(req.url, 'http://localhost').pathname);
  if (!target) { res.writeHead(404); res.end(); return; }
  try { const body = await readFile(path.join(root, target[0])); res.writeHead(200, {'Content-Type': target[1], 'Cache-Control': 'no-store'}); res.end(body); }
  catch { res.writeHead(500); res.end('Cannot read input material'); }
});
server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () => console.log('Input materials preview: http://127.0.0.1:' + server.address().port));
