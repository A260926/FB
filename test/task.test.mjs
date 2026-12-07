// 统一设置中心测试：核心引擎行为 + 通过服务端同一条 HTTP 路由管线的端到端用例。
// 沙箱禁止绑定本地端口，因此 HTTP 用例直接调用 server.mjs 导出的 handleRequest
// （真实监听服务内部调用的也是同一个函数，路由、状态码、JSON 编解码完全一致）。

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { EventEmitter } from 'node:events';
import {
  resolveSettings,
  createSettingsRuntime,
  applySettings,
  restartSettings,
} from '../src/core.mjs';
import { handleRequest, createAppServer } from '../server.mjs';

const fixture = JSON.parse(readFileSync(new URL('../fixtures/settings.json', import.meta.url), 'utf8'));
const clone = (v) => structuredClone(v);

function input(overrides = {}) {
  const { layers: layerOverrides, ...rest } = overrides;
  return {
    ...clone(fixture),
    ...rest,
    layers: { ...clone(fixture.layers), ...(layerOverrides || {}) },
  };
}

// ---- HTTP 管线辅助 ----
async function call(method, url, body) {
  const req = { method, url };
  const bodyText = body === undefined ? '' : JSON.stringify(body);
  return handleRequest(req, bodyText);
}

// ============ resolveSettings：基础解析与来源层 ============

test('resolveSettings 按 default<machine<user<window 顺序解析并给出来源层', () => {
  const r = resolveSettings(fixture);
  assert.deepEqual(r.errors, []);
  assert.equal(r.values.mode, 'remote');
  assert.equal(r.provenance.mode, 'default');
  assert.equal(r.values.workers, 6);
  assert.equal(r.provenance.workers, 'user');
  assert.equal(r.values.endpoint, 'http://127.0.0.1:9020');
  assert.equal(r.provenance.endpoint, 'window');
});

test('resolveSettings 不修改传入对象', () => {
  const raw = clone(fixture);
  resolveSettings(raw);
  assert.deepEqual(raw, fixture);
});

// ============ 错误分类 ============

test('层不合法：schema.layers 之外的层写入被拒绝', () => {
  const bad = input({ layers: { machine: { mode: 'local' } } });
  const r = resolveSettings(bad);
  assert.equal(r.errors.length, 1);
  assert.equal(r.errors[0].code, 'LAYER_NOT_ALLOWED');
  assert.equal(r.errors[0].layer, 'machine');
  assert.equal(r.errors[0].key, 'mode');
});

test('类型不匹配与值域错误分别报不同 code', () => {
  const typeBad = input({ layers: { user: { workers: 'six' } } });
  const t = resolveSettings(typeBad);
  assert.equal(t.errors[0].code, 'TYPE_MISMATCH');
  assert.equal(t.errors[0].expectedType, 'number');

  const tooBig = input({ layers: { user: { workers: 9 } } });
  assert.equal(resolveSettings(tooBig).errors[0].code, 'VALUE_DOMAIN');

  const tooSmall = input({ layers: { machine: { workers: 0 } } });
  assert.equal(resolveSettings(tooSmall).errors[0].code, 'VALUE_DOMAIN');

  const enumBad = input({ layers: { user: { mode: 'cluster' } } });
  assert.equal(resolveSettings(enumBad).errors[0].code, 'VALUE_DOMAIN');
});

test('null 仅在 schema 允许时才是实际值，否则报类型错误', () => {
  const nullBad = input({ layers: { user: { mode: null } } });
  const r1 = resolveSettings(nullBad);
  assert.equal(r1.errors[0].code, 'TYPE_MISMATCH');

  const nullable = input({
    schema: { ...fixture.schema, workers: { ...fixture.schema.workers, nullable: true } },
    layers: { ...fixture.layers, user: { workers: null } },
  });
  const r2 = resolveSettings(nullable);
  assert.deepEqual(r2.errors, []);
  assert.equal(r2.values.workers, null);
  assert.equal(r2.provenance.workers, 'user');
});

