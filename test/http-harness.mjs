// Test-only transport: drive the real HTTP server handler through an
// in-memory duplex pair.  The request/response objects are genuine Node
// http objects, so the server's routing, body parsing, headers and status
// codes are all exercised.  A TCP listener is not required (and is blocked
// in some sandboxes).
//
// Usage:
//   const client = createHttpClient(createRequestHandler({ storePath }));
//   await client.request('POST', '/api/models', { network });

import http from 'node:http';
import { duplexPair } from 'node:stream';

export function createHttpClient(handler) {
  const server = http.createServer(handler);

  function request(method, urlPath, body, extraHeaders = {}) {
    return new Promise((resolve, reject) => {
      const [serverSide, clientSide] = duplexPair();
      server.emit('connection', serverSide);

      const payload =
        body === undefined ? '' : typeof body === 'string' ? body : JSON.stringify(body);
      const headers = { ...extraHeaders };
      if (payload) {
        headers['content-type'] = headers['content-type'] || 'application/json';
        headers['content-length'] = String(Buffer.byteLength(payload));
      }

      const req = http.request(
        {
          method,
          path: urlPath,
          headers,
          createConnection: () => clientSide,
        },
        (res) => {
          const chunks = [];
          res.on('data', (chunk) => chunks.push(chunk));
          res.on('end', () => {
            const raw = Buffer.concat(chunks).toString('utf8');
            let json = null;
            try {
              json = JSON.parse(raw);
            } catch {
              json = null;
            }
            resolve({
              status: res.statusCode,
              headers: res.headers,
              text: raw,
              json,
            });
          });
          res.on('error', reject);
        },
      );
      req.on('error', reject);
      req.end(payload);
    });
  }

  return {
    request,
    get: (urlPath) => request('GET', urlPath),
    post: (urlPath, body, headers) => request('POST', urlPath, body, headers),
    close: () =>
      new Promise((resolve) => {
        server.close(() => resolve());
      }),
  };
}
