// 学员台：PTT 按住说话、紧急呼叫、断线/重连。按钮视觉完全以服务端
// 返回的席位状态为准，保证「按下被拒 → 按钮不高亮」等反馈一致。
import { api, connectStream, Tone, OUTCOME_TEXT, channelBadge, esc } from '/static/app.js';

const seatId = Number(location.pathname.split('/').filter(Boolean)[1]);
const ptt = document.getElementById('ptt');
const emg = document.getElementById('emg');
const feedback = document.getElementById('feedback');
const abortBanner = document.getElementById('abort');
const disconnectBtn = document.getElementById('disconnect');
const reconnectBtn = document.getElementById('reconnect');

let session = 0;
let self = null;
let holding = false;

async function connect() {
  const res = await api(`/api/stations/${seatId}/connect`);
  session = res.session;
  document.getElementById('conn').textContent = '已连接';
  document.getElementById('conn').className = 'badge free';
  ptt.disabled = false;
  emg.disabled = false;
}

function showOutcome(o) {
  feedback.className = 'feedback ' + o.kind;
  feedback.textContent = `${OUTCOME_TEXT[o.kind] || o.kind} · ${o.detail || ''}`;
  switch (o.kind) {
    case 'granted': Tone.granted(); break;
    case 'emergency': Tone.emergency(); break;
    case 'busy-tx': case 'busy-tail': case 'emergency-busy':
      Tone.busy();
      ptt.classList.remove('tx');
      ptt.classList.add('denied');
      setTimeout(() => ptt.classList.remove('denied'), 320);
      break;
    case 'aborted': Tone.abort(); break;
    case 'released': Tone.release(); break;
    case 'offline': case 'stale': Tone.busy(); break;
  }
}

async function act(path, body) {
  try {
    const o = await api(path, body);
    showOutcome(o);
    return o;
  } catch (err) {
    feedback.className = 'feedback offline';
    feedback.textContent = '请求失败：' + err.message;
  }
}

// ---- PTT：指针捕获保证按住期间移出按钮也能收到抬起事件 ----
ptt.addEventListener('pointerdown', async (e) => {
  e.preventDefault();
  Tone.unlock();
  ptt.setPointerCapture(e.pointerId);
  holding = true;
  await act(`/api/stations/${seatId}/press`, { session });
});
async function endHold(e) {
  if (!holding) return;
  e.preventDefault();
  holding = false;
  await act(`/api/stations/${seatId}/release`, { session });
}
ptt.addEventListener('pointerup', endHold);
ptt.addEventListener('pointercancel', endHold);
ptt.addEventListener('contextmenu', (e) => e.preventDefault());
// 空格键同样支持按住说话（忽略自动重复）。
let spaceDown = false;
window.addEventListener('keydown', (e) => {
  if (e.code !== 'Space' || e.repeat || spaceDown || ptt.disabled) return;
  e.preventDefault();
  spaceDown = true;
  Tone.unlock();
  act(`/api/stations/${seatId}/press`, { session });
});
window.addEventListener('keyup', (e) => {
  if (e.code !== 'Space' || !spaceDown) return;
  e.preventDefault();
  spaceDown = false;
  act(`/api/stations/${seatId}/release`, { session });
});

emg.addEventListener('pointerdown', (e) => { e.preventDefault(); Tone.unlock(); });
emg.addEventListener('click', () => act(`/api/stations/${seatId}/emergency`, { session }));

disconnectBtn.addEventListener('click', async () => {
  holding = false;
  await act(`/api/stations/${seatId}/disconnect`, {});
});
reconnectBtn.addEventListener('click', async () => {
  const res = await api(`/api/stations/${seatId}/connect`);
  session = res.session;
  if (res.outcome) showOutcome(res.outcome);
});

// 页面关闭时尽力归还频道（仍会走服务端尾音规则）。
window.addEventListener('pagehide', () => {
  if (self && self.pressed) {
    fetch(`/api/stations/${seatId}/release`, {
      method: 'POST', keepalive: true,
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ session }),
    }).catch(() => {});
  }
});

function render(state) {
  self = state.stations.find((s) => s.id === seatId);
  if (!self) {
    feedback.textContent = '未知席位，请从首页进入';
    ptt.disabled = emg.disabled = true;
    return;
  }
  if (self.connected && self.session) session = self.session;

  document.getElementById('title').textContent = `学员台 · 席位${seatId} ${self.name}`;
  document.getElementById('channel').innerHTML = channelBadge(state.channel);
  document.getElementById('clock').textContent = state.now;
  document.getElementById('speed').textContent = state.speed;

  ptt.classList.toggle('tx', self.transmitting && self.connected);
  emg.classList.toggle('tx', self.transmitting &&
    state.channel.kind === 'emergency' && state.channel.holder === seatId);
  abortBanner.hidden = !self.aborted;

  const status = [];
  status.push(self.connected
    ? '<span class="badge free">在线</span>' : '<span class="badge off">断线</span>');
  status.push(self.transmitting
    ? '<span class="badge tx">发射中</span>' : '<span class="badge off">未发射</span>');
  if (self.pressed) status.push('<span class="badge warn">按钮按下</span>');
  if (self.aborted) status.push('<span class="badge emergency">已中止·需重按</span>');
  status.push(`<span class="badge off">会话 ${self.session}</span>`);
  document.getElementById('self').innerHTML = status.join(' ');

  ptt.disabled = !self.connected;
  emg.disabled = !self.connected;
  disconnectBtn.hidden = !self.connected;
  reconnectBtn.hidden = self.connected;
}

await connect();
connectStream(render);
