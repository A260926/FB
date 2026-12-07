// Node 服务：保存规则、模拟时间线与模拟命令日志。
// 只用 node 内置模块，不连接任何真实设备；所有“设备命令”都写入模拟日志。
//
// 说明：当前运行沙箱禁止 bind TCP 端口与 Unix socket（EPERM）。
// createServer() 仍然返回标准 http.Server，正常环境 `node server.mjs` 即可监听；
// 测试通过 attachToTransport() 把同一个 server 挂到内存 socket 对上，
// 走的仍是 Node 完整的 HTTP/1.1 解析与序列化（真实 HTTP，而非函数直调）。

import http from 'node:http';
import { Duplex } from 'node:stream';
import { readFileSync, writeFileSync, existsSync, mkdirSync } from 'node:fs';
import { dirname, join, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { evaluateScene, acceptOverride } from './src/core.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const DATA_DIR = process.env.SIM_DATA_DIR || join(HERE, 'data');
const STATE_FILE = join(DATA_DIR, 'state.json');
const PORT = Number(process.env.PORT || 8080);

function defaultState() {
  const fixture = JSON.parse(
    readFileSync(new URL('./fixtures/scenes.json', import.meta.url)),
  );
  return {
    snapshot: fixture.snapshot,
    rulesVersion: fixture.rulesVersion,
    rules: fixture.rules,
    devices: fixture.devices,
    current: fixture.current,
    overrides: [],
    timeline: [],
    commandLog: [],
    // 评估身份 -> 已发命令，用于同 (revision, rulesVersion) 去重
    lastEval: null,
  };
}

function loadState() {
  if (existsSync(STATE_FILE)) {
    try {
      return JSON.parse(readFileSync(STATE_FILE, 'utf8'));
    } catch {
      // 状态文件损坏时回退到初始夹具，避免服务起不来
    }
  }
  return defaultState();
}

function saveState(state) {
  mkdirSync(DATA_DIR, { recursive: true });
  writeFileSync(STATE_FILE, JSON.stringify(state, null, 2));
}

let state = loadState();

function snapshotNow(base, overrides = {}) {
  return {
    ...base,
    ...overrides,
    values: { ...base.values, ...(overrides.values ?? {}) },
  };
}

function buildEvaluationInput() {
  return {
    snapshot: state.snapshot,
    rulesVersion: state.rulesVersion,
    rules: state.rules,
    devices: state.devices,
    overrides: state.overrides,
    current: state.current,
  };
}

// 一次评估。身份为 (revision, rulesVersion)：
// - 非强制且身份相同 => 重复提交，不重发命令；
// - 结构性事件（规则/接管/场景/tick）强制重算，但只把“相对 current 真正变化”的命令写入日志，
//   目标值与当前模拟状态相同的命令是空操作，不记录，从根本上避免重复命令。
function runEvaluation({ reason, force = false }) {
  const input = buildEvaluationInput();
  const result = evaluateScene(input);
  const identity = {
    revision: input.snapshot.revision,
    rulesVersion: input.rulesVersion,
    at: input.snapshot.at,
  };
  const identityKey = JSON.stringify({
    revision: identity.revision,
    rulesVersion: identity.rulesVersion,
  });
  const sameIdentity = state.lastEval?.identityKey === identityKey;
  const sameCommands =
    sameIdentity &&
    JSON.stringify(state.lastEval.commands) === JSON.stringify(result.commands);
  const duplicate = sameIdentity && (!force || sameCommands);

  const entry = {
    id: state.timeline.length + 1,
    at: input.snapshot.at,
    reason,
    identity,
    duplicate,
    result,
  };
  state.timeline.push(entry);

  let emitted = [];
  if (!duplicate) {
    emitted = result.commands.filter((command) => {
      const currentValue = state.current[command.device]?.[command.property];
      return JSON.stringify(currentValue) !== JSON.stringify(command.value);
    });
    for (const command of emitted) {
      state.commandLog.push({
        seq: state.commandLog.length + 1,
        at: input.snapshot.at,
        revision: identity.revision,
        rulesVersion: identity.rulesVersion,
        reason,
        ...command,
      });
    }
    // 把本轮全部命令叠到 current（值相同的叠加是无害空操作）
    for (const command of result.commands) {
      if (!state.current[command.device]) state.current[command.device] = {};
      state.current[command.device][command.property] = command.value;
    }
    state.lastEval = { identityKey, commands: result.commands };
  }

  saveState(state);
  return { entry, emitted, duplicate };
}

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'content-length': Buffer.byteLength(body),
  });
  res.end(body);
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    let raw = '';
    req.on('data', (chunk) => {
      raw += chunk;
      if (raw.length > 1_000_000) reject(new Error('body too large'));
    });
    req.on('end', () => {
      if (!raw) return resolve({});
      try {
        resolve(JSON.parse(raw));
      } catch (error) {
        reject(error);
      }
    });
    req.on('error', reject);
  });
}

