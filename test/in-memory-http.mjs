// In-memory HTTP transport for tests.
//
// Local port binding is not allowed in every environment (this sandbox
// returns EPERM). The helper still drives the real Node HTTP stack and the
// real server handler: a linked pair of Duplex streams carries actual HTTP
// bytes between an http.request client and the server's connection parser.

import { createServer, request as httpRequest } from 'node:http';
import { Duplex } from 'node:stream';

function makeLinkedPair() {
  class End extends Duplex {
    constructor() {
      super();
      this.other = null;
      this.pending = [];
      this.ended = false;
      this.pushedEnd = false;
    }
    _read() {
      this.flushPending();
    }
    flushPending() {
      while (this.pending.length > 0) {
        const chunk = this.pending.shift();
        if (!this.push(chunk)) return;
      }
      if (this.ended && !this.pushedEnd) {
        this.pushedEnd = true;
        this.push(null);
      }
    }
    _write(chunk, encoding, callback) {
      const other = this.other;
      if (other && !other.destroyed) {
        other.pending.push(Buffer.from(chunk));
        other.flushPending();
      }
      callback();
    }
    _final(callback) {
      this.ended = true;
      if (this.other) {
        this.other.ended = true;
        this.other.flushPending();
      }
      callback();
    }
    // net.Socket surface the HTTP machinery touches.
    setNoDelay() {
      return this;
    }
    setTimeout() {
      return this;
    }
    setKeepAlive() {
      return this;
    }
    ref() {
      return this;
    }
    unref() {
      return this;
    }
  }

  const client = new End();
  const serverSide = new End();
  client.other = serverSide;
  serverSide.other = client;
  return { client, serverSide };
}

/**
 * Send one real HTTP request to an app handle and resolve with the parsed
 * response. The app object is { handle(req, res) }.
 */
export function requestApp(app, options = {}) {
  const method = options.method ?? 'GET';
  const path = options.path ?? '/';
  const body = options.body;
  const headers = { connection: 'close', host: 'workbench.test', ...(options.headers ?? {}) };

  const { client, serverSide } = makeLinkedPair();
  const server = createServer((req, res) => {
    app.handle(req, res);
  });
  server.emit('connection', serverSide);

  return new Promise((resolve, reject) => {
    const req = httpRequest(
      {
        createConnection: () => client,
        method,
        path,
        headers,
      },
      (res) => {
        const chunks = [];
        res.on('data', (chunk) => chunks.push(chunk));
        res.on('end', () => {
          const text = Buffer.concat(chunks).toString('utf8');
          let json = null;
          try {
            json = JSON.parse(text);
          } catch {
            json = null;
          }
          server.close();
          resolve({ status: res.statusCode, headers: res.headers, text, json });
        });
      },
    );
    req.on('error', (err) => {
      server.close();
      reject(err);
    });
    req.setTimeout(2000, () => {
      req.destroy(new Error('in-memory HTTP request timed out'));
    });
    if (body !== undefined) {
      req.setHeader('content-type', 'application/json');
      req.end(JSON.stringify(body));
    } else {
      req.end();
    }
  });
}
