// 全量测试：决议引擎单元场景 + 真实 HTTP 端到端（内存 socket 对上的 Node http.Server）。
// 不使用 npm 依赖、不连接外部服务。
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { mkdtemp } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { evaluateScene, acceptOverride } from '../src/core.mjs';

const fixture = JSON.parse(
  readFileSync(new URL('../fixtures/scenes.json', import.meta.url)),
);

let pass = 0;
let fail = 0;
let skipped = 0;
async function caseTest(name, fn) {
  test(name, async () => {
    try {
      await fn();
      pass += 1;
    } catch (error) {
      fail += 1;
      throw error;
    }
  });
}

const baseInput = (overrides = {}) => ({
  ...structuredClone(fixture),
  ...overrides,
  snapshot: { ...fixture.snapshot, ...(overrides.snapshot ?? {}) },
  current: overrides.current ?? structuredClone(fixture.current),
  overrides: overrides.overrides ?? [],
});

const rule = (id, priority, all, actions, extra = {}) => ({ id, priority, all, actions, ...extra });
const cmd = (device, property, value, ruleId) => ({ device, property, value, ruleId });
const findCommand = (result, device, property) =>
  result.commands.find((c) => c.device === device && c.property === property);
const conflictRuleIds = (result, type) =>
  result.conflicts.filter((c) => c.type === type).flatMap((c) => c.ruleIds);

// ---------------------------------------------------------------- 单元场景

caseTest('夹具基线：cold 与 brighten 同时命中且无冲突', () => {
  const result = evaluateScene(baseInput());
  assert.deepEqual(result.conflicts, []);
  assert.ok(
    result.commands.some((c) => c.device === 'hvac' && c.property === 'heat' && c.value === true && c.ruleId === 'cold'),
  );
  assert.ok(result.commands.some((c) => c.device === 'lamp' && c.property === 'level' && c.value === 80));
  assert.ok(result.explanations.length >= 2);
});

caseTest('同属性不同值：高 priority 胜出，低优先级被压制且不报冲突', () => {
  const input = baseInput({
    rules: [
      rule('high', 10, [{ sensor: 'temp', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 90 },
      ]),
      rule('low', 5, [{ sensor: 'temp', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 10 },
      ]),
    ],
  });
  const result = evaluateScene(input);
  assert.deepEqual(result.conflicts, []);
  assert.deepEqual(findCommand(result, 'lamp', 'level'), cmd('lamp', 'level', 90, 'high'));
  const low = result.explanations.find((e) => e.ruleId === 'low');
  assert.equal(low.status, 'suppressed');
});

caseTest('同级冲突：同 priority 不同值不按数组顺序选择，冻结属性且不发该属性命令', () => {
  const unrelated = rule('other', 5, [{ sensor: 'temp', op: 'lt', value: 30 }], [
    { device: 'hvac', property: 'heat', value: true },
  ]);
  const input = baseInput({
    rules: [
      rule('lamp-a', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 60 },
      ]),
      rule('lamp-b', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 90 },
      ]),
      unrelated,
    ],
  });
  const result = evaluateScene(input);
  assert.equal(findCommand(result, 'lamp', 'level'), undefined); // 冻结，不发命令
  assert.deepEqual(conflictRuleIds(result, 'same-level-conflict').sort(), ['lamp-a', 'lamp-b']);
  assert.deepEqual(
    result.meta.frozen,
    [{ device: 'lamp', property: 'level' }],
  );
  // 无关且无冲突的规则仍然允许发布
  assert.deepEqual(findCommand(result, 'hvac', 'heat'), cmd('hvac', 'heat', true, 'other'));
  // 两条同级规则都被淘汰，低层没有偷偷接管
  assert.deepEqual(
    result.explanations.filter((e) => e.ruleId === 'lamp-a' || e.ruleId === 'lamp-b').map((e) => e.status),
    ['suppressed', 'suppressed'],
  );
});

