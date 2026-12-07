// test/task.test.mjs
// 播报调试台的确定性测试：纯核心状态机 + 场景持久化 + HTTP 路由 + 页面结构守卫。
// 运行：node --test test/task.test.mjs（taskcheck.sh 以 TAP reporter 运行并校验汇总行）。
import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { mkdtemp, rm } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { createAnnouncer, send } from '../src/core.mjs';
import { createSceneStore, isValidSceneId } from '../src/scene-store.mjs';
import { createHandler } from '../server.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.dirname(HERE);
const fixture = JSON.parse(
  readFileSync(path.join(ROOT, 'fixtures', 'announcements.json'), 'utf8'),
);

const notice = (overrides) => ({
  id: 'n',
  entity: 'entity',
  revision: 1,
  kind: 'progress',
  text: '通知文本',
  priority: 'polite',
  at: 0,
  source: 'upload',
  ...overrides,
});

// 以闭包维护当前 state，返回一次 send 的 effects。
function runner(initial = createAnnouncer()) {
  let state = initial;
  return {
    get state() {
      return state;
    },
    send(event) {
      const result = send(state, event);
      state = result.state;
      return result.effects;
    },
  };
}

// 执行“通知 → … → 对当前段发 done”的常见链路辅助。
function doneCurrent(r) {
  assert.ok(r.state.current, '应有正在播报的当前段');
  return r.send({ type: 'done', utteranceId: r.state.current.utteranceId });
}

describe('fixtures/announcements.json 输入契约', () => {
  test('样例为 4 条通知，且包含同文不同实体与 assertive', () => {
    assert.equal(fixture.notices.length, 4);
    assert.equal(fixture.notices[0].text, fixture.notices[1].text);
    assert.notEqual(fixture.notices[0].entity, fixture.notices[1].entity);
    assert.ok(fixture.notices.some((n) => n.priority === 'assertive'));
    for (const n of fixture.notices) {
      for (const field of ['id', 'entity', 'revision', 'kind', 'text', 'priority', 'at', 'source']) {
        assert.ok(field in n, `通知缺少字段 ${field}: ${n.id}`);
      }
      assert.ok(['progress', 'success', 'error', 'info'].includes(n.kind));
      assert.ok(['polite', 'assertive'].includes(n.priority));
    }
  });
});

describe('speak / utteranceId / done 身份', () => {
  test('首条通知立即 speak，effect 含 id/utteranceId/text/priority', () => {
    const r = runner();
    const effects = r.send({ type: 'notify', notice: fixture.notices[0] });
    assert.equal(effects.length, 1);
    assert.deepEqual(effects[0], {
      type: 'speak',
      id: 'a1',
      utteranceId: 'u1',
      text: '处理中',
      priority: 'polite',
    });
    assert.equal(r.state.current.utteranceId, 'u1');
  });

  test('每次 speak 都产生新的 utteranceId', () => {
    const r = runner();
    const e1 = r.send({ type: 'notify', notice: notice({ id: 'a' }) })[0];
    doneCurrent(r); // 无队列 → 空闲
    const e2 = r.send({ type: 'notify', notice: notice({ id: 'b' }) })[0];
    assert.notEqual(e1.utteranceId, e2.utteranceId);
    assert.equal(e2.utteranceId, 'u2');
  });

  test('不匹配的 done（旧/猜测 utteranceId）不结束当前播报', () => {
    const r = runner();
    r.send({ type: 'notify', notice: notice({ id: 'a1' }) });
    const currentId = r.state.current.utteranceId;
    const effects = r.send({ type: 'done', utteranceId: 'u-very-old' });
    assert.deepEqual(effects, []);
    assert.equal(r.state.current.utteranceId, currentId);
    assert.equal(r.state.stats.staleDone, 1);
  });

  test('匹配的 done 结束当前段；全部完成后回到空闲', () => {
    const r = runner();
    r.send({ type: 'notify', notice: notice({ id: 'a1' }) });
    const effects = doneCurrent(r);
    assert.deepEqual(effects, []);
    assert.equal(r.state.current, null);
    assert.equal(r.state.records.a1.status, 'done');
  });
});

