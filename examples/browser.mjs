// Window role page for the DeskDocs dispatch demo.
//
// This document is a cooperative receiver: it creates the production
// createWindow() against the sysend bus, auto-registers with the host
// coordinator page (examples/host.html) and only renders when the host grants
// publish permission after load() resolves. The Open button exercises the
// window-side submit(requestId, link) entry; the host page exercises the
// coordinator entry.
import {createBus} from '/app/transport.mjs';
import {createWindow} from '/app/window.mjs';

const params = new URL(location.href).searchParams;
const workspace = params.get('workspace') || 'alpha';
// Stable ids make the id-ascending tie-break observable in the demo; without
// an explicit id we fall back to sysend's unique per-page id.
const appId = params.get('id') || window.sysend.id;
const slowMode = params.get('slow') === '1';

const docs = await (await fetch('/fixtures/documents.json')).json();
const bus = createBus(window.sysend);

const identity = document.querySelector('#identity');
const focusState = document.querySelector('#focus-state');
const anchorLine = document.querySelector('#anchor-line');
const statusEl = document.querySelector('#status');
const content = document.querySelector('#content');

identity.textContent = `DeskDocs 窗口 · workspace=${workspace} · id=${appId} · sysend=${window.sysend.id}${slowMode ? ' · 慢速装载(2.5s)' : ''}`;

function updateAnchor(anchor) {
  anchorLine.textContent = anchor ? `anchor → ${anchor}` : '';
}

const app = createWindow({
  bus,
  id: appId,
  workspace,
  // load(doc, {signal}) is the "loaded" phase. The slow demo load intentionally
  // ignores the signal: the coordinator/window session guards still guarantee
  // that a canceled or handed-off late resolution never renders.
  async load(doc, {signal} = {}) {
    if (!Object.prototype.hasOwnProperty.call(docs, doc)) {
      throw new Error(`Document not found: ${doc}`);
    }
    const documentData = structuredClone(docs[doc]);
    if (slowMode) {
      await new Promise(resolve => setTimeout(resolve, 2500));
      if (signal && signal.aborted) {
        // Well-behaved loads may short-circuit; the core also guards anyway.
        throw new DOMException('Load aborted', 'AbortError');
      }
    }
    return documentData;
  },
  render(view) {
    // New document: rebuild the view. On anchor-only re-selection of the same
    // document the core does NOT call render, so this textarea/DOM is kept.
    content.replaceChildren();
    const heading = document.createElement('h2');
    heading.textContent = view.title;
    const meta = document.createElement('p');
    meta.className = 'muted';
    meta.textContent = `doc=${view.doc} · requestId=${view.requestId}`;
    const textarea = document.createElement('textarea');
    textarea.value = view.text;
    textarea.setAttribute('aria-label', `${view.title} body`);
    content.append(heading, meta, textarea);
    updateAnchor(view.anchor);
  },
  // Focus callback receives {anchor}; move the anchor indicator and raise
  // the window. Only the coordinator-selected owner reaches this call.
  focus({anchor} = {}) {
    updateAnchor(anchor);
    try { window.focus(); } catch {}
  }
});

window.deskdocs = app;

// Report real window focus so the host's priority-2 rule is visible; the
// toggle button lets the demo force the flag for background windows.
let manualFocus = false;
function syncFocusLabel() {
  const snap = app.snapshot();
  focusState.textContent = `focused=${snap.focused ? 'true' : 'false'}（初始标记为 false；窗口聚焦/失焦会自动上报）`;
}
window.addEventListener('focus', () => { app.setFocused(true); syncFocusLabel(); });
window.addEventListener('blur', () => { app.setFocused(false); syncFocusLabel(); });
document.querySelector('#focus-toggle').addEventListener('click', () => {
  manualFocus = !manualFocus;
  app.setFocused(manualFocus);
  document.querySelector('#focus-toggle').textContent = `聚焦标记：${manualFocus ? '开' : '关'}`;
  syncFocusLabel();
});

document.querySelector('#open').addEventListener('click', async () => {
  const link = document.querySelector('#link').value.trim();
  const requestId = crypto.randomUUID();
  const button = document.querySelector('#open');
  button.disabled = true;
  try {
    const result = await app.submit(requestId, link);
    anchorLine.textContent += ` ｜ submit 结果: ${result.status} owner=${result.owner ?? '-'}`;
  } catch (error) {
    anchorLine.textContent += ` ｜ submit 被拒绝: ${error.message}`;
  } finally {
    button.disabled = false;
    renderStatus();
  }
});

function renderStatus() {
  const snap = app.snapshot();
  statusEl.textContent = JSON.stringify({
    id: snap.id,
    workspace: snap.workspace,
    focused: snap.focused,
    closed: snap.closed,
    current: snap.current,
    active: snap.active,
    events: snap.events.slice(-12)
  }, null, 2);
}
setInterval(renderStatus, 300);
renderStatus();
syncFocusLabel();

window.addEventListener('beforeunload', () => {
  try { app.dispose(); } catch {}
  try { bus.dispose(); } catch {}
});
window.addEventListener('pagehide', () => {
  try { app.dispose(); } catch {}
});