caseTest('跨属性互锁（不同 priority）：淘汰较低优先级整条规则，高优先级发布', () => {
  const input = baseInput({
    rules: [
      rule('heat-rule', 10, [{ sensor: 'temp', op: 'lte', value: 24 }], [
        { device: 'hvac', property: 'heat', value: true },
      ]),
      rule('cool-rule', 5, [{ sensor: 'temp', op: 'gte', value: 10 }], [
        { device: 'hvac', property: 'cool', value: true },
      ]),
    ],
  });
  const result = evaluateScene(input);
  assert.deepEqual(findCommand(result, 'hvac', 'heat'), cmd('hvac', 'heat', true, 'heat-rule'));
  assert.equal(findCommand(result, 'hvac', 'cool'), undefined);
  assert.deepEqual(conflictRuleIds(result, 'interlock-priority'), ['cool-rule']);
  assert.equal(
    result.explanations.find((e) => e.ruleId === 'cool-rule').status,
    'suppressed',
  );
});

caseTest('跨属性互锁（同 priority）：冻结整个互锁组，写这些属性的规则全部退出', () => {
  const input = baseInput({
    rules: [
      rule('heat-rule', 8, [{ sensor: 'temp', op: 'lte', value: 24 }], [
        { device: 'hvac', property: 'heat', value: true },
      ]),
      rule('cool-rule', 8, [{ sensor: 'temp', op: 'gte', value: 10 }], [
        { device: 'hvac', property: 'cool', value: true },
      ]),
      rule('lamp-rule', 8, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 80 },
      ]),
    ],
  });
  const result = evaluateScene(input);
  assert.equal(findCommand(result, 'hvac', 'heat'), undefined);
  assert.equal(findCommand(result, 'hvac', 'cool'), undefined);
  assert.deepEqual(conflictRuleIds(result, 'interlock-same-priority').sort(), ['cool-rule', 'heat-rule']);
  assert.deepEqual(
    result.meta.frozen.map((f) => f.property).sort(),
    ['cool', 'heat'],
  );
  assert.deepEqual(findCommand(result, 'lamp', 'level'), cmd('lamp', 'level', 80, 'lamp-rule'));
});

caseTest('规则内部互锁：单规则同时启用 heat/cool 只淘汰该规则并记录内部冲突', () => {
  const input = baseInput({
    rules: [
      rule('self-conflict', 9, [{ sensor: 'temp', op: 'gte', value: 0 }], [
        { device: 'hvac', property: 'heat', value: true },
        { device: 'hvac', property: 'cool', value: true },
      ]),
      rule('lamp-rule', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 80 },
      ]),
    ],
  });
  const result = evaluateScene(input);
  assert.deepEqual(conflictRuleIds(result, 'internal-interlock'), ['self-conflict']);
  assert.equal(findCommand(result, 'hvac', 'heat'), undefined);
  assert.equal(findCommand(result, 'hvac', 'cool'), undefined);
  assert.deepEqual(findCommand(result, 'lamp', 'level'), cmd('lamp', 'level', 80, 'lamp-rule'));
});

caseTest('整组退出：多动作规则只拿下部分属性时整条不发，已退出规则动作不残留', () => {
  const input = baseInput({
    rules: [
      rule('combo', 5, [{ sensor: 'temp', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 80 },
        { device: 'hvac', property: 'heat', value: true },
      ]),
      rule('lamp-owner', 10, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 20 },
      ]),
    ],
  });
  const result = evaluateScene(input);
  // combo 丢了 lamp.level，必须整组退出，不能只发 heat
  assert.equal(findCommand(result, 'hvac', 'heat'), undefined);
  assert.deepEqual(findCommand(result, 'lamp', 'level'), cmd('lamp', 'level', 20, 'lamp-owner'));
  assert.equal(
    result.explanations.find((e) => e.ruleId === 'combo').status,
    'suppressed',
  );
});