describe('多实体合并与字符串去重边界', () => {
  test('两个独立实体的相同文本各播一次，绝不按字符串去重', () => {
    const r = runner();
    const eA = r.send({ type: 'notify', notice: fixture.notices[0] })[0]; // a1 处理中
    const eB = r.send({ type: 'notify', notice: fixture.notices[1] }); // b1 同文 upload-b
    assert.deepEqual(eB, []); // 当前忙，b1 排队
    assert.deepEqual(r.state.queue, ['b1']);

    const afterDoneA = doneCurrent(r); // a1 结束 → b1 开播
    assert.equal(afterDoneA.length, 1);
    assert.equal(afterDoneA[0].type, 'speak');
    assert.equal(afterDoneA[0].id, 'b1');
    assert.equal(afterDoneA[0].text, eA.text); // 相同文字
    assert.notEqual(afterDoneA[0].utteranceId, eA.utteranceId); // 新 utteranceId

    doneCurrent(r); // b1 结束
    assert.equal(r.state.current, null);
    const speaks = r.state.trace.filter((t) => t.t === 'speak').map((t) => t.id);
    assert.deepEqual(speaks, ['a1', 'b1']);
    assert.ok(
      r.state.trace.some((t) => t.t === 'same-text-different-entity' && t.deduped === false),
      '应留下“同文不同实体不去重”的轨迹',
    );
  });

  test('不同 entity 的通知在队列中按到达顺序独立等待', () => {
    const r = runner();
    r.send({ type: 'notify', notice: notice({ id: 'holder', entity: 'hold', text: '占位' }) });
    r.send({ type: 'notify', notice: notice({ id: 'doc-1', entity: 'doc', revision: 1 }) });
    r.send({ type: 'notify', notice: notice({ id: 'sheet-1', entity: 'sheet', revision: 1 }) });
    assert.deepEqual(r.state.queue, ['doc-1', 'sheet-1']);
    doneCurrent(r);
    assert.equal(r.state.current.id, 'doc-1');
    doneCurrent(r);
    assert.equal(r.state.current.id, 'sheet-1');
  });

  test('同 entity 更高 revision 的 progress 取代尚未开播的旧进度（原位替换并记录原因）', () => {
    const r = runner();
    r.send({ type: 'notify', notice: notice({ id: 'holder', entity: 'hold', text: '占位' }) });
    r.send({ type: 'notify', notice: notice({ id: 'p1', entity: 'doc', revision: 1, text: '进度 50%' }) });
    r.send({ type: 'notify', notice: notice({ id: 'p2', entity: 'doc', revision: 2, text: '进度 80%' }) });

    assert.deepEqual(r.state.queue, ['p2']); // p1 被移除，p2 占据其队列位置
    assert.equal(r.state.records.p1.status, 'superseded');
    assert.equal(r.state.records.p1.mergeReason, 'higher-revision-progress');
    assert.equal(r.state.records.p1.replacedBy, 'p2');
    assert.ok(r.state.records.p1.mergeDetail.includes('p2'));

    doneCurrent(r); // holder 结束 → 直接播 p2，p1 从未开播
    assert.equal(r.state.current.id, 'p2');
    const spokenIds = r.state.trace.filter((t) => t.t === 'speak').map((t) => t.id);
    assert.ok(spokenIds.includes('p2'));
    assert.ok(!spokenIds.includes('p1'));
  });

  test('迟到的低 revision 通知标记 stale，不进入队列', () => {
    const r = runner();
    r.send({ type: 'notify', notice: notice({ id: 'p2', entity: 'doc', revision: 2 }) });
    const effects = r.send({ type: 'notify', notice: notice({ id: 'p1-late', entity: 'doc', revision: 1 }) });
    assert.deepEqual(effects, []);
    assert.equal(r.state.records['p1-late'].status, 'stale');
    assert.equal(r.state.queue.length, 0);
  });
});

