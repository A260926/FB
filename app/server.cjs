'use strict';
const http = require('node:http');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {createUploadHandler} = require('./upload.cjs');
const uploadDir = fs.mkdtempSync(path.join(os.tmpdir(), 'materials-'));
const handler = createUploadHandler({uploadDir});
http.createServer((req,res) => {
  if(req.method === 'POST' && req.url === '/upload') return handler(req,res);
  res.setHeader('content-type','text/html; charset=utf-8');
  res.end('<meta charset="utf-8"><h1>品牌素材上传</h1><form method="post" action="/upload" enctype="multipart/form-data"><input name="label" value="summer"><input type="file" name="asset" multiple><button>上传</button></form>');
}).listen(8080, '127.0.0.1', () => console.log('http://127.0.0.1:8080'));
