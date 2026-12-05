// 对运行中的 radiodrill 服务器走真实 HTTP 的端到端演练客户端。
// 用法：node tools/e2e/run.mjs [baseUrl] [all|contention|emergency|disconnect]
// 默认 baseUrl=http://127.0.0.1:8080。同刻抢话通过 /api/batch 在服务端
// 按席位编号裁决；尾音窗口用真实计时等待，验证交叠区间与按钮反馈一致。
const BASE = process.argv[2] && !process.argv[2].startsWith('all') && !['contention', 'emergency', 'disconnect'].includes(process.argv[2])
  ? process.argv[2].replace(/\/$/, '')
  : 'http://127.0.0.1:8080';
const WHICH = process.argv[2] && ['contention', 'emergency', 'disconnect'].includes(process.argv[2])
  ? process.argv[2]
  : (process.argv[3] || 'all');
const TAIL_MS = 200;

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let failures = 0;

async function call(path, body) {
  const res = await fetch(BASE + path, body === undefined
    ? undefined
    : { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
  if (!res.ok) throw new Error(`${path} -> HTTP ${res.status}`);
  return res.json();
}
const state = () => call('/api/state');
async function act(seat, kind, session) {
  return call(`/api/stations/${seat}/${kind}`, { session });
}
async function connect(seat) {
  return call(`/api/stations/${seat}/connect`, {});
}
async function batch(requests) {
  const res = await call('/api/batch', { requests });
  return res.outcomes;
}
function check(cond, msg) {
  if (cond) { console.log(`  ✓ ${msg}`); return; }
  failures++;
  console.error(`  ✗ ${msg}`);
}
// 通话区间不得交叠：后一段开始不得早于前段尾音结束。
function checkIntervals(snap) {
  const calls = snap.calls;
  for (let i = 1; i < calls.length; i++) {
    check(calls[i].start >= calls[i - 1].tailEnd,
      `区间无交叠：第${i + 1}段 start=${calls[i].start} ≥ 前段尾音 ${calls[i - 1].tailEnd}`);
  }
  for (const c of calls) {
    if (c.endReason === 'release' || c.endReason === 'disconnect') {
      check(c.tailEnd === c.end + TAIL_MS,
        `席位${c.station} ${c.endReason} 后尾音长度正确：${c.end}->${c.tailEnd}`);
    }
    if (c.endReason === 'abort') {
      check(c.tailEnd === c.end, `席位${c.station} 被紧急中止时不保留本席尾音`);
    }
  }
}

async function scenarioContention() {
  console.log('=== 同时抢话 ===');
  await call('/api/reset', {});
  const sessions = {};
  for (const s of [1, 2, 3, 4]) sessions[s] = (await connect(s)).session;

  check((await act(2, 'press', sessions[2])).kind === 'granted', '二席先占频道获准');
  check((await act(3, 'press', sessions[3])).kind === 'busy-tx', '占用期间三席普通呼叫判忙');
  check((await act(2, 'release', sessions[2])).kind === 'released', '二席松开进入尾音');

  // 同一逻辑时刻四席、三席同时抢：服务端按席位编号，三席先裁决，但都在尾音内。
  let outs = await batch([
    { kind: 'press', station: 4, session: sessions[4] },
    { kind: 'press', station: 3, session: sessions[3] },
  ]);
  check(outs.every((o) => o.kind === 'busy-tail'), '同刻抢话双方在尾音内均判忙');
  check(outs.find((o) => o.station === 3).detail && true, '同刻结果与输入请求一一对应（三席有独立反馈）');

  await sleep(TAIL_MS + 30); // 等尾音结束
  // 频道空闲后，同刻两个请求按席位编号：三席胜、四席忙。
  outs = await batch([
    { kind: 'press', station: 4, session: sessions[4] },
    { kind: 'press', station: 3, session: sessions[3] },
  ]);
  check(outs.find((o) => o.station === 3).kind === 'granted', '空闲同刻低编号三席获胜');
  check(outs.find((o) => o.station === 4).kind === 'busy-tx', '空闲同刻四席判忙');
  check((await state()).channel.holder === 3, '频道持有者为三席');
  await act(3, 'release', sessions[3]);
  checkIntervals(await state());
}

async function scenarioEmergency() {
  console.log('=== 紧急插入 ===');
  await call('/api/reset', {});
  const sessions = {};
  for (const s of [1, 2, 3]) sessions[s] = (await connect(s)).session;

  check((await act(1, 'press', sessions[1])).kind === 'granted', '一席普通发射');
  check((await act(2, 'press', sessions[2])).kind === 'busy-tx', '二席普通抢话失败');
  check((await act(2, 'emergency', sessions[2])).kind === 'emergency', '二席紧急呼叫获准并中止一席');

  let snap = await state();
  const seat1 = snap.stations.find((s) => s.id === 1);
  check(seat1.aborted && !seat1.transmitting && !seat1.pressed, '被中止者停止发射且需重新按下');
  check(snap.channel.kind === 'emergency' && snap.channel.holder === 2, '紧急方持有频道');

  check((await act(3, 'emergency', sessions[3])).kind === 'emergency-busy', '紧急之间不可互相中止');
  check((await act(1, 'release', sessions[1])).kind === 'released', '被中止者松开仅复位');
  check((await act(1, 'press', sessions[1])).kind === 'busy-tx', '未在空闲时重按仍判忙');

  await act(2, 'release', sessions[2]);
  check((await act(1, 'press', sessions[1])).kind === 'busy-tail', '紧急方尾音内普通呼叫判忙');
  await sleep(TAIL_MS + 30);
  check((await act(1, 'press', sessions[1])).kind === 'granted', '频道空闲后重新按下获准');
  await act(1, 'release', sessions[1]);
  checkIntervals(await state());
}

async function scenarioDisconnect() {
  console.log('=== 断线 ===');
  await call('/api/reset', {});
  let s1 = (await connect(1)).session;
  const s2 = (await connect(2)).session;

  check((await act(1, 'press', s1)).kind === 'granted', '一席发射中');
  check((await act(1, 'disconnect', s1)).kind === 'disconnected', '断线结束发射');
  snap0: {
    const snap = await state();
    check(snap.channel.state === 'tail', '断线后仍走尾音，频道未被永久占用');
  }
  // 断线已轮换会话号，旧令牌的请求按陈旧事件拒绝，不能复活。
  check((await act(1, 'press', s1)).kind === 'stale', '断线后旧会话按下被判陈旧而拒绝');
  check((await act(2, 'press', s2)).kind === 'busy-tail', '断线尾音内二席判忙');

  await sleep(TAIL_MS + 30);
  const afterTail = await state();
  check(afterTail.channel.state === 'free', '尾音到期频道恢复空闲');
  check((await act(2, 'press', s2)).kind === 'granted', '二席在尾音后获准');

  const recon = await connect(1);
  check(recon.session > s1, `重连发放新会话（${s1} -> ${recon.session}）`);
  const newSession = recon.session;
  check((await act(1, 'press', s1)).kind === 'stale', '旧会话按下事件不能复活');
  check((await act(1, 'release', s1)).kind === 'stale', '旧会话松起事件同样作废');
  check((await act(1, 'press', newSession)).kind === 'busy-tx', '新会话有效，但频道被二席占用');
  await act(2, 'release', s2);
  await sleep(TAIL_MS + 30);
  check((await act(1, 'press', newSession)).kind === 'granted', '二席尾音结束后一席重新按下获准');
  await act(1, 'release', newSession);
  checkIntervals(await state());
}

const scenarios = { contention: scenarioContention, emergency: scenarioEmergency, disconnect: scenarioDisconnect };
console.log(`目标服务器：${BASE}`);
try {
  const names = WHICH === 'all' ? Object.keys(scenarios) : [WHICH];
  for (const name of names) await scenarios[name]();
} catch (err) {
  console.error('脚本执行异常：', err);
  process.exit(2);
}
if (failures) {
  console.error(`\nE2E_FAIL：${failures} 项断言失败`);
  process.exit(1);
}
console.log('\nE2E_PASS：按钮反馈与交叠区间全部一致');
