'use strict';

const { once } = require('node:events');
const { duplexPair } = require('node:stream');

//
// The regression tests for the `'stream'` binary type. They use the production
// `Receiver`, `Sender`, `PerMessageDeflate` and `WebSocket` implementations
// exported by the package, not a reimplementation of them.
//

/**
 * Reads a stream to its end.
 *
 * @param {stream.Readable} stream The stream to read
 * @return {Promise<Buffer>} The concatenated chunks
 */
async function readAll(stream) {
  const chunks = [];

  for await (const chunk of stream) chunks.push(chunk);

  return Buffer.concat(chunks);
}

module.exports = async ({ WebSocket, Receiver, Sender, PerMessageDeflate, run }) => {
  /**
   * Builds a frame for the tests.
   *
   * @param {Buffer|Array} data The payload
   * @param {Object} [options] Frame options
   * @return {Buffer} The frame
   */
  function buildFrame(data, options = {}) {
    return Buffer.concat(
      Sender.frame(Buffer.from(data), {
        fin: options.fin === undefined ? true : options.fin,
        generateMask: (buffer) => buffer.set([1, 2, 3, 4]),
        mask: options.mask === undefined ? true : options.mask,
        opcode: options.opcode === undefined ? 0x02 : options.opcode,
        readOnly: true,
        rsv1: options.rsv1 === true
      })
    );
  }

  const payload = Buffer.from(
    Array.from({ length: 3 * 1024 * 1024 }, (_, i) => i % 251)
  );

  await run('incremental', async (assert) => {
    //
    // A whole message in a single very large masked frame: the stream must
    // exist before the frame payload is complete and must have already
    // delivered the received prefix.
    //
    const receiver = new Receiver({ binaryType: 'stream', isServer: true });
    const received = [];

    receiver.on('message', (stream, isBinary) => {
      received.push({ stream, isBinary });
    });

    const frame = buildFrame(payload);
    const half = Math.floor(frame.length / 2);

    receiver.write(frame.subarray(0, half));

    await new Promise((resolve) => setImmediate(resolve));

    assert.equal(received.length, 1);
    assert.equal(received[0].isBinary, true);
    assert.ok(received[0].stream instanceof require('node:stream').Readable);

    let early = 0;
    const chunks = [];

    received[0].stream.on('data', (chunk) => {
      early += chunk.length;
      chunks.push(chunk);
    });

    await new Promise((resolve) => setImmediate(resolve));

    assert.ok(early > 0, 'prefix of an unfinished frame was not delivered');
    assert.ok(early < payload.length);

    receiver.write(frame.subarray(half));

    await new Promise((resolve) => received[0].stream.on('end', resolve));

    const result = Buffer.concat(chunks);

    assert.equal(result.length, payload.length);
    assert.deepEqual(result, payload);
    assert.equal(received.length, 1);
    receiver.end();

    //
    // The payload of a fragmented message split at awkward boundaries, with
    // the mask key itself split across input chunks. The mask phase must not
    // restart with each input chunk.
    //
    const second = new Receiver({ binaryType: 'stream', isServer: true });
    const streams = [];

    second.on('message', (stream) => streams.push(stream));

    const fragments = Buffer.concat([
      buildFrame(payload.subarray(0, 100000), { fin: false }),
      buildFrame(payload.subarray(100000, 200000), {
        fin: false,
        opcode: 0x00
      }),
      buildFrame(payload.subarray(200000), { opcode: 0x00 })
    ]);

    for (let i = 0; i < fragments.length; i += 5) {
      second.write(fragments.subarray(i, i + 5));
    }

    assert.equal(streams.length, 1);

    const fragmented = await readAll(streams[0]);

    assert.deepEqual(fragmented, payload);

    //
    // Since the first frame starts before the second input chunk is parsed,
    // only one stream must have been delivered for the whole message.
    //
    assert.equal(streams.length, 1);
    second.end();

    //
    // A second message gets a new stream that ends again on FIN.
    //
    const third = new Receiver({ binaryType: 'stream', isServer: true });
    const messages = [];

    third.on('message', (stream) => messages.push(stream));
    third.write(buildFrame(Buffer.from('first')));
    third.write(buildFrame(Buffer.from('second')));

    assert.equal(messages.length, 2);
    assert.deepEqual(await readAll(messages[0]), Buffer.from('first'));
    assert.deepEqual(await readAll(messages[1]), Buffer.from('second'));
    third.end();
  });

  await run('backpressure', async (assert) => {
    const receiver = new Receiver({ binaryType: 'stream', isServer: true });
    const frame = buildFrame(payload);

    const stream = await new Promise((resolve) => {
      receiver.on('message', resolve);
      receiver.write(frame.subarray(0, 8192));
    });

    //
    // Feed the rest of the frame in small chunks without consuming the
    // stream. The receiver must stop after the readable side is full, so the
    // write callbacks of the following chunks are not invoked. This is what
    // lets the socket apply backpressure.
    //
    let callbacks = 0;
    let pending = 0;

    for (let offset = 8192; offset < frame.length; offset += 8192) {
      pending++;
      receiver.write(frame.subarray(offset, offset + 8192), () => {
        callbacks++;
      });
    }

    await new Promise((resolve) => setTimeout(resolve, 20));

    assert.equal(pending > 0, true);
    assert.equal(callbacks < pending, true);
    assert.equal(receiver._streamBlocked, true);
    assert.ok(stream.readableLength > 0);

    let total = 0;

    for await (const chunk of stream) total += chunk.length;

    assert.equal(total, payload.length);
    assert.equal(callbacks, pending);
    assert.equal(receiver._streamBlocked, false);

    //
    // A slow consumer that destroys the stream before reaching its end aborts
    // the connection instead of skipping the rest of the message.
    //
    const aborted = new Receiver({ binaryType: 'stream', isServer: true });
    const abortedStream = await new Promise((resolve) => {
      aborted.on('message', resolve);
      aborted.write(buildFrame(payload));
    });

    let firstChunk = null;

    abortedStream.on('data', (chunk) => {
      if (firstChunk === null) firstChunk = chunk;
      abortedStream.destroy();
    });

    await new Promise((resolve) => setTimeout(resolve, 20));

    assert.ok(firstChunk !== null);
    assert.equal(aborted._aborted, true);
    aborted.end();
  });

  await run('compression', async (assert) => {
    const compressor = new PerMessageDeflate({}, false, 8 * 1024 * 1024);
    const inflater = new PerMessageDeflate({}, true, 8 * 1024 * 1024);

    compressor.params = {};
    inflater.params = {};

    const compressed = await new Promise((resolve, reject) => {
      compressor.compress(payload, true, (err, data) => {
        if (err) reject(err);
        else resolve(data);
      });
    });

    assert.ok(compressed.length < payload.length);

    const receiver = new Receiver({
      binaryType: 'stream',
      extensions: { [PerMessageDeflate.extensionName]: inflater },
      isServer: true
    });

    const stream = await new Promise((resolve) => {
      receiver.on('message', resolve);

      //
      // The compressed frame is incomplete and the entire decompressed
      // message cannot be produced yet, but its prefix can.
      //
      const frame = buildFrame(compressed, { rsv1: true });
      receiver.write(frame.subarray(0, frame.length - 8));
    });

    await new Promise((resolve) => setTimeout(resolve, 20));

    assert.equal(stream.readableLength > 0, true);

    let total = 0;
    const chunks = [];

    stream.on('data', (chunk) => {
      total += chunk.length;
      chunks.push(chunk);
    });

    const frame = buildFrame(compressed, { rsv1: true });

    receiver.write(frame.subarray(frame.length - 8));

    await new Promise((resolve) => stream.on('end', resolve));

    assert.equal(total, payload.length);
    assert.deepEqual(Buffer.concat(chunks), payload);
    receiver.end();

    //
    // Per-message `maxPayload` applies to the decompressed message as a whole,
    // even when the output is streamed. The stream errors and the rest of the
    // message is not counted against the next one.
    //
    const maxPayload = compressed.length + 1024;

    assert.ok(maxPayload < payload.length);

    const limited = new Receiver({
      binaryType: 'stream',
      extensions: {
        [PerMessageDeflate.extensionName]: new PerMessageDeflate({}, true, 1024)
      },
      isServer: true,
      maxPayload
    });

    limited._extensions[PerMessageDeflate.extensionName].params = {};

    const state = await new Promise((resolve) => {
      limited.on('message', (stream) => {
        stream.on('error', () => resolve('stream'));
        stream.on('data', () => {});
      });

      limited.on('error', () => resolve('receiver'));
      limited.write(buildFrame(compressed, { rsv1: true }), () => {
        setImmediate(() => resolve('no-error'));
      });
    });

    assert.equal(state, 'stream');

    //
    // A compressed message split across continuation frames is one stream
    // that ends after the frame with the FIN bit, and the inflater context
    // carries over to the following message when takeover is allowed.
    //
    const takeover = new Receiver({
      binaryType: 'stream',
      extensions: { [PerMessageDeflate.extensionName]: inflater },
      isServer: true
    });

    takeover._extensions[PerMessageDeflate.extensionName].params = {};

    const split = Buffer.concat([
      buildFrame(compressed.subarray(0, 128), { fin: false, rsv1: true }),
      buildFrame(compressed.subarray(128), { opcode: 0x00 })
    ]);

    const fragmented = await new Promise((resolve) => {
      const message = new Promise((done) => takeover.once('message', done));

      takeover.write(split);
      resolve(message);
    });

    assert.deepEqual(await readAll(fragmented), payload);

    const nextCompressed = await new Promise((resolve, reject) => {
      compressor.compress(Buffer.from('after takeover'), true, (err, data) => {
        if (err) reject(err);
        else resolve(data);
      });
    });

    const afterTakeover = await new Promise((resolve) => {
      const message = new Promise((done) => takeover.once('message', done));

      takeover.write(buildFrame(nextCompressed, { rsv1: true }));
      resolve(message);
    });

    assert.deepEqual(
      await readAll(afterTakeover),
      Buffer.from('after takeover')
    );

    takeover.end();
    limited.end();
    compressor.cleanup();
    inflater.cleanup();
  });

  await run('lifecycle', async (assert) => {
    //
    // A connection closing before FIN: the delivered stream must error instead
    // of hanging, and must not receive any following data.
    //
    const receiver = new Receiver({ binaryType: 'stream', isServer: true });
    const stream = await new Promise((resolve) => {
      receiver.on('message', resolve);

      const frame = buildFrame(payload.subarray(0, 100), { fin: false });
      receiver.write(frame);
    });

    const errored = new Promise((resolve) => stream.on('error', resolve));

    stream.on('data', () => {});
    receiver.end();

    const err = await errored;

    assert.ok(err instanceof Error);
    assert.equal(err.code, 'WS_ERR_CONNECTION_CLOSED');

    //
    // Corrupted compressed data: the stream received so far errors as well.
    //
    const inflater = new PerMessageDeflate({}, true, 1024);
    inflater.params = {};

    const badFrame = buildFrame(Buffer.from([0xff, 0xff, 0xff, 0xff]), {
      rsv1: true
    });
    const corrupt = new Receiver({
      binaryType: 'stream',
      extensions: { [PerMessageDeflate.extensionName]: inflater },
      isServer: true
    });

    let corruptStream = null;
    let receiverError = null;

    corrupt.on('error', (err) => {
      receiverError = err;
    });

    const streamErrored = new Promise((resolve) => {
      corrupt.on('message', (message) => {
        corruptStream = message;
        message.on('data', () => {});
        message.on('error', resolve);
      });
    });

    corrupt.write(badFrame);

    const corruptErr = await streamErrored;

    assert.ok(corruptErr instanceof Error);
    assert.ok(corruptStream !== null);
    assert.ok(corruptStream.destroyed);
    assert.ok(receiverError instanceof Error);

    corrupt.end();
    inflater.cleanup();

    //
    // Reading a stream to its natural end does not close the connection and
    // the next message is still delivered in a new stream.
    //
    const [a, b] = duplexPair();
    const server = new WebSocket(null, undefined, { autoPong: true });
    const client = new WebSocket(null, undefined, { autoPong: true });

    client._isServer = false;
    client.binaryType = 'stream';
    client.on('error', () => {});
    server.on('error', () => {});

    const options = {
      allowSynchronousEvents: true,
      maxPayload: 8 * 1024 * 1024
    };

    server.setSocket(a, Buffer.alloc(0), options);
    client.setSocket(b, Buffer.alloc(0), options);

    const firstMessage = once(client, 'message');

    server.send(payload);

    const [messageStream, isBinary] = await firstMessage;

    assert.equal(isBinary, true);

    const received = await readAll(messageStream);

    assert.deepEqual(received, payload);
    assert.notEqual(client.readyState, client.CLOSED);

    const secondMessage = once(client, 'message');

    server.send(Buffer.from([7, 8, 9]));

    const [next, nextIsBinary] = await secondMessage;

    assert.equal(nextIsBinary, true);
    assert.deepEqual(await readAll(next), Buffer.from([7, 8, 9]));
    assert.equal(client.readyState, client.OPEN);

    server.terminate();
    client.terminate();
  });

  await run('compatibility', async (assert) => {
    //
    // Text and control frames are unaffected by the stream binary type.
    //
    const receiver = new Receiver({ binaryType: 'stream', isServer: true });
    const events = [];

    receiver.on('message', (data, isBinary) => {
      events.push({ data, isBinary });
    });
    receiver.on('ping', (data) => events.push({ ping: data }));

    receiver.write(buildFrame(Buffer.from('hello'), { opcode: 0x01 }));
    receiver.write(buildFrame(Buffer.from('hb'), { opcode: 0x09 }));

    await new Promise((resolve) => setImmediate(resolve));

    assert.equal(events.length, 2);
    assert.equal(events[0].isBinary, false);
    assert.equal(events[0].data.toString(), 'hello');
    assert.equal(events[1].ping.toString(), 'hb');
    receiver.end();

    //
    // Other binary types keep delivering plain buffers.
    //
    for (const binaryType of ['nodebuffer', 'fragments']) {
      const other = new Receiver({ binaryType, isServer: true });

      const data = await new Promise((resolve) => {
        other.on('message', resolve);
        other.write(buildFrame(Buffer.from([1, 2, 3])));
      });

      if (binaryType === 'nodebuffer') {
        assert.ok(Buffer.isBuffer(data));
        assert.deepEqual(data, Buffer.from([1, 2, 3]));
      } else {
        assert.ok(Array.isArray(data));
        assert.deepEqual(Buffer.concat(data), Buffer.from([1, 2, 3]));
      }

      other.end();
    }

    //
    // The default binary type is still nodebuffer, and the stream type is
    // accepted by the public setter.
    //
    const websocket = new WebSocket(null, undefined, {});

    assert.equal(websocket.binaryType, 'nodebuffer');

    websocket.binaryType = 'stream';
    assert.equal(websocket.binaryType, 'stream');

    websocket.binaryType = 'unknown';
    assert.equal(websocket.binaryType, 'stream');
  });
};
