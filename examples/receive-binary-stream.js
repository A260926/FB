'use strict';

const { pipeline } = require('stream/promises');
const { createWriteStream } = require('fs');
const WebSocket = require('../');

//
// Receive a binary message as a stream and write it to disk chunk by chunk,
// without waiting for the whole message and without buffering it in memory.
//
const url = process.argv[2] || 'ws://localhost:8080';

const ws = new WebSocket(url);

ws.on('error', (err) => {
  console.error(err);
  process.exitCode = 1;
});

ws.binaryType = 'stream';

ws.on('message', async (data, isBinary) => {
  if (!isBinary) {
    console.log('text message: %s', data);
    return;
  }

  try {
    await pipeline(data, createWriteStream('/tmp/message.bin'));
    console.log('binary message written to /tmp/message.bin');
  } catch (err) {
    console.error('The binary message could not be received:', err);
  }

  ws.close();
});