caseTest('unknown：传感值缺失不按 false 关设备，保留 current 并给出等待原因', () => {
  const input = baseInput({
    snapshot: { revision: 7, at: 1, values: { temp: 16 } }, // brightness 缺失
    rules: [
      rule('on-when-bright', 5, [{ sensor: 'brightness', op: 'gt', value: 50 }], [
        { device: 'lamp', property: 'on', value: true },
      ]),
      rule('off-when-dark', 5, [{ sensor: 'brightness', op: 'lte', value: 50 }], [
        { device: 'lamp', property: 'on', value: false },
      ]),
    ],
    current: { hvac: { heat: false, cool: false }, lamp: { on: true, level: 40 } },
  });
  const result = evaluateScene(input);
  assert.deepEqual(result.commands, []); // 两条规则都悬置，设备保持 true
  const waiting = result.explanations.filter((e) => e.status === 'unknown');
  assert.equal(waiting.length, 2);
  assert.ok(waiting.every((e) => e.missing.includes('brightness')));
  assert.ok(waiting.every((e) => e.revision === 7 && e.rulesVersion === fixture.rulesVersion));
});

caseTest('unknown：显式 null 也视为缺失而非 false', () => {
  const input = baseInput({
    snapshot: { revision: 8, at: 1, values: { temp: null, brightness: 20 } },
  });
  const result = evaluateScene(input);
  assert.equal(findCommand(result, 'hvac', 'heat'), undefined);
  const cold = result.explanations.find((e) => e.ruleId === 'cold');
  assert.equal(cold.status, 'unknown');
});

caseTest('current 互锁：旧状态 heat=true 未被明确关闭时，cool 启用规则被淘汰且不补发关闭', () => {
  const input = baseInput({
    current: { hvac: { heat: true, cool: false }, lamp: { level: 0 } },
    rules: [
      rule('cool-rule', 5, [{ sensor: 'temp', op: 'gt', value: 30 }], [
        { device: 'hvac', property: 'cool', value: true },
      ]),
    ],
    snapshot: { revision: 3, at: 2, values: { temp: 35, brightness: 20 } },
  });
  const result = evaluateScene(input);
  assert.equal(findCommand(result, 'hvac', 'cool'), undefined);
  assert.equal(findCommand(result, 'hvac', 'heat'), undefined); // 不自动补发 heat=false
  assert.deepEqual(conflictRuleIds(result, 'current-state-interlock'), ['cool-rule']);
});

caseTest('手动接管：作为最高优先级候选压过自动规则', () => {
  const input = baseInput({
    overrides: [
      { id: 'ov-heat-off', device: 'hvac', property: 'heat', value: false, expiresAt: 10 },
    ],
  });
  const result = evaluateScene(input);
  assert.deepEqual(findCommand(result, 'hvac', 'heat'), {
    device: 'hvac',
    property: 'heat',
    value: false,
    ruleId: 'ov-heat-off',
  });
  const cold = result.explanations.find((e) => e.ruleId === 'cold');
  assert.equal(cold.status, 'suppressed');
  const ov = result.explanations.find((e) => e.kind === 'override' && e.status === 'emitted');
  assert.equal(ov.ruleId, 'ov-heat-off');
});

caseTest('手动租期：到期后基于最新快照重评，不恢复接管前旧动作', () => {
  const make = (at) =>
    evaluateScene(
      baseInput({
        snapshot: { revision: 11, at, values: { temp: 16, brightness: 20 } },
        overrides: [
          { id: 'ov-heat-off', device: 'hvac', property: 'heat', value: false, expiresAt: 5 },
        ],
      }),
    );
  const before = make(4);
  assert.equal(findCommand(before, 'hvac', 'heat').value, false);
  const after = make(6); // 租期已过
  assert.equal(findCommand(after, 'hvac', 'heat').value, true);
  assert.equal(
    after.explanations.find((e) => e.ruleId === 'ov-heat-off')?.status,
    'expired',
  );
  assert.deepEqual(after.meta.expiredOverrideIds, ['ov-heat-off']);
  // 到期解释同样绑定当前 revision/rulesVersion
  const expired = after.explanations.find((e) => e.status === 'expired');
  assert.equal(expired.revision, 11);
});