test('跨键约束失败返回 CONSTRAINT_FAILED 而非笼统保存失败', () => {
  const bad = input({ layers: { user: { workers: 7 } } });
  const r = resolveSettings(bad);
  assert.equal(r.errors.length, 1);
  assert.equal(r.errors[0].code, 'CONSTRAINT_FAILED');
  assert.equal(r.errors[0].constraint, 'remote-workers');
  assert.equal(r.errors[0].actual, 7);
});

test('一次批量修改的多个错误会全部列出', () => {
  const init = createSettingsRuntime(fixture);
  const r = applySettings(init.state, {
    layer: 'user',
    changes: { mode: 42, workers: 99 },
  });
  assert.ok(r.errors.length >= 2);
  assert.deepEqual(new Set(r.errors.map((e) => e.code)), new Set(['TYPE_MISMATCH', 'VALUE_DOMAIN']));
});

// ============ when：模式不适用时保留层值、移出有效值，切回可恢复 ============

test('when 不满足时键从有效值排除但层值保留，切回模式后恢复', () => {
  const local = input({ layers: { user: { mode: 'local', workers: 5 } } });
  const r = resolveSettings(local);
  assert.deepEqual(r.errors, []);
  assert.equal(r.values.mode, 'local');
  assert.equal(Object.prototype.hasOwnProperty.call(r.values, 'endpoint'), false);
  assert.equal(r.provenance.endpoint, undefined);
  assert.equal(r.applicability.endpoint.applicable, false);
  assert.equal(r.applicability.endpoint.reason.actual, 'local');
  // 层值仍在
  assert.equal(local.layers.window.endpoint, 'http://127.0.0.1:9020');

  const back = resolveSettings(input({ layers: { user: { mode: 'remote', workers: 5 } } }));
  assert.equal(back.values.endpoint, 'http://127.0.0.1:9020');
  assert.equal(back.provenance.endpoint, 'window');
});

// ============ 运行时初始化 ============

test('createSettingsRuntime：generation=0 且 active 与 pendingRestart 均为完整初始配置', () => {
  const { state, errors } = createSettingsRuntime(fixture);
  assert.deepEqual(errors, []);
  assert.equal(state.generation, 0);
  assert.deepEqual(state.active, state.pendingRestart);
  assert.deepEqual(state.active, resolveSettings(fixture).values);
  assert.deepEqual(Object.keys(state.layers), ['default', 'machine', 'user', 'window']);
  assert.deepEqual(state.history, []);
});

test('createSettingsRuntime 对非法输入返回 state=null 与分类错误', () => {
  const r = createSettingsRuntime(input({ layers: { machine: { mode: 'local' } } }));
  assert.equal(r.state, null);
  assert.equal(r.errors[0].code, 'LAYER_NOT_ALLOWED');
});

// ============ apply：固定反例、原子性、双组合校验 ============

test('固定反例：remote/6 下同时改 local+workers7，live 组合失败导致整次 apply 失败且状态原样', () => {
  const { state } = createSettingsRuntime(fixture);
  const snapshot = clone(state);
  const r = applySettings(state, { layer: 'user', changes: { mode: 'local', workers: 7 } });
  assert.ok(r.errors.length > 0);
  assert.equal(r.errors[0].code, 'CONSTRAINT_FAILED');
  assert.equal(r.errors[0].snapshot, 'active'); // 当前 live 组合违反 remote-workers
  assert.deepEqual(r.state, snapshot);
  assert.deepEqual(state, snapshot); // 传入对象未被修改
});

test('合法 apply：active 只替换 live 键，restart 键保留原值，pending 为完整未来配置', () => {
  const { state } = createSettingsRuntime(fixture);
  const r = applySettings(state, { layer: 'user', changes: { mode: 'local', workers: 5 } });
  assert.deepEqual(r.errors, []);
  assert.equal(r.state.active.mode, 'remote');
  assert.equal(r.state.active.workers, 5);
  assert.equal(r.state.active.endpoint, 'http://127.0.0.1:9020');
  assert.equal(r.state.pendingRestart.mode, 'local');
  assert.equal(r.state.pendingRestart.workers, 5);
  assert.equal(Object.prototype.hasOwnProperty.call(r.state.pendingRestart, 'endpoint'), false);
  assert.equal(r.state.activeProvenance.workers, 'user');
  // 原 state 不动
  assert.equal(state.active.workers, 6);
  assert.equal(state.generation, 0);
});

