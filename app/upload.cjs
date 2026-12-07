'use strict';
const {Form} = require('../index.js');
// HTTP response projection is shared by the interactive page and replay client.
// Options (uploadDir, maxFilesSize, fileAdmission, ...) are forwarded verbatim
// to multiparty.Form; without fileAdmission uploads keep the original behavior.
exports.createUploadHandler = function createUploadHandler(options = {}) {
  return function upload(req, res) {
    const form = new Form({...options});
    const skipped = [];
    form.on('fileSkipped', (name, info) => skipped.push({name, originalFilename: info.originalFilename}));
    form.parse(req, (error, fields, files) => {
      if (error) {
        res.writeHead(error.status || 400, {'content-type':'application/json'});
        res.end(JSON.stringify({error:error.message, code:error.code || null}));
        return;
      }
      res.writeHead(200, {'content-type':'application/json'});
      res.end(JSON.stringify({fields, files, skipped}));
    });
  };
};
