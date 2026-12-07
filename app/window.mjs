import {parseDeepLink} from './deeplink.mjs';

// Address of the fixed host coordinator (see app/dispatcher.mjs).
const HOST_ID = 'host';
const REGISTER_RETRY_MS = 200;

// Cooperative receiver window. It registers itself with the host, receives
// directed assignments, loads documents behind an AbortSignal and only
// publishes a view after the host grants publish permission.
export function createWindow({bus, id, workspace, load, render = () => {}, focus = () => {}}) {
  if (!bus || typeof bus.subscribe !== 'function' || typeof bus.send !== 'function') {
    throw new Error('createWindow requires a bus with send() and subscribe()');
  }
  if (typeof id !== 'string' || id.length === 0) throw new Error('createWindow requires a unique id');
  if (typeof workspace !== 'string' || workspace.length === 0) throw new Error('createWindow requires a workspace');
  if (typeof load !== 'function') throw new Error('createWindow requires a load(doc,{signal}) function');

  let workspaceName = workspace;
  // Initial focus flag is always false until the page/worker reports focus.
  let focused = false;
  // Live published view object: {doc,anchor,requestId,title,text}. It is
  // returned by snapshot() by reference so anchor-only reuse can mutate it
  // without replacing the object or the input DOM built from it.
  let current = null;
  let closed = false;
  let registered = false;
  let registerTimer = null;

  // Unique per createWindow instance so a same-id remount is distinguishable.
  const sessionId = `window-${id}-${Math.random().toString(36).slice(2, 10)}-${Date.now().toString(36)}`;

  // requestId -> {resolve,reject} for submit() calls made from this window.
  const submitWaiters = new Map();
  // The one live assignment session for this window (selection guarantees at
  // most one unfinished task per window).
  let active = null;
  const events = [];

  let readyResolve;
  const readyPromise = new Promise(resolve => { readyResolve = resolve; });

  function record(kind, detail = {}) {
    events.push({kind, id, ...detail});
    if (events.length > 200) events.shift();
  }

  function send(message) {
    if (closed) return;
    try {
      bus.send(message);
    } catch {
      // Transport errors are reported through the lifecycle guards below.
    }
  }

  function registerPayload() {
    return {
      kind: 'register',
      from: id,
      to: HOST_ID,
      session: sessionId,
      id,
      workspace: workspaceName,
      focused,
      current: current
        ? {doc: current.doc, anchor: current.anchor, requestId: current.requestId, title: current.title, text: current.text}
        : null
    };
  }

  function register() {
    send(registerPayload());
  }

  function startRegisterRetry() {
    if (registerTimer !== null || closed) return;
    registerTimer = setInterval(() => {
      if (closed || registered) {
        if (registerTimer !== null) clearInterval(registerTimer);
        registerTimer = null;
        return;
      }
      register();
    }, REGISTER_RETRY_MS);
    // Do not keep a Node process alive solely for registration retries.
    if (typeof registerTimer.unref === 'function') registerTimer.unref();
  }

  function stopRegisterRetry() {
    if (registerTimer !== null) {
      clearInterval(registerTimer);
      registerTimer = null;
    }
  }

  // -----------------------------------------------------------------------
  // Public entry: forward a deep link to the host and return the final
  // result promise, settled by the coordinator.
  // -----------------------------------------------------------------------
  function submit(requestId, linkText) {
    if (closed) return Promise.reject(new Error('Closed window'));
    if (typeof requestId !== 'string' || requestId.length === 0) {
      return Promise.reject(new Error('requestId is required'));
    }
    try {
      parseDeepLink(linkText);
    } catch (error) {
      return Promise.reject(error);
    }
    return new Promise((resolve, reject) => {
      submitWaiters.set(requestId, {resolve, reject});
      send({kind: 'submit', from: id, to: HOST_ID, requestId, link: linkText});
    });
  }

  // Resolves once the host confirms this window's registration.
  function ready() {
    return readyPromise;
  }

  function setFocused(value) {
    focused = value === true;
    send({kind: 'focus', from: id, to: HOST_ID, focused});
  }

  // Switch workspace immediately: drop the old view, invalidate the live
  // assignment (abort its signal) and re-register under the new workspace.
  function setWorkspace(name) {
    if (typeof name !== 'string' || name.length === 0) throw new Error('workspace is required');
    if (name === workspaceName) return;
    workspaceName = name;
    current = null;
    if (active) {
      const session = active;
      active = null;
      try { session.controller.abort(new Error('workspace switched')); } catch {}
    }
    record('workspace-switch', {workspace: name});
    register();
    startRegisterRetry();
  }

  function snapshot() {
    return {
      id,
      workspace: workspaceName,
      focused,
      current,
      closed,
      events: events.slice(),
      active: active ? {requestId: active.requestId, attempt: active.attempt, token: active.token} : null
    };
  }

  function dispose() {
    if (closed) return; // idempotent
    // Send the unload notice while the send path is still open; `send()`
    // would drop messages once `closed` flips.
    try {
      bus.send({kind: 'leave', from: id, to: HOST_ID});
    } catch {}
    closed = true;
    stopRegisterRetry();
    if (active) {
      const session = active;
      active = null;
      try { session.controller.abort(new Error('window disposed')); } catch {}
    }
    for (const waiter of submitWaiters.values()) {
      try { waiter.reject(new Error('Window disposed')); } catch {}
    }
    submitWaiters.clear();
    current = null;
    unsubscribe();
    record('dispose');
  }

  // -----------------------------------------------------------------------
  // Assignment lifecycle
  // -----------------------------------------------------------------------
  function emitLoaded(session) {
    if (closed || active !== session || session.controller.signal.aborted) return;
    send({
      kind: 'loaded',
      from: id,
      to: HOST_ID,
      requestId: session.requestId,
      attempt: session.attempt,
      token: session.token
    });
  }

  async function handleAssign(msg) {
    if (closed || !msg.link || !msg.link.doc) return;
    // A new assignment supersedes any session the host may not have aborted.
    if (active) {
      const old = active;
      active = null;
      try { old.controller.abort(new Error('superseded by new assignment')); } catch {}
    }
    const controller = new AbortController();
    const session = {
      requestId: msg.requestId,
      attempt: msg.attempt,
      token: msg.token,
      link: msg.link,
      controller,
      loadedDoc: null
    };
    active = session;
    record('assign', {requestId: msg.requestId, doc: msg.link.doc, attempt: msg.attempt});

    // Document already published in this window: preserve `current` and the
    // input DOM, move only anchor/requestId, focus and ask for publish.
    if (current && current.doc === msg.link.doc) {
      emitLoaded(session);
      return;
    }

    let documentData;
    try {
      documentData = await load(msg.link.doc, {signal: controller.signal});
    } catch (error) {
      // Stale session (cancel / handoff / switch / dispose) must never report
      // failure or touch the view.
      if (closed || active !== session || controller.signal.aborted) return;
      const message = error && error.message ? error.message : String(error);
      record('load-error', {requestId: session.requestId, message});
      send({
        kind: 'load-failed',
        from: id,
        to: HOST_ID,
        requestId: session.requestId,
        attempt: session.attempt,
        token: session.token,
        error: message
      });
      if (active === session) active = null;
      return;
    }

    // Late Promise resolving after cancellation/redispatch/unload: drop it.
    if (closed || active !== session || controller.signal.aborted) return;
    session.loadedDoc = documentData;
    emitLoaded(session);
  }

  function handlePublish(msg) {
    const session = active;
    if (!session) return;
    if (session.requestId !== msg.requestId || session.attempt !== msg.attempt || session.token !== msg.token) return;
    if (closed || session.controller.signal.aborted) return;

    if (current && current.doc === session.link.doc) {
      // Re-selection of the open document: same current object, same input
      // DOM; only anchor/requestId change and focus moves. No load/render.
      current.anchor = session.link.anchor || '';
      current.requestId = session.requestId;
    } else {
      const doc = session.loadedDoc || {};
      current = {
        doc: session.link.doc,
        anchor: session.link.anchor || '',
        requestId: session.requestId,
        title: doc.title,
        text: doc.text
      };
      render(current);
      record('render', {requestId: session.requestId, id, doc: session.link.doc});
    }
    focus({anchor: session.link.anchor || ''});

    send({
      kind: 'published',
      from: id,
      to: HOST_ID,
      requestId: session.requestId,
      attempt: session.attempt,
      token: session.token,
      doc: session.link.doc
    });
    active = null;
  }

  function handleAbort(msg) {
    const session = active;
    if (!session) return;
    if (session.requestId !== msg.requestId || session.attempt !== msg.attempt || session.token !== msg.token) return;
    active = null;
    try {
      session.controller.abort(new Error(msg.reason || 'assignment aborted'));
    } catch {}
    record('abort', {requestId: session.requestId, attempt: session.attempt});
  }

  function handleResult(msg) {
    const waiter = submitWaiters.get(msg.requestId);
    if (!waiter) return;
    submitWaiters.delete(msg.requestId);
    waiter.resolve(msg.result);
  }

  function handleResultError(msg) {
    const waiter = submitWaiters.get(msg.requestId);
    if (!waiter) return;
    submitWaiters.delete(msg.requestId);
    waiter.reject(new Error(msg.error || 'host rejected the request'));
  }

  function onMessage(msg) {
    if (closed || !msg || typeof msg !== 'object' || msg.to !== id) return;
    switch (msg.kind) {
      case 'register-ack':
        if (!registered) {
          registered = true;
          stopRegisterRetry();
          readyResolve();
          record('registered', {workspace: workspaceName});
        }
        break;
      case 'assign': handleAssign(msg); break;
      case 'publish': handlePublish(msg); break;
      case 'abort': handleAbort(msg); break;
      case 'result': handleResult(msg); break;
      case 'result-error': handleResultError(msg); break;
      default: break;
    }
  }

  const unsubscribe = bus.subscribe(onMessage);

  // Auto-register immediately; retry until the host acknowledges so a host
  // opened slightly later still finds this window.
  register();
  startRegisterRetry();

  return {submit, ready, setFocused, setWorkspace, snapshot, dispose};
}
