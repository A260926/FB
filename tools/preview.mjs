import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

// 静态资源白名单：练习台是纯静态、无外部依赖的页面
const routes = new Map([
  ['/', ['index.html', 'text/html; charset=utf-8']],
  ['/index.html', ['index.html', 'text/html; charset=utf-8']],
  ['/css/styles.css', ['css/styles.css', 'text/css; charset=utf-8']],
  ['/js/model.js', ['js/model.js', 'text/javascript; charset=utf-8']],
  ['/js/app.js', ['js/app.js', 'text/javascript; charset=utf-8']],
  ['/test/model.test.js', ['test/model.test.js', 'text/javascript; charset=utf-8']],
  // 开发输入材料（脚手架原有路由）
  ['/sample.json', ['fixtures/sample.json', 'application/json; charset=utf-8']],
  ['/request.txt', ['REQUEST.md', 'text/plain; charset=utf-8']]
]);

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, 'http://localhost');
  const target = routes.get(url.pathname);
  if (!target) {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Not found: ' + url.pathname);
    return;
  }
  try {
    const body = await readFile(path.join(root, target[0]));
    res.writeHead(200, {
      'Content-Type': target[1],
      'Cache-Control': 'no-store',
      // 离线练习台不依赖任何外部来源
      'Content-Security-Policy': "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'none'"
    });
    res.end(body);
  } catch {
    res.writeHead(500);
    res.end('Cannot read ' + target[0]);
  }
});

const port = Number(process.env.PORT || 8080);
server.listen(port, '127.0.0.1', () => {
  console.log('离线布光练习台: http://127.0.0.1:' + server.address().port);
  console.log('输入材料:        http://127.0.0.1:' + server.address().port + '/sample.json');
});