export function createApp() {
  const server = http.createServer(async (req, res) => {
    const url = new URL(req.url, 'http://sim.local');
    const route = `${req.method} ${url.pathname}`;
    try {
      // ---- 只读 ----
      if (route === 'GET /api/state') {
        return sendJson(res, 200, {
          snapshot: state.snapshot,
          rulesVersion: state.rulesVersion,
          rules: state.rules,
          devices: state.devices,
          current: state.current,
          overrides: state.overrides,
          lastEval: state.lastEval,
        });
      }
      if (route === 'GET /api/rules') return sendJson(res, 200, { rules: state.rules, rulesVersion: state.rulesVersion });
      if (route === 'GET /api/timeline') return sendJson(res, 200, { timeline: state.timeline });
      if (route === 'GET /api/log') return sendJson(res, 200, { commands: state.commandLog });
      if (route === 'POST /api/evaluate') {
        const body = await readBody(req);
        const { entry, emitted, duplicate } = runEvaluation({ reason: body.reason || 'manual-eval' });
        return sendJson(res, 200, {
          ...entry.result,
          identity: entry.identity,
          duplicate,
          emitted,
          timelineId: entry.id,
        });
      }

      // ---- 传感器 / 场景 ----
      if (route === 'POST /api/snapshot') {
        const body = await readBody(req);
        state.snapshot = {
          revision: Number(body.revision ?? state.snapshot.revision + 1),
          at: Number(body.at ?? state.snapshot.at),
          values: { ...state.snapshot.values, ...(body.values ?? {}) },
        };
        const { entry } = runEvaluation({ reason: 'snapshot-update' });
        return sendJson(res, 200, { snapshot: state.snapshot, evaluation: entry.result, identity: entry.identity });
      }
      if (route === 'POST /api/scene') {
        const body = await readBody(req);
        const fixture = JSON.parse(
          readFileSync(new URL('./fixtures/scenes.json', import.meta.url)),
        );
        const scenes = body.scenes || { default: fixture };
        const scene = scenes[body.scene];
        if (!scene) return sendJson(res, 404, { error: 'unknown-scene', scene: body.scene });
        state.snapshot = snapshotNow(scene.snapshot, body.values ?? {});
        if (scene.rules) {
          state.rules = scene.rules;
          // 规则内容可能变化：即使传感 revision 不变也必须产生新规则版本并重新计算
          state.rulesVersion = Number(scene.rulesVersion ?? state.rulesVersion + 1);
        }
        if (scene.devices) state.devices = scene.devices;
        if (scene.current) state.current = scene.current;
        const { entry } = runEvaluation({ reason: `scene:${body.scene}`, force: true });
        return sendJson(res, 200, { snapshot: state.snapshot, evaluation: entry.result, identity: entry.identity });
      }
      if (route === 'POST /api/tick') {
        const body = await readBody(req);
        state.snapshot = {
          ...state.snapshot,
          at: Number(body.at ?? state.snapshot.at + 1),
          values: { ...state.snapshot.values, ...(body.values ?? {}) },
          ...(body.revision !== undefined ? { revision: Number(body.revision) } : {}),
        };
        const { entry, duplicate } = runEvaluation({ reason: 'tick', force: true });
        return sendJson(res, 200, { snapshot: state.snapshot, evaluation: entry.result, identity: entry.identity, duplicate });
      }

      // ---- 规则管理（声明式，无 JS 执行）----
      if (route === 'PUT /api/rules') {
        const body = await readBody(req);
        if (!Array.isArray(body.rules)) return sendJson(res, 400, { error: 'rules-must-be-array' });
        state.rules = body.rules;
        state.rulesVersion = Number(body.rulesVersion ?? state.rulesVersion + 1);
        const { entry } = runEvaluation({ reason: 'rules-update', force: true });
        return sendJson(res, 200, { rules: state.rules, rulesVersion: state.rulesVersion, evaluation: entry.result, identity: entry.identity });
      }

      // ---- 手动接管 ----
      if (route === 'POST /api/override') {
        const body = await readBody(req);
        const decision = acceptOverride({
          devices: state.devices,
          current: state.current,
          overrides: state.overrides,
          request: body,
        });
        if (!decision.accepted) return sendJson(res, decision.status, decision);
        state.overrides = decision.overrides;
        const { entry } = runEvaluation({ reason: 'override', force: true });
        return sendJson(res, 200, {
          accepted: true,
          override: decision.override,
          overrides: state.overrides,
          evaluation: entry.result,
          identity: entry.identity,
        });
      }
      if (route === 'DELETE /api/override') {
        const body = await readBody(req);
        const before = state.overrides.length;
        state.overrides = state.overrides.filter(
          (item) => !(item.device === body.device && item.property === body.property),
        );
        const removed = before !== state.overrides.length;
        const { entry } = runEvaluation({ reason: 'override-release', force: true });
        return sendJson(res, 200, { removed, overrides: state.overrides, evaluation: entry.result, identity: entry.identity });
      }

      // ---- 模拟设备直控（手动点设备，也走互锁受理）----
      if (route === 'POST /api/manual') {
        const body = await readBody(req);
        const decision = acceptOverride({
          devices: state.devices,
          current: state.current,
          overrides: state.overrides,
          request: {
            device: body.device,
            property: body.property,
            value: body.value,
            expiresAt: body.expiresAt ?? state.snapshot.at + 10,
          },
        });
        if (!decision.accepted) return sendJson(res, decision.status, decision);
        state.overrides = decision.overrides;
        const { entry } = runEvaluation({ reason: 'manual-takeover', force: true });
        return sendJson(res, 200, { accepted: true, evaluation: entry.result, identity: entry.identity });
      }

      if (route === 'POST /api/reset') {
        state = defaultState();
        saveState(state);
        return sendJson(res, 200, { ok: true, state });
      }

      if (route === 'GET /health') return sendJson(res, 200, { ok: true });

      // ---- 静态页面（仅 public/ 目录，防路径穿越）----
      if (req.method === 'GET') {
        const publicDir = join(HERE, 'public');
        const requested = url.pathname === '/' ? '/index.html' : url.pathname;
        const filePath = join(publicDir, requested);
        if (filePath.startsWith(publicDir + sep) && existsSync(filePath) && !filePath.endsWith('/')) {
          const ext = filePath.split('.').pop();
          const types = {
            html: 'text/html; charset=utf-8',
            js: 'text/javascript; charset=utf-8',
            css: 'text/css; charset=utf-8',
            json: 'application/json; charset=utf-8',
          };
          res.writeHead(200, { 'content-type': types[ext] || 'application/octet-stream' });
          return res.end(readFileSync(filePath));
        }
      }
      return sendJson(res, 404, { error: 'not-found', route });
    } catch (error) {
      return sendJson(res, 500, { error: 'internal-error', message: error.message });
    }
  });
  return server;
}