caseTest('接管互锁：新接管与在租接管互锁时拒绝请求并保留原接管', () => {
  const decision = acceptOverride({
    devices: fixture.devices,
    current: { hvac: { heat: false, cool: false }, lamp: { level: 0 } },
    overrides: [
      { id: 'ov-heat', device: 'hvac', property: 'heat', value: true, expiresAt: 10 },
    ],
    request: { device: 'hvac', property: 'cool', value: true, expiresAt: 12 },
  });
  assert.equal(decision.accepted, false);
  assert.equal(decision.status, 409);
  assert.equal(decision.conflictWith, 'ov-heat');
});

caseTest('接管不能绕过 current 互锁：heat 仍为 true 时接管 cool 被拒绝', () => {
  const decision = acceptOverride({
    devices: fixture.devices,
    current: { hvac: { heat: true, cool: false }, lamp: { level: 0 } },
    overrides: [],
    request: { device: 'hvac', property: 'cool', value: true, expiresAt: 12 },
  });
  assert.equal(decision.accepted, false);
  assert.equal(decision.reason, 'current-state-interlock');
});

caseTest('规则版本变化：revision 不变也必须重算，解释绑定新 rulesVersion', () => {
  const v1 = evaluateScene(baseInput({ rulesVersion: 1 }));
  assert.equal(findCommand(v1, 'hvac', 'heat').value, true);
  const v2 = evaluateScene(
    baseInput({
      rulesVersion: 2,
      rules: [
        rule('cold-v2', 10, [{ sensor: 'temp', op: 'lt', value: 18 }], [
          { device: 'hvac', property: 'heat', value: false },
        ]),
      ],
    }),
  );
  assert.equal(v1.meta.revision, v2.meta.revision); // 传感 revision 相同
  assert.equal(findCommand(v2, 'hvac', 'heat').value, false);
  assert.ok(v2.explanations.every((e) => e.rulesVersion === 2));
  assert.ok(v1.explanations.every((e) => e.rulesVersion === 1));
});

caseTest('any 条件与操作符：eq/ne/gte 等声明式求值正确', () => {
  const input = baseInput({
    rules: [
      rule('any-match', 5, [], [
        { device: 'lamp', property: 'level', value: 55 },
      ], {
        any: [
          { sensor: 'temp', op: 'eq', value: 99 },
          { sensor: 'brightness', op: 'gte', value: 20 },
        ],
      }),
    ],
  });
  const result = evaluateScene(input);
  assert.deepEqual(findCommand(result, 'lamp', 'level'), cmd('lamp', 'level', 55, 'any-match'));
});

caseTest('多轮级联：互锁淘汰后重新选择，已淘汰规则不复活，无关规则照常发布', () => {
  const input = baseInput({
    rules: [
      rule('cool-high', 10, [{ sensor: 'temp', op: 'gte', value: 0 }], [
        { device: 'hvac', property: 'cool', value: true },
      ]),
      rule('heat-mid', 8, [{ sensor: 'temp', op: 'gte', value: 0 }], [
        { device: 'hvac', property: 'heat', value: true },
      ]),
      rule('lamp-mid', 5, [{ sensor: 'brightness', op: 'gte', value: 0 }], [
        { device: 'lamp', property: 'level', value: 70 },
      ]),
      rule('lamp-low', 3, [{ sensor: 'brightness', op: 'gte', value: 0 }], [
        { device: 'lamp', property: 'level', value: 30 },
      ]),
    ],
  });
  const result = evaluateScene(input);
  assert.deepEqual(findCommand(result, 'hvac', 'cool'), cmd('hvac', 'cool', true, 'cool-high'));
  assert.equal(findCommand(result, 'hvac', 'heat'), undefined);
  assert.deepEqual(findCommand(result, 'lamp', 'level'), cmd('lamp', 'level', 70, 'lamp-mid'));
  const statusOf = (id) => result.explanations.find((e) => e.ruleId === id)?.status;
  assert.equal(statusOf('heat-mid'), 'suppressed'); // 互锁淘汰后不复活
  assert.equal(statusOf('lamp-low'), 'suppressed'); // 低优先级不接管
  assert.equal(statusOf('cool-high'), 'emitted');
  assert.equal(statusOf('lamp-mid'), 'emitted');
});