describe('终态替换与历史保留', () => {
  test('success/error 终态删除同实体未播 progress；已播内容不从记录消失', () => {
    const r = runner();
    r.send({ type: 'notify', notice: notice({ id: 'holder', entity: 'hold', text: '占位' }) });
    r.send({ type: 'notify', notice: notice({ id: 'prog', entity: 'doc', revision: 1, kind: 'progress' }) });
    const terminalEffects = r.send({
      type: 'notify',
      notice: notice({ id: 'done-ok', entity: 'doc', revision: 2, kind: 'success', text: '完成' }),
    });

    assert.deepEqual(terminalEffects, []); // holder 仍在播，success 礼貌排队
    assert.deepEqual(r.state.queue, ['done-ok']);
    assert.equal(r.state.records.prog.status, 'terminal-removed');
    assert.equal(r.state.records.prog.mergeReason, 'terminal-replaces-progress');
    assert.equal(r.state.records.prog.removedBy, 'done-ok');

    doneCurrent(r); // holder → done-ok
    assert.equal(r.state.current.id, 'done-ok');
    const spoken = r.state.trace.filter((t) => t.t === 'speak').map((t) => t.id);
    assert.deepEqual(spoken, ['holder', 'done-ok']);

    // 历史记录完整保留：被删的 prog 仍在 notices/records 中，且有到达轨迹。
    assert.ok(r.state.notices.some((n) => n.id === 'prog'));
    assert.ok(r.state.records.prog);
    assert.ok(r.state.trace.some((t) => t.t === 'terminal-remove' && t.removedId === 'prog'));
  });

  test('assertive 错误终态可抢占当前 polite，并清理同实体排队进度', () => {
    const r = runner();
    r.send({ type: 'notify', notice: notice({ id: 'p0', entity: 'other', text: '其他实体在播' }) });
    r.send({ type: 'notify', notice: notice({ id: 'fp', entity: 'form', revision: 1, kind: 'progress' }) });
    const effects = r.send({
      type: 'notify',
      notice: fixture.notices[2], // e1: form error assertive errorId=format（无 focus → 不抑制）
    });
    assert.ok(effects.some((e) => e.type === 'interrupt' && e.id === 'p0'));
    const speak = effects.find((e) => e.type === 'speak');
    assert.equal(speak.id, 'e1');
    assert.equal(speak.priority, 'assertive');
    assert.equal(r.state.records.fp.status, 'terminal-removed');
  });
});

