import {parseDeepLink} from './deeplink.mjs';

// Wire address of the fixed host coordinator. Every protocol message is a
// plain JSON-cloneable envelope {kind, from, to, ...}; receivers filter on
// `to`, which keeps the single shared 'deskdocs:wire' broadcast usable by
// both the real sysend/BroadcastChannel bus and the in-process memory bus.
export const HOST_ID = 'host';

function linkKey(link) {
  return `${link.workspace}\u0000${link.doc}\u0000${link.anchor || ''}`;
}

function isTerminalStatus(status) {
  return status === 'opened' || status === 'canceled' || status === 'failed';
}

// Fixed host coordinator for one DeskDocs round. It owns window registry and
// request state; windows never schedule loads themselves anymore.
export function createDispatcher({bus} = {}) {
  if (!bus || typeof bus.subscribe !== 'function' || typeof bus.send !== 'function') {
    throw new Error('createDispatcher requires a bus with send() and subscribe()');
  }

  // id -> window record. Ids are the application-level unique window ids
  // (stable demo ids or sysend ids), independent of the transport endpoint.
  const windows = new Map();
  // requestId -> request record, in host receipt order via `order`.
  const requests = new Map();
  const order = [];
  let tokenSeq = 0;
  let disposed = false;

  function send(message) {
    if (disposed) return;
    try {
      bus.send(message);
    } catch {
      // A failing transport must not corrupt the state machine; the request
      // promises still settle through the local lifecycle where possible.
    }
  }

  function snapshot() {
    return {
      requests: order
        .map(id => requests.get(id))
        .filter(Boolean)
        .map(rec => ({
          requestId: rec.requestId,
          status: rec.status,
          owner: rec.ownerId ?? null,
          attempt: rec.attempt
        })),
      windows: [...windows.values()].map(w => ({
        id: w.id,
        workspace: w.workspace,
        focused: w.focused,
        currentDoc: w.currentDoc ?? null,
        activeRequestId: w.activeRequestId ?? null
      }))
    };
  }

  // -----------------------------------------------------------------------
  // Request entry point (host page calls this directly; window.submit()
  // forwards a 'submit' wire message which lands here with replyTo set).
  // Returns the final-result promise: {requestId,status:'opened'|'canceled'|'failed',owner?}.
  // -----------------------------------------------------------------------
  function submit(requestId, linkText, options = {}) {
    if (disposed) return Promise.reject(new Error('dispatcher disposed'));
    if (typeof requestId !== 'string' || requestId.length === 0) {
      return Promise.reject(new Error('requestId is required'));
    }
    let link;
    try {
      link = parseDeepLink(linkText);
    } catch (error) {
      return Promise.reject(error);
    }
    const key = linkKey(link);

    const existing = requests.get(requestId);
    if (existing) {
      if (existing.linkKey === key) {
        // Merge: duplicate id + identical parsed link shares the original
        // request, its load and its result forever.
        if (options.replyTo) {
          existing.replies.add(options.replyTo);
          if (existing.result) sendResult(existing, options.replyTo);
        }
        return existing.promise;
      }
      // Same id, different link: the original request is untouched and the
      // newcomer is rejected.
      return Promise.reject(new Error(`requestId ${requestId} was already used with a different link`));
    }

    let resolveResult;
    let rejectResult;
    const promise = new Promise((resolve, reject) => {
      resolveResult = resolve;
      rejectResult = reject;
    });
    const rec = {
      requestId,
      link,
      linkKey: key,
      status: 'queued', // queued -> loading -> publishing -> terminal
      ownerId: null,
      attempt: 0, // incremented on every (re)dispatch
      failedWindows: new Set(), // windows that failed this exact request
      assignment: null, // {windowId, attempt, token} for the live session
      replies: new Set(options.replyTo ? [options.replyTo] : []), // window ids awaiting wire results
      promise,
      resolve: resolveResult,
      reject: rejectResult,
      result: null
    };
    requests.set(requestId, rec);
    order.push(requestId);
    pump();
    return promise;
  }

  function sendResult(rec, replyTo) {
    if (!replyTo || !rec.result) return;
    send({kind: 'result', from: HOST_ID, to: replyTo, requestId: rec.requestId, result: rec.result});
  }

  function finish(rec, result) {
    rec.status = result.status;
    rec.result = result;
    rec.assignment = null;
    if (result.status !== 'opened') rec.ownerId = result.owner ?? null;
    rec.resolve(result);
    for (const replyTo of rec.replies) sendResult(rec, replyTo);
  }

  // Synchronous cancellation. True only while the request is queued or its
  // assignment is still in the loading phase (before publish permission was
  // granted). Once publish went out we wait for the publication confirmation.
  function cancel(requestId) {
    if (disposed) return false;
    const rec = requests.get(requestId);
    if (!rec) return false;
    if (rec.status !== 'queued' && rec.status !== 'loading') return false;

    const assignment = rec.assignment;
    if (assignment) {
      const w = windows.get(assignment.windowId);
      if (w && w.activeRequestId === rec.requestId) w.activeRequestId = null;
      send({
        kind: 'abort',
        from: HOST_ID,
        to: assignment.windowId,
        requestId: rec.requestId,
        attempt: assignment.attempt,
        token: assignment.token,
        reason: 'cancel'
      });
    }
    rec.assignment = null;
    rec.ownerId = null;
    finish(rec, {requestId: rec.requestId, status: 'canceled'});
    pump();
    return true;
  }

  // -----------------------------------------------------------------------
  // Recipient selection. Same workspace only; windows with an unfinished
  // assignment and windows that already failed this request are excluded.
  // Ranking: already-open target doc > focused > id ascending (the id tie
  // break also applies inside the two priority groups).
  // -----------------------------------------------------------------------
  function selectWindow(rec) {
    const doc = rec.link.doc;
    const candidates = [];
    for (const w of windows.values()) {
      if (w.workspace !== rec.link.workspace) continue;
      if (w.activeRequestId) continue;
      if (rec.failedWindows.has(w.id)) continue;
      candidates.push(w);
    }
    if (candidates.length === 0) return null;
    candidates.sort((a, b) => {
      const aDoc = a.currentDoc === doc ? 0 : 1;
      const bDoc = b.currentDoc === doc ? 0 : 1;
      if (aDoc !== bDoc) return aDoc - bDoc;
      const aFocus = a.focused ? 0 : 1;
      const bFocus = b.focused ? 0 : 1;
      if (aFocus !== bFocus) return aFocus - bFocus;
      if (a.id < b.id) return -1;
      if (a.id > b.id) return 1;
      return 0;
    });
    return candidates[0];
  }

  function maybeFailAfterAllAttempts(rec) {
    if (rec.failedWindows.size === 0) return; // no attempt yet: keep waiting
    const workspace = rec.link.workspace;
    for (const w of windows.values()) {
      if (w.workspace === workspace && !rec.failedWindows.has(w.id)) {
        return; // an untried window still exists (idle now or busy elsewhere)
      }
    }
    finish(rec, {requestId: rec.requestId, status: 'failed'});
  }

  function assign(rec, w) {
    rec.attempt += 1;
    const token = ++tokenSeq;
    rec.status = 'loading';
    rec.ownerId = w.id;
    rec.assignment = {windowId: w.id, attempt: rec.attempt, token};
    w.activeRequestId = rec.requestId;
    send({
      kind: 'assign',
      from: HOST_ID,
      to: w.id,
      requestId: rec.requestId,
      attempt: rec.attempt,
      token,
      link: {...rec.link}
    });
  }

  // FIFO-ish pump: walk host receipt order and dispatch every queued request
  // that currently has an eligible recipient. A blocked head does not prevent
  // later requests for other workspaces from proceeding; within one workspace
  // the earliest receipt always wins the next freed window.
  function pump() {
    if (disposed) return;
    for (const id of order) {
      const rec = requests.get(id);
      if (!rec || rec.status !== 'queued') continue;
      const w = selectWindow(rec);
      if (w) {
        assign(rec, w);
      } else {
        maybeFailAfterAllAttempts(rec);
      }
    }
  }

  function assignmentMatches(rec, msg) {
    const a = rec.assignment;
    return !!a &&
      a.windowId === msg.from &&
      a.attempt === msg.attempt &&
      a.token === msg.token;
  }

  // A window session ended without a publish (unload / workspace switch /
  // remount). Release the window and put the request back into the queue with
  // its receipt position preserved; the next pump increments attempt again.
  function releaseAssignment(w, reason) {
    const requestId = w.activeRequestId;
    w.activeRequestId = null;
    if (!requestId) return;
    const rec = requests.get(requestId);
    if (!rec || isTerminalStatus(rec.status)) return;
    rec.assignment = null;
    rec.ownerId = null;
    rec.status = 'queued';
    pump();
  }

  // -----------------------------------------------------------------------
  // Wire message handling
  // -----------------------------------------------------------------------
  function handleRegister(msg) {
    const id = String(msg.from || msg.id || '');
    if (!id) return;
    const session = msg.session || null;
    let w = windows.get(id);
    if (!w) {
      w = {
        id,
        session,
        workspace: msg.workspace,
        focused: msg.focused === true,
        current: msg.current || null,
        currentDoc: msg.current && msg.current.doc ? msg.current.doc : null,
        activeRequestId: null
      };
      windows.set(id, w);
    } else {
      const workspaceChanged = w.workspace !== msg.workspace;
      const sessionChanged = session !== null && w.session !== session;
      w.session = session || w.session;
      w.workspace = msg.workspace;
      w.focused = msg.focused === true;
      w.current = msg.current || null;
      w.currentDoc = w.current && w.current.doc ? w.current.doc : null;
      if (workspaceChanged || sessionChanged) {
        // Same window switched workspace, or a fresh window instance remounted
        // with the same id: the previous assignment session is dead.
        releaseAssignment(w, workspaceChanged ? 'workspace-switch' : 'remount');
      }
    }
    send({kind: 'register-ack', from: HOST_ID, to: id, id});
    pump();
  }

  function handleFocus(msg) {
    const w = windows.get(msg.from);
    if (w) w.focused = msg.focused === true;
  }

  function handleWireSubmit(msg) {
    const from = msg.from;
    const promise = submit(msg.requestId, msg.link, {replyTo: from});
    promise.catch(error => {
      // Conflict / invalid link for a window-entry caller: reject its waiting
      // submit() promise; the host-side request table is unchanged.
      send({
        kind: 'result-error',
        from: HOST_ID,
        to: from,
        requestId: msg.requestId,
        error: error && error.message ? error.message : String(error)
      });
    });
  }

  function handleLoaded(msg) {
    // Window finished load(doc,{signal}) and reports it is ready to publish.
    const rec = requests.get(msg.requestId);
    if (!rec || rec.status !== 'loading' || !assignmentMatches(rec, msg)) return;
    // The assignment is still valid: grant the publish permission.
    rec.status = 'publishing';
    send({
      kind: 'publish',
      from: HOST_ID,
      to: msg.from,
      requestId: rec.requestId,
      attempt: rec.attempt,
      token: rec.assignment.token
    });
  }

  function handleLoadFailed(msg) {
    const rec = requests.get(msg.requestId);
    if (!rec || rec.status !== 'loading' || !assignmentMatches(rec, msg)) return;
    const w = windows.get(msg.from);
    if (w && w.activeRequestId === rec.requestId) w.activeRequestId = null;
    // This request must never pick the failing window again.
    rec.failedWindows.add(msg.from);
    rec.assignment = null;
    rec.ownerId = null;
    rec.status = 'queued';
    pump();
  }

  function handlePublished(msg) {
    // Window updated current, ran render/focus and confirms the publication.
    const rec = requests.get(msg.requestId);
    if (!rec || rec.status !== 'publishing' || !assignmentMatches(rec, msg)) return;
    const w = windows.get(msg.from);
    if (w && w.activeRequestId === rec.requestId) w.activeRequestId = null;
    if (w) {
      w.currentDoc = msg.doc || rec.link.doc;
    }
    finish(rec, {requestId: rec.requestId, status: 'opened', owner: msg.from});
    pump();
  }

  function handleLeave(msg) {
    const w = windows.get(msg.from);
    if (!w) return;
    windows.delete(msg.from);
    releaseAssignment(w, 'leave');
  }

  function onMessage(msg) {
    if (disposed || !msg || typeof msg !== 'object' || msg.to !== HOST_ID) return;
    switch (msg.kind) {
      case 'register': handleRegister(msg); break;
      case 'focus': handleFocus(msg); break;
      case 'submit': handleWireSubmit(msg); break;
      case 'loaded': handleLoaded(msg); break;
      case 'load-failed': handleLoadFailed(msg); break;
      case 'published': handlePublished(msg); break;
      case 'leave': handleLeave(msg); break;
      default: break;
    }
  }

  const unsubscribe = bus.subscribe(onMessage);

  function dispose() {
    if (disposed) return;
    disposed = true;
    try { unsubscribe(); } catch {}
    for (const rec of requests.values()) {
      if (rec.status === 'queued' || rec.status === 'loading' || rec.status === 'publishing') {
        rec.reject(new Error('Dispatcher disposed'));
      }
    }
    windows.clear();
  }

  return {submit, cancel, snapshot, dispose};
}