test('只改 restart 键时 active 完全不变，pendingRestart 单独更新', () => {
  const { state } = createSettingsRuntime(fixture);
  const before = clone(state.active);
  const r = applySettings(state, { layer: 'user', changes: { mode: 'local' } });
  assert.deepEqual(r.errors, []);
  assert.deepEqual(r.state.active, before);
  assert.equal(r.state.pendingRestart.mode, 'local');
});

test('未来 restart 组合失败但 live 组合通过时，整次 apply 同样失败', () => {
  // 先进入 local 运行代次：约束在 local 下不触发
  let s = createSettingsRuntime(fixture).state;
  s = applySettings(s, { layer: 'user', changes: { mode: 'local', workers: 5 } }).state;
  s = restartSettings(s).state;
  assert.equal(s.active.mode, 'local');
  const snapshot = clone(s);
  // live 组合保持 local/8（约束不触发），未来 remote/8 违反 remote-workers
  const r = applySettings(s, { layer: 'user', changes: { mode: 'remote', workers: 8 } });
  assert.equal(r.errors[0].code, 'CONSTRAINT_FAILED');
  assert.equal(r.errors[0].snapshot, 'pendingRestart');
  assert.deepEqual(r.state, snapshot);
});

test('live 改动同时反映在 active 与 pendingRestart，unset 高层后来源层下沉', () => {
  const { state } = createSettingsRuntime(fixture);
  // machine 优先级低于 user，单独写 machine 不会改变有效值（user 的 6 仍获胜）
  const staged = applySettings(state, { layer: 'machine', changes: { workers: 3 } });
  assert.deepEqual(staged.errors, []);
  assert.equal(staged.state.active.workers, 6);
  // unset user 覆盖后露出 machine 的 3，active 与 pendingRestart 同步变化
  const r = applySettings(staged.state, { layer: 'user', changes: { workers: { unset: true } } });
  assert.deepEqual(r.errors, []);
  assert.equal(r.state.active.workers, 3);
  assert.equal(r.state.pendingRestart.workers, 3);
  assert.equal(r.state.activeProvenance.workers, 'machine');
});

// ============ unset ============

test('unset 删除本层覆盖并露出下一层，而不是写入 null', () => {
  const { state } = createSettingsRuntime(fixture);
  const r = applySettings(state, { layer: 'user', changes: { workers: { unset: true } } });
  assert.deepEqual(r.errors, []);
  assert.equal(r.state.active.workers, 4);
  assert.equal(r.state.activeProvenance.workers, 'machine');
  assert.equal(Object.prototype.hasOwnProperty.call(r.state.layers.user, 'workers'), false);
  assert.equal(Object.prototype.hasOwnProperty.call(r.state.layers.user, 'mode'), false);
});

test('unset 一个本层不存在的键是合法空操作', () => {
  const { state } = createSettingsRuntime(fixture);
  const r = applySettings(state, { layer: 'machine', changes: { mode: { unset: true } } });
  assert.equal(r.errors[0].code, 'LAYER_NOT_ALLOWED'); // mode 不允许 machine 层，先被层规则拦截
  const ok = applySettings(state, { layer: 'user', changes: { endpoint: { unset: true } } });
  assert.deepEqual(ok.errors, []);
  assert.equal(ok.state.active.endpoint, 'http://127.0.0.1:9020');
});

test('重启前再次编辑/unset restart 键，pending 按新分层重算，不把旧 pending 当最高优先层', () => {
  let s = createSettingsRuntime(fixture).state;
  s = applySettings(s, { layer: 'user', changes: { mode: 'local', workers: 5 } }).state;
  assert.equal(s.pendingRestart.mode, 'local');
  // 重启前 unset user.mode：未来值应回到 default 的 remote
  const unset = applySettings(s, { layer: 'user', changes: { mode: { unset: true } } });
  assert.deepEqual(unset.errors, []);
  assert.equal(unset.state.pendingRestart.mode, 'remote');
  assert.equal(unset.state.active.mode, 'remote'); // restart 键，active 始终未变
  const after = restartSettings(unset.state);
  assert.equal(after.state.active.mode, 'remote');
  assert.equal(after.state.generation, 1);
});

// ============ restart ============