describe('assertive 抢占与被打断 polite 的恢复', () => {
  test('固定消费者场景：a1 被 e1 抢占，effects 顺序为 interrupt(a1) + speak(e1)', () => {
    let state = createAnnouncer();
    let out = send(state, { type: 'notify', notice: fixture.notices[0] });
    state = out.state;
    assert.ok(out.effects.some((e) => e.type === 'speak' && e.id === 'a1'));
    out = send(state, { type: 'notify', notice: fixture.notices[2] });
    assert.ok(out.effects.some((e) => e.type === 'interrupt' && e.id === 'a1'));
    assert.ok(out.effects.some((e) => e.type === 'speak' && e.id === 'e1'));
    const interruptIdx = out.effects.findIndex((e) => e.type === 'interrupt');
    const speakIdx = out.effects.findIndex((e) => e.type === 'speak');
    assert.ok(interruptIdx !== -1 && speakIdx !== -1 && interruptIdx < speakIdx);
    assert.equal(state.current?.id, 'a1'); // 旧 state 引用不受 send 影响（不可变）
  });

  test('无后续更新：恢复时用新 utteranceId 从头重播一次，旧 done 不结束新段', () => {
    const r = runner();
    r.send({ type: 'notify', notice: notice({ id: 'p', entity: 'ent', revision: 1, text: '旧进度文本' }) });
    const firstUtterance = r.state.current.utteranceId; // u1

    const preempt = r.send({
      type: 'notify',
      notice: notice({ id: 'a', entity: 'urgent', revision: 1, kind: 'error', priority: 'assertive', text: '紧急' }),
    });
    assert.deepEqual(preempt.map((e) => e.type), ['interrupt', 'speak']);
    assert.equal(preempt[0].id, 'p');
    assert.equal(preempt[1].id, 'a');
    const assertiveUtterance = preempt[1].utteranceId; // u2
    assert.equal(r.state.resume.id, 'p');

    // 迟到的、属于被打断 p 的旧 utteranceId done：必须忽略。
    const stale = r.send({ type: 'done', utteranceId: firstUtterance });
    assert.deepEqual(stale, []);
    assert.equal(r.state.current.utteranceId, assertiveUtterance);

    // 确认 assertive 结束 → 恢复 p 的重播（新 utteranceId u3）。
    const resumeEffects = doneCurrent(r);
    assert.equal(resumeEffects.length, 1);
    assert.equal(resumeEffects[0].type, 'speak');
    assert.equal(resumeEffects[0].id, 'p');
    assert.equal(resumeEffects[0].text, '旧进度文本'); // 从头重播同样内容
    assert.notEqual(resumeEffects[0].utteranceId, firstUtterance);
    const replayUtterance = resumeEffects[0].utteranceId;
    assert.equal(r.state.current.utteranceId, replayUtterance);
    assert.equal(r.state.records.p.plays.length, 2);
    assert.equal(r.state.records.p.plays[0].ended, 'interrupt');

    // 用新 utteranceId 的 done 正常结束；再发旧 id 也无效。
    doneCurrent(r);
    assert.equal(r.state.current, null);
    const lateAfter = r.send({ type: 'done', utteranceId: replayUtterance });
    assert.deepEqual(lateAfter, []);
  });

  test('抢占后出现更高 revision 更新：恢复时只读最新状态，不重播旧文本', () => {
    const r = runner();
    r.send({ type: 'notify', notice: fixture.notices[0] }); // a1 upload-a r1
    r.send({ type: 'notify', notice: fixture.notices[2] }); // e1 assertive 抢占
    assert.equal(r.state.current.id, 'e1');

    // a2（upload-a r2 success）在 e1 播放期间到达，进入队列。
    const queued = r.send({ type: 'notify', notice: fixture.notices[3] });
    assert.deepEqual(queued, []);
    assert.deepEqual(r.state.queue, ['a2']);

    const resumeEffects = doneCurrent(r); // e1/u2 done
    assert.equal(resumeEffects.length, 1);
    assert.equal(resumeEffects[0].type, 'speak');
    assert.equal(resumeEffects[0].id, 'a2'); // 读最新状态
    assert.equal(resumeEffects[0].text, '处理完成');
    assert.equal(r.state.queue.length, 0); // a2 被恢复流程消费，不重复播
    assert.equal(r.state.records.a1.resumeOutcome.mode, 'latest');
    assert.equal(r.state.records.a1.resumeOutcome.usedId, 'a2');

    // 整条链路中 a1 在被打断后没有再产生 speak。
    const a1SpeaksAfterInterrupt = r.state.trace.filter(
      (t) => t.t === 'speak' && t.id === 'a1' && t.utteranceId !== 'u1',
    );
    assert.equal(a1SpeaksAfterInterrupt.length, 0);
    doneCurrent(r); // a2 结束 → 空闲
    assert.equal(r.state.current, null);
  });

  test('完整 fixture 脚本的预期听觉顺序', () => {
    const r = runner();
    for (const n of fixture.notices) r.send({ type: 'notify', notice: n });
    // 4 条通知连发后：current=e1(u2)，queue=[b1,a2]，resume=a1
    assert.equal(r.state.current.id, 'e1');
    assert.deepEqual(r.state.queue, ['b1', 'a2']);

    const spoken = [];
    for (let i = 0; i < 3; i += 1) {
      const effects = doneCurrent(r);
      for (const e of effects) if (e.type === 'speak') spoken.push(`${e.id}:${e.text}`);
    }
    assert.deepEqual(spoken, ['a2:处理完成', 'b1:处理中']);
    assert.equal(r.state.current, null);
  });
});

