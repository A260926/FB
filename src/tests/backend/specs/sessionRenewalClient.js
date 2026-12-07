'use strict';

/**
 * Client-side checks for the SESSION_RENEW state machine. The real client module is loaded inside
 * a jsdom window so the actual js-cookie based cookie handling runs, including re-reading a cookie
 * that the embedding site updated after the module was created.
 *
 * Only in-memory, unacknowledged state is exercised here; no editor changeset export or replay is
 * implemented or expected from the renewal entry point.
 */

const assert = require('assert').strict;
const path = require('path');
const Module = require('module');

// The browser loads js-cookie through Etherpad's require-kernel, which resolves the explicit
// dist/ path directly. Node's package "exports" map forbids that subpath, so redirect just this
// one specifier to the package's CommonJS entry while running under jsdom.
const originalResolveFilename = Module._resolveFilename;
Module._resolveFilename = function (request, ...args) {
  if (request === 'js-cookie/dist/js.cookie') {
    return originalResolveFilename.call(this, 'js-cookie', ...args);
  }
  return originalResolveFilename.call(this, request, ...args);
};

const jsdom = require('jsdom');

const staticJsDir = path.join(__dirname, '..', '..', '..', 'static', 'js');

// Node.js >= 21 defines a read-only globalThis.navigator, so the jsdom globals have to be installed
// with defineProperty() instead of plain assignment.
const setGlobals = (win) => {
  for (const [name, value] of [
    ['window', win],
    ['document', win.document],
    ['navigator', win.navigator],
  ]) {
    Object.defineProperty(globalThis, name, {value, configurable: true, writable: true});
  }
};
const clearGlobals = () => {
  for (const name of ['window', 'document', 'navigator']) delete globalThis[name];
};

