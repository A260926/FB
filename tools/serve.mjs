import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const types = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.md': 'text/plain; charset=utf-8',
  '.txt': 'text/plain; charset=utf-8',
};

const server = http.createServer(async (req, res) => {
  const urlPath = decodeURIComponent(new URL(req.url, 'http://localhost').pathname);
  const rel = urlPath === '/' ? 'app.html' : urlPath.replace(/^\//, '');
  // 只允许读取项目内文件，阻止路径穿越
  if (rel.includes('..')) { res.writeHead(400); res.end('bad path'); return; }
  const full = path.join(root, rel);
  if (!full.startsWith(root)) { res.writeHead(400); res.end('bad path'); return; }
  try {
    const body = await readFile(full);
    const ext = path.extname(full);
    res.writeHead(200, {
      'Content-Type': types[ext] || 'application/octet-stream',
      'Cache-Control': 'no-store',
    });
    res.end(body);
  } catch {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('not found');
  }
});

server.listen(Number(process.env.PORT || 8080), '127.0.0.1', () => {
  console.log('口腔动作教学板: http://127.0.0.1:' + server.address().port + '/');
});