describe('表单内联错误抑制', () => {
  test('focus 携带 errorId 时，同 errorId 的 form error 标记 suppressed 且无 speak', () => {
    const r = runner();
    const focusEffects = r.send({ type: 'focus', describedErrorIds: ['format'] });
    assert.deepEqual(focusEffects, []);
    assert.deepEqual(r.state.focus.describedErrorIds, ['format']);

    const effects = r.send({ type: 'notify', notice: fixture.notices[2] }); // e1
    assert.equal(effects.length, 1);
    assert.deepEqual(effects[0], { type: 'suppress', id: 'e1', errorId: 'format', reason: 'inline-describedby' });
    assert.equal(r.state.current, null);
    assert.equal(r.state.queue.length, 0);
    assert.equal(r.state.records.e1.status, 'suppressed');
    assert.equal(r.state.stats.suppress, 1);
  });

  test('焦点离开后不补播旧抑制错误；新 revision 仍可通知', () => {
    const r = runner();
    r.send({ type: 'focus', describedErrorIds: ['format'] });
    r.send({ type: 'notify', notice: fixture.notices[2] }); // e1 rev1 suppressed

    r.send({ type: 'focus', describedErrorIds: [] }); // 焦点离开
    assert.deepEqual(r.state.focus.describedErrorIds, []);
    // 没有任何 done/pump 会把 e1 捞回来：状态仍是 suppressed。
    assert.equal(r.state.records.e1.status, 'suppressed');

    const e2 = notice({
      id: 'e2', entity: 'form', revision: 2, kind: 'error',
      text: '请选择格式（仅支持 PNG / JPG / WebP）', priority: 'assertive',
      source: 'form', errorId: 'format',
    });
    const effects = r.send({ type: 'notify', notice: e2 });
    assert.equal(effects.some((e) => e.type === 'speak' && e.id === 'e2'), true);
    assert.equal(r.state.records.e2.status, 'speaking');
  });

  test('focus 未包含该 errorId 时错误正常播报；focus 列表是替换而非追加', () => {
    const r = runner();
    r.send({ type: 'focus', describedErrorIds: ['payment'] });
    const effects = r.send({
      type: 'notify',
      notice: notice({ id: 'fe', source: 'form', kind: 'error', errorId: 'format', priority: 'assertive' }),
    });
    assert.ok(effects.some((e) => e.type === 'speak' && e.id === 'fe'));

    r.send({ type: 'focus', describedErrorIds: ['format', 'other'] });
    assert.deepEqual(r.state.focus.describedErrorIds, ['format', 'other']);
  });

  test('抑制判定优先于抢占：已内联呈现的 assertive 错误不打断当前 polite', () => {
    const r = runner();
    r.send({ type: 'notify', notice: notice({ id: 'p', entity: 'upload-a', text: '上传进度' }) }); // p 在播
    r.send({ type: 'focus', describedErrorIds: ['format'] });
    const effects = r.send({ type: 'notify', notice: fixture.notices[2] }); // e1 命中抑制
    assert.equal(effects.length, 1);
    assert.equal(effects[0].type, 'suppress');
    assert.equal(r.state.current.id, 'p'); // 当前 polite 未被打断
    assert.equal(r.state.resume, null);
  });

  test('非 form 来源的同 errorId 字段不触发表单抑制', () => {
    const r = runner();
    r.send({ type: 'focus', describedErrorIds: ['format'] });
    const effects = r.send({
      type: 'notify',
      notice: notice({ id: 'u1', source: 'upload', kind: 'error', errorId: 'format', priority: 'assertive' }),
    });
    assert.ok(effects.some((e) => e.type === 'speak' && e.id === 'u1'));
  });
});