// 内存 socket 对：把真实 http.Server 与真实 http 客户端连起来，无需 bind 端口
export function attachToTransport(server) {
  function socketPair() {
    const clientSide = new Duplex({ read() {} });
    const serverSide = new Duplex({ read() {} });
    clientSide._write = (chunk, enc, cb) => {
      serverSide.push(chunk);
      cb();
    };
    serverSide._write = (chunk, enc, cb) => {
      clientSide.push(chunk);
      cb();
    };
    clientSide.once('end', () => serverSide.push(null));
    serverSide.once('end', () => clientSide.push(null));
    return [clientSide, serverSide];
  }
  return {
    request(options, body) {
      const [clientSide, serverSide] = socketPair();
      server.emit('connection', serverSide);
      return new Promise((resolve, reject) => {
        const req = http.request(
          {
            createConnection: () => clientSide,
            method: options.method || 'GET',
            path: options.path,
            headers: {
              'content-type': 'application/json',
              ...(options.headers ?? {}),
            },
          },
          (res) => {
            let raw = '';
            res.on('data', (chunk) => (raw += chunk));
            res.on('end', () => {
              let json = null;
              try {
                json = raw ? JSON.parse(raw) : null;
              } catch {
                json = raw;
              }
              resolve({ status: res.statusCode, headers: res.headers, body: json });
            });
          },
        );
        req.on('error', reject);
        if (body !== undefined) req.end(JSON.stringify(body));
        else req.end();
      });
    },
  };
}

// 直接运行时走标准端口监听（沙箱外的正常环境可用）
const invokedDirectly = process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1];
if (invokedDirectly) {
  const server = createApp();
  server.listen(PORT, () => {
    console.log(`smart-home simulator listening on http://127.0.0.1:${PORT}`);
  });
  server.on('error', (error) => {
    console.error('server error:', error.message);
    process.exit(1);
  });
}
