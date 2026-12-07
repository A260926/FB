/**
 * 真实 HTTP 往返测试辅助。
 *
 * 本会话的沙箱禁止进程监听本地 TCP 端口（listen EPERM），但不影响 HTTP 协议本身。
 * 这里把 http.Server 接到一个内存 Duplex 管道，再用 node:http 客户端通过
 * createConnection 走真实的 HTTP 请求/响应解析，实现“真实 HTTP 往返”。
 */

import http from 'node:http';
import {Duplex} from 'node:stream';

function createSocketPair() {
  const left = new Duplex({
    read() {},
    write(chunk, encoding, callback) {
      right.push(Buffer.from(chunk));
      callback();
    },
    final(callback) {
      right.push(null);
      callback();
    },
  });
  const right = new Duplex({
    read() {},
    write(chunk, encoding, callback) {
      left.push(Buffer.from(chunk));
      callback();
    },
    final(callback) {
      left.push(null);
      callback();
    },
  });
  for (const socket of [left, right]) {
    socket.setTimeout = () => socket;
    socket.setNoDelay = () => socket;
    socket.setKeepAlive = () => socket;
    socket.ref = () => socket;
    socket.unref = () => socket;
    socket.destroySoon = () => socket.destroy();
    socket.remoteAddress = '127.0.0.1';
    socket.remotePort = 45454;
    socket.localAddress = '127.0.0.1';
    socket.localPort = 80;
  }
  return [left, right];
}

export function createHttpRoundTrip(server) {
  let clientSocket = null;

  const agent = new http.Agent({keepAlive: false});
  agent.createConnection = () => {
    const [client, serverSide] = createSocketPair();
    server.emit('connection', serverSide);
    serverSide.resume();
    clientSocket = client;
    return client;
  };

  function request(pathname, {method = 'GET', body} = {}) {
    return new Promise((resolve, reject) => {
      const payload = body === undefined ? null : JSON.stringify(body);
      const req = http.request(
        {
          host: '127.0.0.1',
          port: 80,
          path: pathname,
          method,
          agent,
          headers: payload
            ? {
                'content-type': 'application/json',
                'content-length': Buffer.byteLength(payload),
              }
            : {},
        },
        (res) => {
          let text = '';
          res.setEncoding('utf8');
          res.on('data', (chunk) => (text += chunk));
          res.on('end', () => {
            let json = null;
            try {
              json = JSON.parse(text);
            } catch {
              // 非 JSON 响应保留原文。
            }
            resolve({status: res.statusCode, headers: res.headers, text, json});
          });
        }
      );
      req.on('error', reject);
      if (payload) req.end(payload);
      else req.end();
    });
  }

  return {
    request,
    close() {
      try {
        clientSocket?.destroy();
      } catch {
        // 忽略关闭错误。
      }
      agent.destroy();
    },
  };
}