describe('场景保存（src/scene-store.mjs + server.mjs）', () => {
  let dir;
  before(async () => {
    dir = await mkdtemp(path.join(os.tmpdir(), 'announce-scenes-'));
  });
  after(async () => {
    await rm(dir, { recursive: true, force: true });
  });

  test('场景 id 白名单', () => {
    assert.equal(isValidSceneId('fixture-demo'), true);
    assert.equal(isValidSceneId('a1_2'), true);
    assert.equal(isValidSceneId('../etc'), false);
    assert.equal(isValidSceneId('a/b'), false);
    assert.equal(isValidSceneId(''), false);
    assert.equal(isValidSceneId('中文场景'), false);
  });

  test('store 保存 → 列表 → 读取 → 新实例持久化 → 删除', async () => {
    const store = createSceneStore(dir);
    const scene = {
      name: '我的调试场景',
      description: '含中文与 done',
      steps: [
        { type: 'notify', notice: fixture.notices[0] },
        { type: 'done' },
      ],
    };
    const saved = await store.put('my-scene', scene);
    assert.equal(saved.id, 'my-scene');
    assert.match(saved.updatedAt, /^\d{4}-\d{2}-\d{2}T/);

    const list = await store.list();
    assert.equal(list.length, 1);
    assert.equal(list[0].id, 'my-scene');
    assert.equal(list[0].name, '我的调试场景');
    assert.equal(list[0].stepCount, 2);

    const got = await store.get('my-scene');
    assert.deepEqual(got.steps, scene.steps); // 完整往返，含 fixture 通知与中文

    // 用新 store 实例读同一目录，验证落盘持久化。
    const reopened = createSceneStore(dir);
    const got2 = await reopened.get('my-scene');
    assert.equal(got2.name, '我的调试场景');
    assert.equal(got2.steps[1].type, 'done');

    await store.remove('my-scene');
    await assert.rejects(() => store.get('my-scene'), (err) => err.code === 'ENOENT');
    assert.deepEqual(await store.list(), []);
  });

  test('非法 id 写入被拒绝', async () => {
    const store = createSceneStore(dir);
    await assert.rejects(() => store.put('../escape', { steps: [] }), /invalid scene id/);
    await assert.rejects(() => store.get('a/b'), /invalid scene id/);
  });

  test('HTTP handler：PUT/GET/LIST/404/非法 id 与 /core.mjs 静态映射（不监听端口）', async () => {
    const store = createSceneStore(dir);
    const handler = createHandler(store);

    // PUT 保存
    let res = await callHandler(handler, mockReq('PUT', '/api/scenes/http-demo', {
      name: 'HTTP 场景',
      steps: [{ type: 'notify', notice: fixture.notices[0] }, { type: 'done' }],
    }));
    assert.equal(res.statusCode, 200);
    assert.equal(JSON.parse(res.body).ok, true);

    // GET 单个
    res = await callHandler(handler, mockReq('GET', '/api/scenes/http-demo'));
    assert.equal(res.statusCode, 200);
    const loaded = JSON.parse(res.body).scene;
    assert.equal(loaded.name, 'HTTP 场景');
    assert.equal(loaded.steps.length, 2);
    assert.equal(loaded.steps[0].notice.id, 'a1');

    // LIST
    res = await callHandler(handler, mockReq('GET', '/api/scenes'));
    assert.equal(res.statusCode, 200);
    const ids = JSON.parse(res.body).scenes.map((s) => s.id);
    assert.ok(ids.includes('http-demo'));

    // POST 无 id → 自动生成
    res = await callHandler(handler, mockReq('POST', '/api/scenes', { name: '自动 id' }));
    assert.equal(res.statusCode, 201);
    assert.match(JSON.parse(res.body).scene.id, /^scene-/);

    // 404 与非法 id
    res = await callHandler(handler, mockReq('GET', '/api/scenes/missing-xyz'));
    assert.equal(res.statusCode, 404);
    res = await callHandler(handler, mockReq('GET', '/api/scenes/%2e%2e%2fevil'));
    assert.equal(res.statusCode, 400);

    // health
    res = await callHandler(handler, mockReq('GET', '/api/health'));
    assert.equal(res.statusCode, 200);
    assert.deepEqual(JSON.parse(res.body), { ok: true, service: 'aria-announce-debug-console' });

    // 浏览器使用的 /core.mjs 映射到 src/core.mjs 同一份模块
    res = await callHandler(handler, mockReq('GET', '/core.mjs'));
    assert.equal(res.statusCode, 200);
    assert.match(res.headers['content-type'] || '', /javascript/);
    assert.ok(res.body.includes('export function createAnnouncer'));

    // 页面与样式
    res = await callHandler(handler, mockReq('GET', '/'));
    assert.equal(res.statusCode, 200);
    assert.ok(res.body.includes('id="live-polite"'));
    res = await callHandler(handler, mockReq('GET', '/app.js'));
    assert.equal(res.statusCode, 200);
    assert.ok(res.body.includes("from '/core.mjs'"));

    // DELETE
    res = await callHandler(handler, mockReq('DELETE', '/api/scenes/http-demo'));
    assert.equal(res.statusCode, 200);
    res = await callHandler(handler, mockReq('GET', '/api/scenes/http-demo'));
    assert.equal(res.statusCode, 404);
  });
});