describe(__filename, function () {
  this.timeout(20000);
  let window;
  let Cookies;
  let createSessionRenewal;

  beforeEach(async function () {
    const dom = new jsdom.JSDOM('<!doctype html><html><body></body></html>', {
      url: 'http://localhost:9001/p/sessionRenewalClient',
    });
    window = dom.window;
    setGlobals(window);
    // Fresh module registry per test so pad_utils/js-cookie bind to this jsdom window.
    delete require.cache[require.resolve(path.join(staticJsDir, 'pad_session_renewal.js'))];
    delete require.cache[require.resolve(path.join(staticJsDir, 'pad_utils.js'))];
    ({Cookies} = require(path.join(staticJsDir, 'pad_utils.js')));
    ({createSessionRenewal} = require(path.join(staticJsDir, 'pad_session_renewal.js')));
  });

  afterEach(async function () {
    clearGlobals();
    window.close();
  });

  const fakeSocket = () => {
    const sent = [];
    return {
      sent,
      json: {
        send: (msg) => sent.push(msg),
      },
    };
  };

  it('re-reads the updated sessionID cookie for every renewal', async function () {
    const socket = fakeSocket();
    const renewal = createSessionRenewal(() => socket);
    Cookies.set('sessionID', 's.old');
    const p1 = renewal.renewSession();
    assert.equal(renewal.pending, 1);
    assert.equal(socket.sent[0].type, 'SESSION_RENEW');
    assert.equal(socket.sent[0].sessionID, 's.old');
    assert.notEqual(socket.sent[0].requestId, null);

    // The embedding site replaces the cookie (comma-separated, old and new side by side) before
    // the next call.
    Cookies.set('sessionID', 's.old,s.new');
    const p2 = renewal.renewSession();
    assert.equal(socket.sent[1].sessionID, 's.old,s.new');
    assert.notEqual(socket.sent[1].requestId, socket.sent[0].requestId);

    // First request was superseded; it must settle as an explicit failure.
    await assert.rejects(p1, /superseded/);
    const reply = {
      type: 'SESSION_RENEW_RESULT',
      requestId: socket.sent[1].requestId,
      accessStatus: 'grant',
      sessionID: 's.new',
    };
    assert.equal(renewal.handleMessage(reply), true);
    const grant = await p2;
    assert.equal(grant.accessStatus, 'grant');
    assert.equal(grant.sessionID, 's.new');
    assert.equal(renewal.pending, 0);
  });

  it('rejects when the server denies and keeps rejecting on duplicate replies', async function () {
    const socket = fakeSocket();
    const renewal = createSessionRenewal(() => socket);
    Cookies.set('sessionID', 's.expired');
    const p = renewal.renewSession();
    const {requestId} = socket.sent[0];
    const reply = {
      type: 'SESSION_RENEW_RESULT',
      requestId,
      accessStatus: 'deny',
      reason: 'noValidSession',
    };
    assert.equal(renewal.handleMessage(reply), true);
    await assert.rejects(p, /noValidSession/);
    // A duplicated reply for the same request is swallowed and cannot settle anything twice.
    assert.equal(renewal.handleMessage(reply), true);
    assert.equal(renewal.pending, 0);
  });

  it('ignores stale replies for requests it no longer tracks', async function () {
    const socket = fakeSocket();
    const renewal = createSessionRenewal(() => socket);
    Cookies.set('sessionID', 's.first,s.second');
    const p1 = renewal.renewSession();
    const firstId = socket.sent[0].requestId;
    const p2 = renewal.renewSession();
    const secondId = socket.sent[1].requestId;
    await assert.rejects(p1, /superseded/);

    // A late reply to the superseded first request must not resolve or reject anything.
    assert.equal(
        renewal.handleMessage({
          type: 'SESSION_RENEW_RESULT',
          requestId: firstId,
          accessStatus: 'grant',
        }),
        true);
    assert.equal(renewal.pending, 1);

    renewal.handleMessage({
      type: 'SESSION_RENEW_RESULT',
      requestId: secondId,
      accessStatus: 'deny',
      reason: 'error',
    });
    await assert.rejects(p2, /error/);
    assert.equal(renewal.pending, 0);
  });

  it('fails every outstanding renewal when the connection is lost', async function () {
    const socket = fakeSocket();
    const renewal = createSessionRenewal(() => socket);
    Cookies.set('sessionID', 's.alive');
    const p = renewal.renewSession();
    renewal.failAll(new Error('pad.renewSession(): disconnected before the server answered'));
    await assert.rejects(p, /disconnected/);
    assert.equal(renewal.pending, 0);
    // Even a later, otherwise valid reply is a no-op after the failure.
    renewal.handleMessage({
      type: 'SESSION_RENEW_RESULT',
      requestId: socket.sent[0].requestId,
      accessStatus: 'grant',
    });
    assert.equal(renewal.pending, 0);
  });

  it('fails immediately with no socket and leaves unrelated messages alone', async function () {
    const renewal = createSessionRenewal(() => null);
    await assert.rejects(renewal.renewSession(), /not connected/);
    const unrelated = {type: 'COLLABROOM', data: {type: 'NEW_CHANGES'}};
    assert.equal(renewal.handleMessage(unrelated), false);
  });

  describe('real pad.js module', function () {
    it('exposes renewSession() and rejects before the first handshake', async function () {
      const html = '<!doctype html><html><body><div id="colorpicker"></div></body></html>';
      const dom = new jsdom.JSDOM(html, {
        url: 'http://localhost:9001/p/realPadModule',
        pretendToBeVisual: true,
      });
      setGlobals(dom.window);
      // The vendored jQuery UMD wrapper needs these globals for farbtastic/gritter at require time.
      const jQuery = require(path.join(staticJsDir, 'vendors', 'jquery.js'));
      const define = (name, value) => Object.defineProperty(
          globalThis, name, {value, configurable: true, writable: true});
      define('jQuery', jQuery);
      define('$', jQuery);
      dom.window.jQuery = jQuery;
      dom.window.$ = jQuery;
      try {
        // Load the actual client entry point, not a test double.
        const {pad} = require(path.join(staticJsDir, 'pad.js'));
        assert.equal(typeof pad.renewSession, 'function');
        // handshake() has not run, so there is no socket/renewal helper yet.
        await assert.rejects(pad.renewSession(), /not connected/);
      } finally {
        delete globalThis.jQuery;
        delete globalThis.$;
        clearGlobals();
        dom.window.close();
      }
    });
  });
});
