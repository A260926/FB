'use strict';
const fs = require('node:fs');
const fsp = require('node:fs/promises');
const path = require('node:path');
async function makeRequestDir(root) {
  await fsp.mkdir(root, { recursive: true });
  return fsp.mkdtemp(path.join(root, 'request-'));
}
function createDiskSink(filename) { return fs.createWriteStream(filename, { flags: 'wx' }); }
function removeRequest(directory) { return fsp.rm(directory, { recursive: true, force: true }); }
module.exports = { makeRequestDir, createDiskSink, removeRequest };
