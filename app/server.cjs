'use strict';
const http = require('node:http');
const path = require('node:path');
const { createUploadService } = require('./upload-service.cjs');
function createApplication(options) {
  const uploads = createUploadService(options);
  const server = http.createServer((req, res) => {
    if (req.method === 'GET' && req.url === '/health') { res.end('ready\n'); return; }
    if (req.method === 'POST' && req.url === '/uploads') {
      uploads.handle(req, res).catch(error => { res.destroy(error); });
      return;
    }
    res.statusCode = 404; res.end();
  });
  return { server, uploads };
}
if (require.main === module) {
  const { server } = createApplication({ root: path.resolve('out/uploads') });
  server.listen(8080, '127.0.0.1', () => console.log('POST http://127.0.0.1:8080/uploads'));
}
module.exports = { createApplication };
