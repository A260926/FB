// 共享前端逻辑：SSE 状态流、REST 封装、WebAudio 提示音。
// 只使用振荡器合成短提示音，不请求麦克风，也不连接真实电台。

export async function api(path, body) {
  const opt = body === undefined
    ? { method: 'GET' }
    : { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) };
  const res = await fetch(path, opt);
  if (!res.ok) throw new Error(`${path} -> ${res.status}`);
  return res.json();
}

// 订阅服务端状态；SSE 不可用时退化为 250ms 轮询。
export function connectStream(onState) {
  let stopped = false;
  let timer = null;
  let es = null;
  const poll = async () => {
    try { onState(await api('/api/state')); } catch { /* 下轮重试 */ }
    if (!stopped) timer = setTimeout(poll, 250);
  };
  try {
    es = new EventSource('/api/events');
    es.onmessage = (ev) => {
      try { onState(JSON.parse(ev.data)); } catch { /* 忽略坏帧 */ }
    };
    es.onerror = () => {
      es.close();
      if (!stopped) poll();
    };
  } catch {
    poll();
  }
  return () => {
    stopped = true;
    if (timer) clearTimeout(timer);
    if (es) es.close();
  };
}

// 提示音：全部由振荡器实时合成，无外部音频文件、无音频输入设备。
export const Tone = (() => {
  let ctx = null;
  function ac() {
    if (!ctx) ctx = new (window.AudioContext || window.webkitAudioContext)();
    if (ctx.state === 'suspended') ctx.resume();
    return ctx;
  }
  function beep(freq, start, dur, type = 'sine', gain = 0.12) {
    const a = ac();
    const osc = a.createOscillator();
    const g = a.createGain();
    osc.type = type;
    osc.frequency.value = freq;
    const t0 = a.currentTime + start;
    g.gain.setValueAtTime(0.0001, t0);
    g.gain.exponentialRampToValueAtTime(gain, t0 + 0.01);
    g.gain.exponentialRampToValueAtTime(0.0001, t0 + dur);
    osc.connect(g).connect(a.destination);
    osc.start(t0);
    osc.stop(t0 + dur + 0.02);
  }
  return {
    unlock() { try { ac(); } catch { /* 浏览器禁止时静默 */ } },
    granted() { beep(880, 0, 0.12, 'sine'); },                       // 获准：清亮单音
    busy() { beep(320, 0, 0.18, 'square', 0.08); },                  // 忙：低沉短音
    tailEnd() { beep(520, 0, 0.08, 'triangle'); },                   // 尾音结束
    abort() { beep(220, 0, 0.25, 'sawtooth', 0.1); },                // 被中止
    emergency() { beep(740, 0, 0.12, 'square', 0.1); beep(988, 0.14, 0.2, 'square', 0.1); }, // 紧急双音
    release() { beep(660, 0, 0.07, 'triangle', 0.08); },
  };
})();

export const OUTCOME_TEXT = {
  granted: '获准发射',
  'busy-tx': '频道忙（有人发射）',
  'busy-tail': '频道忙（尾音窗口）',
  emergency: '紧急呼叫获准',
  'emergency-busy': '紧急通道忙',
  aborted: '已被紧急呼叫中止',
  released: '已松开，进入尾音',
  offline: '席位断线中',
  stale: '旧会话事件已失效',
  ignored: '请求被忽略',
  disconnected: '席位已断线',
  reconnected: '重连成功',
};

export function channelBadge(ch) {
  if (ch.state === 'tx') {
    return ch.kind === 'emergency'
      ? `<span class="badge emergency">紧急发射 · ${esc(ch.holderName)}</span>`
      : `<span class="badge tx">发射中 · ${esc(ch.holderName)}</span>`;
  }
  if (ch.state === 'tail') return `<span class="badge tail">尾音保持至 ${ch.tailUntil}ms</span>`;
  return '<span class="badge free">频道空闲</span>';
}

export function esc(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) =>
    ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}
