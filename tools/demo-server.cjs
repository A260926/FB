#!/usr/bin/env node
/**
 * Minimal static file server for the browser demo (no dependencies).
 *
 *   node tools/demo-server.cjs [port]
 *
 * Then open http://127.0.0.1:8000/demo/ . Opening demo/index.html directly
 * via file:// also works because the demo uses classic scripts only.
 */
const http = require('node:http');
const fs = require('node:fs');
const path = require('node:path');

const root = path.resolve(__dirname, '..');
const port = Number(process.argv[2] || process.env.PORT || 8000);

const MIME = {
    '.html': 'text/html; charset=utf-8',
    '.js': 'text/javascript; charset=utf-8',
    '.css': 'text/css; charset=utf-8',
    '.json': 'application/json; charset=utf-8',
    '.svg': 'image/svg+xml',
    '.png': 'image/png',
    '.jpg': 'image/jpeg',
    '.ico': 'image/x-icon'
};

const server = http.createServer(function (req, res) {
    let urlPath = decodeURIComponent(req.url.split('?')[0]);
    if (urlPath === '/') {
        urlPath = '/demo/index.html';
    }
    const filePath = path.normalize(path.join(root, urlPath));
    if (!filePath.startsWith(root)) {
        res.writeHead(403);
        res.end('Forbidden');
        return;
    }
    fs.readFile(filePath, function (err, data) {
        if (err) {
            res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
            res.end('404 Not Found: ' + urlPath);
            return;
        }
        res.writeHead(200, { 'Content-Type': MIME[path.extname(filePath)] || 'application/octet-stream' });
        res.end(data);
    });
});

server.listen(port, '127.0.0.1', function () {
    console.log('Hammer demo serving ' + root);
    console.log('  http://127.0.0.1:' + port + '/demo/');
    console.log('  (Ctrl+C to stop)');
});