test('restart：整体切换 active、pending 与 active 对齐、generation+1、旧代次入 history', () => {
  let s = createSettingsRuntime(fixture).state;
  s = applySettings(s, { layer: 'user', changes: { mode: 'local', workers: 5 } }).state;
  const oldActive = clone(s.active);
  const r = restartSettings(s);
  assert.deepEqual(r.errors, []);
  assert.equal(r.state.generation, 1);
  assert.equal(r.state.active.mode, 'local');
  assert.equal(r.state.active.workers, 5);
  assert.deepEqual(r.state.pendingRestart, r.state.active);
  assert.equal(r.state.history.length, 1);
  assert.equal(r.state.history[0].generation, 0);
  assert.deepEqual(r.state.history[0].active, oldActive);
  assert.equal(s.generation, 0); // 入参不被修改
});

test('连续两次重启：generation 递增到 2 且两代历史均可回看', () => {
  let s = createSettingsRuntime(fixture).state;
  s = applySettings(s, { layer: 'user', changes: { mode: 'local', workers: 5 } }).state;
  const r1 = restartSettings(s);
  assert.equal(r1.state.generation, 1);
  const r2 = restartSettings(r1.state);
  assert.equal(r2.state.generation, 2);
  assert.deepEqual(r2.state.pendingRestart, r2.state.active);
  assert.equal(r2.state.history.length, 2);
  assert.deepEqual(r2.state.history.map((h) => h.generation), [0, 1]);
  assert.equal(r2.state.history[0].active.mode, 'remote');
  assert.equal(r2.state.history[1].active.mode, 'local');
});

test('非法层名与非法请求体被拒绝', () => {
  const { state } = createSettingsRuntime(fixture);
  const r1 = applySettings(state, { layer: 'tenant', changes: { workers: 1 } });
  assert.equal(r1.errors[0].code, 'LAYER_NOT_ALLOWED');
  assert.deepEqual(r1.state, state);
  const r2 = applySettings(state, { layer: 'user', changes: null });
  assert.equal(r2.errors[0].code, 'INVALID_REQUEST');
});

// ============ HTTP 端到端（handleRequest 与真实监听服务共用同一管线） ============

test('HTTP: createAppServer 返回可用服务器，GET / 走静态资源', async () => {
  const server = createAppServer();
  assert.equal(typeof server.listen, 'function');
  const r = await call('GET', '/');
  assert.equal(r.static, true);
  assert.equal(r.path, '/');
});

test('HTTP: 初始状态与逐键四层追溯', async () => {
  const r = await call('GET', '/api/state?window=h-state');
  assert.equal(r.status, 200);
  assert.equal(r.payload.ok, true);
  assert.equal(r.payload.data.generation, 0);
  assert.equal(r.payload.data.active.workers, 6);
  const t = r.payload.data.trace.workers;
  assert.equal(t.activeLayer, 'user');
  assert.equal(t.stack.default.present, true);
  assert.equal(t.stack.default.value, 2);
  assert.equal(t.stack.machine.value, 4);
  assert.equal(t.stack.window.present, false);
  assert.deepEqual(t.allowedLayers, ['default', 'machine', 'user']);
});

test('HTTP: 应用失败返回 422 与分类错误，服务端状态不落盘', async () => {
  const fail = await call('POST', '/api/apply?window=h-fail', {
    window: 'h-fail', layer: 'user', changes: { mode: 'local', workers: 7 },
  });
  assert.equal(fail.status, 422);
  assert.equal(fail.payload.ok, false);
  assert.equal(fail.payload.errors[0].code, 'CONSTRAINT_FAILED');
  assert.equal(fail.payload.data.generation, 0);
  const after = await call('GET', '/api/state?window=h-fail');
  assert.equal(after.payload.data.active.workers, 6);
  assert.equal(after.payload.data.active.mode, 'remote');
});

test('HTTP: 合法应用后 active 与 pendingRestart 分别呈现 live/restart 效果', async () => {
  const r = await call('POST', '/api/apply?window=h-ok', {
    window: 'h-ok', layer: 'user', changes: { mode: 'local', workers: 5 },
  });
  assert.equal(r.status, 200);
  assert.equal(r.payload.data.active.mode, 'remote');
  assert.equal(r.payload.data.active.workers, 5);
  assert.equal(r.payload.data.pendingRestart.mode, 'local');
});

