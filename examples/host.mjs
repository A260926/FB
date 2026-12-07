// Host role page for the DeskDocs dispatch demo.
// Creates the fixed coordinator once and renders its registry/request
// snapshot plus a live wire log. Window pages are separate documents
// (examples/index.html + examples/browser.mjs) and register over sysend.
import {createBus} from '/app/transport.mjs';
import {createDispatcher} from '/app/dispatcher.mjs';

const bus = createBus(window.sysend);
const host = createDispatcher({bus});
window.deskdocsHost = host;

const logEl = document.querySelector('#log');
const windowsBody = document.querySelector('#windows-table tbody');
const requestsBody = document.querySelector('#requests-table tbody');
const linkInput = document.querySelector('#link');
document.querySelector('#host-id').textContent = `host sysend id: ${window.sysend.id}`;

const lines = [];
function log(line) {
  const time = new Date().toLocaleTimeString('zh-CN', {hour12: false});
  lines.push(`${time} ${line}`);
  if (lines.length > 160) lines.shift();
  logEl.textContent = lines.join('\n');
  logEl.scrollTop = logEl.scrollHeight;
}

function shortId(id) {
  return typeof id === 'string' && id.length > 12 ? id.slice(0, 8) + '…' : id;
}

function escapeHtml(value) {
  return String(value ?? '')
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&#39;');
}

function statusTag(status) {
  return `<span class="tag ${escapeHtml(status)}">${escapeHtml(status)}</span>`;
}

// Observe the wire for the human-facing event trail. The dispatcher has its
// own subscriber on the same bus; this is an additional read-only listener.
bus.subscribe(message => {
  if (!message || typeof message !== 'object') return;
  const dir = message.from === 'host' ? '→' : '←';
  switch (message.kind) {
    case 'register':
      log(`${dir} register ${message.id} workspace=${message.workspace} focused=${message.focused === true} doc=${message.current?.doc ?? '-'}`);
      break;
    case 'register-ack':
      log(`${dir} register-ack ${message.to}`);
      break;
    case 'focus':
      log(`${dir} focus ${message.from} focused=${message.focused}`);
      break;
    case 'submit':
      log(`${dir} window submit ${shortId(message.requestId)} ${message.link} from ${message.from}`);
      break;
    case 'assign':
      log(`${dir} assign ${shortId(message.requestId)} attempt=${message.attempt} -> ${message.to} doc=${message.link?.doc} anchor=${message.link?.anchor ?? ''}`);
      break;
    case 'loaded':
      log(`${dir} loaded/ready ${shortId(message.requestId)} attempt=${message.attempt} from ${message.from}`);
      break;
    case 'publish':
      log(`${dir} publish-permission ${shortId(message.requestId)} attempt=${message.attempt} -> ${message.to}`);
      break;
    case 'published':
      log(`${dir} published ${shortId(message.requestId)} owner=${message.from} doc=${message.doc}`);
      break;
    case 'abort':
      log(`${dir} abort ${shortId(message.requestId)} attempt=${message.attempt} -> ${message.to} (${message.reason || ''})`);
      break;
    case 'load-failed':
      log(`${dir} load-failed ${shortId(message.requestId)} from ${message.from}: ${message.error}`);
      break;
    case 'leave':
      log(`${dir} leave/unload ${message.from}`);
      break;
    case 'result':
      log(`${dir} result ${shortId(message.requestId)} -> ${message.to}: ${message.result?.status} owner=${message.result?.owner ?? '-'}`);
      break;
    case 'result-error':
      log(`${dir} result-error ${shortId(message.requestId)} -> ${message.to}: ${message.error}`);
      break;
    default:
      break;
  }
});

function renderTables() {
  const snap = host.snapshot();

  windowsBody.innerHTML = snap.windows.map(w => `
    <tr>
      <td><code>${escapeHtml(w.id)}</code></td>
      <td>${escapeHtml(w.workspace)}</td>
      <td>${w.focused ? '✅ focused' : '—'}</td>
      <td>${w.currentDoc ? escapeHtml(w.currentDoc) : '<span class="muted">无</span>'}</td>
      <td>${w.activeRequestId ? `<code>${escapeHtml(shortId(w.activeRequestId))}</code>` : '<span class="muted">空闲</span>'}</td>
    </tr>`).join('') || '<tr><td colspan="5" class="muted">还没有窗口登记：请打开 Alpha/Beta 窗口。</td></tr>';

  requestsBody.innerHTML = snap.requests
    .slice()
    .reverse()
    .map(r => {
      const cancellable = r.status === 'queued' || r.status === 'loading';
      const link = lastLinks.get(r.requestId) || '';
      return `<tr>
        <td><code title="${escapeHtml(r.requestId)}">${escapeHtml(shortId(r.requestId))}</code></td>
        <td>${statusTag(r.status)}</td>
        <td>${r.owner ? `<code>${escapeHtml(r.owner)}</code>` : '<span class="muted">null</span>'}</td>
        <td>${r.attempt}</td>
        <td class="muted">${escapeHtml(link)}</td>
        <td>${cancellable ? `<button class="danger" data-cancel="${escapeHtml(r.requestId)}">取消</button>` : ''}</td>
      </tr>`;
    }).join('');
}

const lastLinks = new Map();

async function submitLink(linkText) {
  const requestId = crypto.randomUUID();
  lastLinks.set(requestId, linkText);
  log(`host submit ${requestId} ${linkText}`);
  renderTables();
  try {
    const result = await host.submit(requestId, linkText);
    log(`host result ${requestId} ${JSON.stringify(result)}`);
  } catch (error) {
    log(`host rejected ${requestId}: ${error.message}`);
  }
  renderTables();
}

document.querySelector('#submit').addEventListener('click', () => {
  const link = linkInput.value.trim();
  if (!link) return;
  void submitLink(link);
});
linkInput.addEventListener('keydown', event => {
  if (event.key === 'Enter') document.querySelector('#submit').click();
});

document.querySelector('#cancel-first').addEventListener('click', () => {
  const active = host.snapshot().requests.find(r => r.status === 'queued' || r.status === 'loading');
  if (!active) {
    log('cancel: 没有 queued/loading 请求');
    return;
  }
  const ok = host.cancel(active.requestId);
  log(`cancel ${active.requestId} -> ${ok}`);
  renderTables();
});

requestsBody.addEventListener('click', event => {
  const button = event.target.closest('button[data-cancel]');
  if (!button) return;
  const requestId = button.getAttribute('data-cancel');
  const ok = host.cancel(requestId);
  log(`cancel ${requestId} -> ${ok}`);
  renderTables();
});

document.querySelectorAll('[data-open]').forEach(button => {
  button.addEventListener('click', () => {
    window.open(button.getAttribute('data-open'), '_blank', 'noopener');
  });
});

renderTables();
setInterval(renderTables, 250);

window.addEventListener('beforeunload', () => {
  try { host.dispose(); } catch {}
  try { bus.dispose(); } catch {}
});

log('host coordinator ready; waiting for window registrations');