describe('页面与交付结构守卫', () => {
  test('index.html 含固定的 polite/assertive live-region 节点且初始即存在', () => {
    const html = readFileSync(path.join(ROOT, 'public', 'index.html'), 'utf8');
    assert.match(html, /<div id="live-polite"[^>]*aria-live="polite"[^>]*aria-atomic="true"/);
    assert.match(html, /<div id="live-assertive"[^>]*aria-live="assertive"[^>]*aria-atomic="true"/);
    // 调试台必需控件与面板文案
    for (const marker of ['播放', '暂停', '单步', '编辑', '当前通知', '待播队列', '被合并', '播报结束', '保存场景']) {
      assert.ok(html.includes(marker), `页面缺少标记：${marker}`);
    }
  });

  test('app.js 只更新 live 节点文本，不删除/重建区域，且不使用时长估算或语音合成', () => {
    const app = readFileSync(path.join(ROOT, 'public', 'app.js'), 'utf8');
    assert.ok(app.includes("$('live-polite')") || app.includes('getElementById'));
    assert.ok(!/speechSynthesis/.test(app), '不得使用 speechSynthesis 伪装读屏完成');
    assert.ok(!/setTimeout\([^)]*textLength|duration\s*\*\s*[0-9]/.test(app), '不得按文字时长估算播报完成');
    // live 节点没有被 remove / replaceWith / innerHTML 整体替换
    assert.ok(!/liveNodes\.\w+\.(remove|replaceWith|replaceChildren)/.test(app));
  });

  test('taskcheck.sh 引用固定消费者与本测试', () => {
    const sh = readFileSync(path.join(ROOT, 'taskcheck.sh'), 'utf8');
    assert.ok(sh.includes('node contract-consumer.mjs'));
    assert.ok(sh.includes('test/task.test.mjs'));
  });

  test('app.js 通过 $("id") 引用的每个元素都存在于 index.html', () => {
    const app = readFileSync(path.join(ROOT, 'public', 'app.js'), 'utf8');
    const html = readFileSync(path.join(ROOT, 'public', 'index.html'), 'utf8');
    const htmlIds = new Set([...html.matchAll(/id="([^"]+)"/g)].map((m) => m[1]));
    const referenced = new Set([...app.matchAll(/\$\('([A-Za-z0-9_-]+)'\)/g)].map((m) => m[1]));
    const missing = [...referenced].filter((id) => !htmlIds.has(id));
    assert.deepEqual(missing, [], `app.js 引用了 HTML 中不存在的 id：${missing.join(', ')}`);
    assert.ok(referenced.size >= 20, '应覆盖主要调试控件与面板');
  });

  test('server.mjs 可被导入且 createHandler/createServer 为函数（直接运行才监听）', async () => {
    const serverModule = await import('../server.mjs');
    assert.equal(typeof serverModule.createHandler, 'function');
    assert.equal(typeof serverModule.createServer, 'function');
    // 用临时存储构造 handler 并验证 health，不触发 listen。
    const dir = await mkdtemp(path.join(os.tmpdir(), 'announce-server-import-'));
    try {
      const handler = serverModule.createHandler(createSceneStore(dir));
      const res = await callHandler(handler, mockReq('GET', '/api/health'));
      assert.equal(res.statusCode, 200);
    } finally {
      await rm(dir, { recursive: true, force: true });
    }
  });
});

// ---- 极简 mock：不监听端口即可驱动 server 的 request handler ----
function mockReq(method, url, body) {
  const payload = body === undefined ? null : Buffer.from(typeof body === 'string' ? body : JSON.stringify(body));
  return {
    method,
    url,
    [Symbol.asyncIterator]() {
      let sent = false;
      return {
        next() {
          if (sent || payload === null) return Promise.resolve({ done: true, value: undefined });
          sent = true;
          return Promise.resolve({ done: false, value: payload });
        },
      };
    },
  };
}

function mockRes() {
  return {
    statusCode: 200,
    headers: {},
    body: '',
    writeHead(status, headers = {}) {
      this.statusCode = status;
      this.headers = { ...this.headers, ...headers };
    },
    end(chunk) {
      if (chunk !== undefined) this.body = Buffer.isBuffer(chunk) ? chunk.toString('utf8') : String(chunk);
      this.ended = true;
    },
  };
}

async function callHandler(handler, req) {
  const res = mockRes();
  await handler(req, res);
  return res;
}