test('HTTP: unset 经真实路由删除覆盖并露出 machine 层', async () => {
  const r = await call('POST', '/api/apply?window=h-unset', {
    window: 'h-unset', layer: 'user', changes: { workers: { unset: true } },
  });
  assert.equal(r.status, 200);
  assert.equal(r.payload.data.active.workers, 4);
  assert.equal(r.payload.data.activeProvenance.workers, 'machine');
});

test('HTTP: 不同窗口的覆盖互不串扰', async () => {
  await call('POST', '/api/apply?window=h-a', {
    window: 'h-a', layer: 'user', changes: { workers: 3 },
  });
  await call('POST', '/api/apply?window=h-b', {
    window: 'h-b', layer: 'window', changes: { endpoint: 'http://example.test/x' },
  });
  const a = await call('GET', '/api/state?window=h-a');
  const b = await call('GET', '/api/state?window=h-b');
  assert.equal(a.payload.data.active.workers, 3);
  assert.equal(a.payload.data.active.endpoint, 'http://127.0.0.1:9020');
  assert.equal(b.payload.data.active.workers, 6);
  // endpoint 是 restart 键：active 保留原值，新值只进入 pendingRestart
  assert.equal(b.payload.data.active.endpoint, 'http://127.0.0.1:9020');
  assert.equal(b.payload.data.pendingRestart.endpoint, 'http://example.test/x');
  assert.ok(a.payload.data.windows.includes('h-a'));
  assert.ok(a.payload.data.windows.includes('h-b'));
});

test('HTTP: 模式切换使 endpoint 在重启后排除，再切回 remote 可恢复', async () => {
  await call('POST', '/api/apply?window=h-mode', {
    window: 'h-mode', layer: 'user', changes: { mode: 'local', workers: 5 },
  });
  const r1 = await call('POST', '/api/restart?window=h-mode', { window: 'h-mode' });
  assert.equal(r1.status, 200);
  assert.equal(r1.payload.data.generation, 1);
  assert.equal(r1.payload.data.active.mode, 'local');
  assert.equal(Object.prototype.hasOwnProperty.call(r1.payload.data.active, 'endpoint'), false);
  // window 层值保留
  assert.equal(r1.payload.data.layers.window.endpoint, 'http://127.0.0.1:9020');
  await call('POST', '/api/apply?window=h-mode', {
    window: 'h-mode', layer: 'user', changes: { mode: 'remote' },
  });
  const r2 = await call('POST', '/api/restart?window=h-mode', { window: 'h-mode' });
  assert.equal(r2.payload.data.active.endpoint, 'http://127.0.0.1:9020');
  assert.equal(r2.payload.data.activeProvenance.endpoint, 'window');
});

test('HTTP: 连续两次模拟重启，代次与历史正确', async () => {
  await call('POST', '/api/apply?window=h-restart', {
    window: 'h-restart', layer: 'user', changes: { mode: 'local', workers: 5 },
  });
  const r1 = await call('POST', '/api/restart?window=h-restart', { window: 'h-restart' });
  const r2 = await call('POST', '/api/restart?window=h-restart', { window: 'h-restart' });
  assert.equal(r1.payload.data.generation, 1);
  assert.equal(r2.payload.data.generation, 2);
  assert.deepEqual(r2.payload.data.history.map((h) => h.generation), [0, 1]);
  assert.deepEqual(r2.payload.data.pendingRestart, r2.payload.data.active);
});

test('HTTP: 草稿预览区分 live/restart 变化且不落盘', async () => {
  const before = await call('GET', '/api/state?window=h-preview');
  const r = await call('POST', '/api/preview?window=h-preview', {
    window: 'h-preview', layer: 'user', changes: { mode: 'local', workers: 5 },
  });
  assert.equal(r.status, 200);
  const liveKeys = r.payload.data.liveEffects.map((e) => e.key);
  const restartKeys = r.payload.data.restartEffects.map((e) => e.key);
  assert.deepEqual(liveKeys, ['workers']);
  assert.ok(restartKeys.includes('mode'));
  // local 模式下 endpoint 不适用，从未来有效值排除，同样列入重启变化
  assert.ok(restartKeys.includes('endpoint'));
  const after = await call('GET', '/api/state?window=h-preview');
  assert.deepEqual(after.payload.data.active, before.payload.data.active);
});