caseTest('冻结属性低层不接管：同级冲突冻结后，更低优先级同属性规则也不能发命令', () => {
  const input = baseInput({
    rules: [
      rule('lamp-a', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 60 },
      ]),
      rule('lamp-b', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 90 },
      ]),
      rule('lamp-c-low', 2, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 10 },
      ]),
    ],
  });
  const result = evaluateScene(input);
  assert.equal(findCommand(result, 'lamp', 'level'), undefined);
  assert.deepEqual(result.meta.frozen, [{ device: 'lamp', property: 'level' }]);
  const statusOf = (id) => result.explanations.find((e) => e.ruleId === id)?.status;
  assert.equal(statusOf('lamp-c-low'), 'suppressed');
});

// ---------------------------------------------------------------- HTTP 端到端

const tmpDir = await mkdtemp(path.join(os.tmpdir(), 'sim-http-test-'));
process.env.SIM_DATA_DIR = tmpDir;
const { createApp, attachToTransport } = await import('../server.mjs');
const server = createApp();
const http = attachToTransport(server);
const call = (method, route, body) => http.request({ method, path: route }, body);

caseTest('HTTP：健康检查与静态页面可通过真实 HTTP 协议栈访问', async () => {
  const health = await call('GET', '/health');
  assert.equal(health.status, 200);
  assert.deepEqual(health.body, { ok: true });
  const page = await call('GET', '/');
  assert.equal(page.status, 200);
  assert.match(page.body, /智能家居场景模拟器/);
});

caseTest('HTTP：同 (revision, rulesVersion) 重复评估不重复写命令日志', async () => {
  await call('POST', '/api/reset');
  const first = await call('POST', '/api/evaluate', { reason: 'test' });
  assert.equal(first.status, 200);
  const logAfterFirst = (await call('GET', '/api/log')).body.commands.length;
  assert.ok(logAfterFirst >= 2);
  const second = await call('POST', '/api/evaluate', { reason: 'test-repeat' });
  assert.equal(second.body.duplicate, true);
  const logAfterSecond = (await call('GET', '/api/log')).body.commands.length;
  assert.equal(logAfterSecond, logAfterFirst, '重复提交不得新增命令日志');
});

caseTest('HTTP：规则版本变化触发重算并产生新日志，解释绑定新版本', async () => {
  const before = (await call('GET', '/api/log')).body.commands.length;
  const updated = await call('PUT', '/api/rules', {
    rules: [
      rule('cold', 10, [{ sensor: 'temp', op: 'lt', value: 18 }], [
        { device: 'hvac', property: 'heat', value: false },
      ]),
      rule('brighten', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
        { device: 'lamp', property: 'level', value: 80 },
      ]),
    ],
  });
  assert.equal(updated.status, 200);
  const newVersion = updated.body.rulesVersion;
  assert.ok(updated.body.evaluation.explanations.every((e) => e.rulesVersion === newVersion));
  const after = (await call('GET', '/api/log')).body.commands.length;
  assert.ok(after > before, '换规则版本必须重新计算并记录新命令');
  const log = (await call('GET', '/api/log')).body.commands;
  // 新写入的命令必须带新 rulesVersion；最新一条 heat 命令来自新规则且值为 false
  assert.ok(log.filter((c) => c.seq > before).every((c) => c.rulesVersion === newVersion));
  const heatEntries = log.filter((c) => c.device === 'hvac' && c.property === 'heat');
  assert.equal(heatEntries.at(-1).value, false);
});