test('HTTP: 预览失败同样给出约束错误并禁用应用语义', async () => {
  const r = await call('POST', '/api/preview?window=h-preview-bad', {
    window: 'h-preview-bad', layer: 'user', changes: { mode: 'local', workers: 7 },
  });
  assert.equal(r.status, 422);
  assert.equal(r.payload.errors[0].code, 'CONSTRAINT_FAILED');
});

test('HTTP: 各类错误经路由返回正确状态码与原因', async () => {
  const layerBad = await call('POST', '/api/apply?window=h-err', {
    window: 'h-err', layer: 'machine', changes: { mode: 'local' },
  });
  assert.equal(layerBad.status, 422);
  assert.equal(layerBad.payload.errors[0].code, 'LAYER_NOT_ALLOWED');

  const typeBad = await call('POST', '/api/apply?window=h-err', {
    window: 'h-err', layer: 'user', changes: { workers: 'oops' },
  });
  assert.equal(typeBad.payload.errors[0].code, 'TYPE_MISMATCH');

  const domainBad = await call('POST', '/api/apply?window=h-err', {
    window: 'h-err', layer: 'user', changes: { workers: 42 },
  });
  assert.equal(domainBad.payload.errors[0].code, 'VALUE_DOMAIN');

  const nullBad = await call('POST', '/api/apply?window=h-err', {
    window: 'h-err', layer: 'user', changes: { mode: null },
  });
  assert.equal(nullBad.payload.errors[0].code, 'TYPE_MISMATCH');

  const badJson = await handleRequest({ method: 'POST', url: '/api/apply?window=h-err' }, '{not-json');
  assert.equal(badJson.status, 400);
  assert.equal(badJson.payload.errors[0].code, 'INVALID_REQUEST');

  const missing = await call('GET', '/api/nope');
  assert.equal(missing.status, 404);

  const inspect = await call('GET', '/api/inspect?window=h-err&key=workers');
  assert.equal(inspect.status, 200);
  assert.equal(inspect.payload.data.key, 'workers');
});

// 经真实 createAppServer 监听器（含 readBody 流读取与 writeHead/end 响应）的端到端回归，
// 不绑定端口：直接向 server 发射 request 事件。
test('HTTP: 经真实监听器完成静态资源、JSON 管线与 400/404', async () => {
  const server = createAppServer();

  function roundTrip(method, url, bodyText) {
    return new Promise((resolve) => {
      const req = new EventEmitter();
      req.method = method;
      req.url = url;
      const res = new EventEmitter();
      const chunks = [];
      res.writeHead = (status, headers) => { res.statusCode = status; res.headers = headers; };
      res.end = (chunk) => {
        if (chunk) chunks.push(Buffer.from(chunk));
        resolve({ statusCode: res.statusCode, headers: res.headers, body: Buffer.concat(chunks).toString() });
      };
      server.emit('request', req, res);
      process.nextTick(() => {
        if (bodyText) req.emit('data', Buffer.from(bodyText));
        req.emit('end');
      });
    });
  }

  const home = await roundTrip('GET', '/');
  assert.equal(home.statusCode, 200);
  assert.ok(home.headers['content-type'].includes('text/html'));

  const asset = await roundTrip('GET', '/assets/app.js');
  assert.equal(asset.statusCode, 200);
  assert.ok(asset.headers['content-type'].includes('javascript'));

  const badApply = await roundTrip(
    'POST',
    '/api/apply?window=h-pipeline',
    JSON.stringify({ window: 'h-pipeline', layer: 'user', changes: { mode: 'local', workers: 7 } }),
  );
  assert.equal(badApply.statusCode, 422);
  assert.equal(JSON.parse(badApply.body).errors[0].code, 'CONSTRAINT_FAILED');

  const badJson = await roundTrip('POST', '/api/apply?window=h-pipeline', '{broken');
  assert.equal(badJson.statusCode, 400);

  const missing = await roundTrip('GET', '/no/such/route');
  assert.equal(missing.statusCode, 404);
});