caseTest('HTTP：未知传感值保留状态，命令日志不增加关闭动作', async () => {
  await call('POST', '/api/reset');
  await call('POST', '/api/evaluate', { reason: 'baseline' });
  const before = (await call('GET', '/api/log')).body.commands.length;
  // 两个传感器同时缺失：所有规则进入 unknown，不得发出任何命令（尤其不能替用户关设备）
  const r = await call('POST', '/api/snapshot', { values: { temp: null, brightness: null } });
  assert.equal(r.status, 200);
  const evalBody = r.body.evaluation;
  assert.ok(evalBody.explanations.some((e) => e.status === 'unknown'));
  assert.deepEqual(evalBody.commands, []);
  const after = (await call('GET', '/api/log')).body.commands.length;
  assert.equal(after, before, 'unknown 不得写任何命令（含关闭命令）');
});

caseTest('HTTP：手动接管生效、互锁接管返回 409 且原接管保留', async () => {
  await call('POST', '/api/reset');
  const takeHeat = await call('POST', '/api/manual', {
    device: 'hvac',
    property: 'heat',
    value: true,
    expiresAt: 100,
  });
  assert.equal(takeHeat.status, 200);
  assert.equal(takeHeat.body.evaluation.commands.find((c) => c.property === 'heat').value, true);
  const rejected = await call('POST', '/api/manual', {
    device: 'hvac',
    property: 'cool',
    value: true,
    expiresAt: 101,
  });
  assert.equal(rejected.status, 409);
  assert.match(rejected.body.message, /互锁/);
  const state = (await call('GET', '/api/state')).body;
  assert.deepEqual(
    state.overrides.map((o) => o.property),
    ['heat'],
    '被拒绝的接管不得写入，原接管保留',
  );
});

caseTest('HTTP：tick 推进时间，接管到期后自动重评并写入新命令', async () => {
  await call('POST', '/api/reset');
  await call('POST', '/api/manual', {
    device: 'hvac',
    property: 'heat',
    value: false,
    expiresAt: 3,
  });
  const logBefore = (await call('GET', '/api/log')).body.commands.length;
  // 租期内 tick：重评但命令不变，不重复写日志
  const tickInside = await call('POST', '/api/tick', { at: 2 });
  assert.equal(tickInside.body.duplicate, true);
  assert.equal((await call('GET', '/api/log')).body.commands.length, logBefore);
  // 跨越租期的 tick：接管到期，cold 规则重新生效
  const tickPast = await call('POST', '/api/tick', { at: 4 });
  assert.equal(tickPast.status, 200);
  assert.ok(
    tickPast.body.evaluation.explanations.some((e) => e.status === 'expired'),
  );
  const heat = tickPast.body.evaluation.commands.find((c) => c.property === 'heat');
  assert.equal(heat.value, true);
  const logAfter = (await call('GET', '/api/log')).body.commands;
  assert.ok(logAfter.length > logBefore, '到期重评产生的新命令必须入日志');
  // 日志序号连续且无重复 (device,property,value,ruleId,identity) 条目
  const seqs = logAfter.map((c) => c.seq);
  assert.deepEqual(seqs, [...seqs.keys()].map((i) => i + 1));
  const signatures = logAfter.map((c) =>
    JSON.stringify([c.revision, c.rulesVersion, c.device, c.property, c.value, c.ruleId]),
  );
  assert.equal(new Set(signatures).size, signatures.length, '命令日志中不应出现重复命令');
});

caseTest('HTTP：同 revision 下手动接管强制重算，接管命令进入日志且不产生重复条目', async () => {
  await call('POST', '/api/reset');
  const first = await call('POST', '/api/evaluate', { reason: 'baseline' });
  const revision = first.body.identity.revision;
  const logBefore = (await call('GET', '/api/log')).body.commands.length;
  const take = await call('POST', '/api/manual', {
    device: 'lamp',
    property: 'level',
    value: 35,
    expiresAt: 100,
  });
  assert.equal(take.status, 200);
  assert.equal(take.body.identity.revision, revision, '传感 revision 未变化');
  const logAfter = (await call('GET', '/api/log')).body.commands;
  assert.equal(logAfter.length, logBefore + 1, '接管产生的命令必须入日志');
  assert.deepEqual(
    { device: logAfter.at(-1).device, property: logAfter.at(-1).property, value: logAfter.at(-1).value },
    { device: 'lamp', property: 'level', value: 35 },
  );
  // 再次提交完全相同的接管：目标值已等于 current，不重复写日志
  const again = await call('POST', '/api/manual', {
    device: 'lamp',
    property: 'level',
    value: 35,
    expiresAt: 100,
  });
  assert.equal(again.status, 200);
  assert.equal((await call('GET', '/api/log')).body.commands.length, logAfter.length);
});

caseTest('HTTP：场景切换携带新规则时递增 rulesVersion 并重新计算', async () => {
  await call('POST', '/api/reset');
  const stateBefore = (await call('GET', '/api/state')).body;
  const r = await call('POST', '/api/scene', {
    scene: 'conflict',
    scenes: {
      conflict: {
        snapshot: { revision: stateBefore.snapshot.revision, at: 0, values: { temp: 20, brightness: 10 } },
        rules: [
          rule('lamp-a', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
            { device: 'lamp', property: 'level', value: 60 },
          ]),
          rule('lamp-b', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
            { device: 'lamp', property: 'level', value: 90 },
          ]),
        ],
        devices: fixture.devices,
        current: { hvac: { heat: false, cool: false }, lamp: { level: 0 } },
      },
    },
  });
  assert.equal(r.status, 200);
  assert.ok(r.body.identity.rulesVersion > stateBefore.rulesVersion);
  assert.ok(r.body.evaluation.explanations.every((e) => e.rulesVersion === r.body.identity.rulesVersion));
});

caseTest('HTTP：路径穿越请求返回 404，不泄露 public 目录之外的文件', async () => {
  const evil = await call('GET', '/..%2f..%2f..%2fetc%2fpasswd');
  assert.notEqual(evil.status, 200);
  const normal = await call('GET', '/index.html');
  assert.equal(normal.status, 200);
});

caseTest('HTTP：同级冲突场景下冲突属性冻结，时间线记录完整', async () => {
  await call('POST', '/api/reset');
  const r = await call('POST', '/api/scene', {
    scene: 'conflict',
    scenes: {
      conflict: {
        snapshot: { revision: 1, at: 0, values: { temp: 20, brightness: 10 } },
        rules: [
          rule('lamp-a', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
            { device: 'lamp', property: 'level', value: 60 },
          ]),
          rule('lamp-b', 5, [{ sensor: 'brightness', op: 'lt', value: 30 }], [
            { device: 'lamp', property: 'level', value: 90 },
          ]),
        ],
        devices: fixture.devices,
        current: { hvac: { heat: false, cool: false }, lamp: { level: 0 } },
      },
    },
  });
  assert.equal(r.status, 200);
  assert.equal(r.body.evaluation.commands.find((c) => c.device === 'lamp'), undefined);
  assert.ok(
    r.body.evaluation.conflicts.some((c) => c.type === 'same-level-conflict'),
  );
  const timeline = (await call('GET', '/api/timeline')).body.timeline;
  assert.ok(timeline.at(-1).identity.revision === 1);
});

// ---------------------------------------------------------------- 汇总输出

test('输出 TAP 风格汇总行', () => {
  skipped = 0;
  process.stdout.write(`# pass ${pass}\n# fail ${fail}\n# skipped ${skipped}\n`);
  assert.equal(fail, 0);
  assert.ok(pass >= 10);
});
