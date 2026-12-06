/**
 * Copyright (c) 2026 The xterm.js authors. All rights reserved.
 * @license MIT
 *
 * Directly runnable checks for Terminal.registerPasteHandler:
 *   node test/paste-approval.mjs
 *
 * These drive a real browser Terminal build (lib/xterm.mjs) inside jsdom. jsdom only lacks a
 * handful of browser APIs, so the environment is patched with the smallest possible shims:
 * - OffscreenCanvas font measuring (jsdom has no text metrics implementation)
 * - window.matchMedia (used by the device-pixel-ratio monitor)
 * requestAnimationFrame is provided by jsdom's pretendToBeVisual option.
 * Nothing in the terminal's input or sending logic is replaced.
 */

import assert from 'node:assert/strict';
import test from 'node:test';
import { JSDOM, VirtualConsole } from 'jsdom';

const BRACKET_START = '\x1b[200~';
const BRACKET_END = '\x1b[201~';

/** A promise whose settlement can be driven by hand, so approvals finish in any chosen order. */
function deferred() {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

/**
 * A handler that hands every paste its own fresh deferred, exposed in arrival order. This lets a
 * single registration serve several pastes that are approved independently.
 */
function manualHandler() {
  const pending = [];
  const handler = () => {
    const approval = deferred();
    pending.push(approval);
    return approval.promise;
  };
  return { handler, pending };
}

const tick = (ms = 2) => new Promise(resolve => setTimeout(resolve, ms));

function createHarness(t) {
  // Keep jsdom's "canvas.getContext not implemented" notice out of the test output; every other
  // virtual-console error remains visible.
  const virtualConsole = new VirtualConsole();
  virtualConsole.on('error', error => {
    if (!/HTMLCanvasElement/.test(String(error && error.message))) {
      console.error(error);
    }
  });

  const dom = new JSDOM('<!DOCTYPE html><body><div id="host"></div></body>', {
    runScripts: 'outside-only',
    pretendToBeVisual: true,
    virtualConsole
  });
  const window = dom.window;

  // Font measurement shim: the only jsdom-missing capability the terminal actually depends on.
  class FakeOffscreenCanvas {
    constructor(width, height) {
      this.width = width;
      this.height = height;
    }
    getContext() {
      return {
        measureText(text) {
          return { width: String(text).length * 8, fontBoundingBoxAscent: 12, fontBoundingBoxDescent: 4 };
        }
      };
    }
  }
  window.OffscreenCanvas = FakeOffscreenCanvas;
  // jsdom does not implement media queries; the dpr monitor only needs a no-op match result.
  window.matchMedia = () => ({
    matches: false,
    media: '',
    onchange: null,
    addListener() {},
    removeListener() {},
    addEventListener() {},
    removeEventListener() {},
    dispatchEvent() { return false; }
  });

  globalThis.window = window;
  globalThis.document = window.document;
  globalThis.Document = window.Document;
  globalThis.OffscreenCanvas = FakeOffscreenCanvas;

  // Close the window (and its animation-frame/timer handles) so the Node process can exit.
  t.after(() => window.close());
  return dom;
}

async function createTerminal(t, options = {}) {
  const dom = createHarness(t);
  const { Terminal } = await import('../lib/xterm.mjs');
  const term = new Terminal({ cols: 20, rows: 5, documentOverride: dom.window.document, ...options });
  term.open(dom.window.document.getElementById('host'));
  t.after(() => term.dispose());
  const data = [];
  const binary = [];
  term.onData(d => data.push(d));
  term.onBinary(d => binary.push(d));
  const write = (payload) => new Promise(resolve => term.write(payload, resolve));
  return { term, window: dom.window, data, binary, write, tick };
}

/** Dispatches a DOM paste event (jsdom has no ClipboardEvent constructor). */
function dispatchDomPaste(window, target, text) {
  const event = new window.Event('paste', { bubbles: true, cancelable: true });
  Object.defineProperty(event, 'clipboardData', {
    value: { getData: type => (type === 'text/plain' ? text : '') }
  });
  target.dispatchEvent(event);
}

/** Runs an IME composition through the terminal's real composition event handlers. */
async function commitComposition(term, window, text) {
  term.textarea.dispatchEvent(new window.CompositionEvent('compositionstart'));
  term.textarea.dispatchEvent(new window.CompositionEvent('compositionupdate', { data: text }));
  term.textarea.value = text;
  term.textarea.dispatchEvent(new window.CompositionEvent('compositionend'));
  await tick();
}

test('without a handler, paste() keeps the original synchronous behavior', async t => {
  const { term, data, tick } = await createTerminal(t);
  term.paste('a\nb');
  assert.deepEqual(data, ['a\rb']);
  assert.equal(term.textarea.value, '');

  await new Promise(resolve => term.write('\x1b[?2004h', resolve));
  term.paste('c');
  assert.deepEqual(data, ['a\rb', `${BRACKET_START}c${BRACKET_END}`]);
  await tick();
});

test('a single handler may be registered at a time and re-registered after disposal', async t => {
  const { term } = await createTerminal(t);
  const registration = term.registerPasteHandler(() => null);
  assert.throws(() => term.registerPasteHandler(() => null), /already registered/);
  registration.dispose();
  const second = term.registerPasteHandler(() => null);
  assert.throws(() => term.registerPasteHandler(() => null), /already registered/);
  second.dispose();
});

test('synchronous handler results: replacement, null and thrown errors', async t => {
  const { term, data, tick } = await createTerminal(t);
  const seen = [];
  term.registerPasteHandler((text, signal) => {
    seen.push({ text, aborted: signal.aborted });
    if (text === 'cancel') return null;
    if (text === 'boom') throw new Error('sync failure');
    return `[${text}]`;
  });
  term.paste('keep');
  term.paste('cancel');
  term.paste('boom');
  await tick();
  assert.deepEqual(data, ['[keep]']);
  assert.deepEqual(seen.map(e => e.text), ['keep', 'cancel', 'boom']);
  assert.deepEqual(seen.map(e => e.aborted), [false, false, false]);
});

test('an async rejection is treated as a cancellation', async t => {
  const { term, data, tick } = await createTerminal(t);
  term.registerPasteHandler(text => (text === 'bad' ? Promise.reject(new Error('nope')) : Promise.resolve(text)));
  term.paste('bad');
  term.paste('good');
  await tick();
  assert.deepEqual(data, ['good']);
});

test('out-of-order approvals still send in arrival order and a cancelled paste leaves a skippable slot', async t => {
  const { term, data, tick } = await createTerminal(t);
  const calls = [];
  const approvalA = deferred();
  const approvalB = deferred();
  term.registerPasteHandler(text => {
    calls.push(text);
    if (text === 'A') return approvalA.promise;
    if (text === 'B') return approvalB.promise;
    return text;
  });

  // The exact scenario from the requirements: paste A, type x, paste B, press enter.
  term.paste('A');
  term.input('x', true);
  term.paste('B');
  term.input('\r', true);

  // Both handlers are invoked immediately even though nothing has been approved yet.
  assert.deepEqual(calls, ['A', 'B']);
  await tick();
  assert.deepEqual(data, []);

  // B finishes first but must not overtake A.
  approvalB.resolve('B');
  await tick();
  assert.deepEqual(data, []);

  // A is cancelled: its slot is skipped, then x, B and the enter arrive in order.
  approvalA.resolve(null);
  await tick();
  assert.deepEqual(data, ['x', 'B', '\r']);
});

test('DOM paste events go through the handler and interleave with typed input in order', async t => {
  const { term, window, data, tick } = await createTerminal(t);
  const approvalA = deferred();
  const approvalB = deferred();
  term.registerPasteHandler(text => {
    if (text === 'dom-A') return approvalA.promise;
    if (text === 'dom-B') return approvalB.promise;
    return text;
  });

  dispatchDomPaste(window, term.textarea, 'dom-A');
  term.input('typed', true);
  dispatchDomPaste(window, term.element, 'dom-B');
  await tick();
  assert.deepEqual(data, []);

  approvalB.resolve('B-ok');
  await tick();
  assert.deepEqual(data, []);

  approvalA.resolve('A-ok');
  await tick();
  assert.deepEqual(data, ['A-ok', 'typed', 'B-ok']);
});

test('IME composition commits keep their actual position behind pending pastes', async t => {
  const { term, window, data, tick } = await createTerminal(t);
  const approval = deferred();
  term.registerPasteHandler(text => approval.promise);
  term.paste('P');
  await commitComposition(term, window, 'あ');
  term.input('z', true);
  await tick();
  assert.deepEqual(data, []);

  approval.resolve('P-ok');
  await tick();
  assert.deepEqual(data, ['P-ok', 'あ', 'z']);
});

test('protocol replies, focus reports and binary mouse events are not blocked by a pending paste', async t => {
  const { term, window, data, binary, write, tick } = await createTerminal(t);
  const approval = deferred();
  term.registerPasteHandler(() => approval.promise);
  term.paste('waiting');

  // Device status query (CSI 5 n) answers immediately.
  await write('\x1b[5n');
  assert.deepEqual(data, ['\x1b[0n']);

  // Focus reports (DEC 1004) are immediate too.
  await write('\x1b[?1004h');
  term.blur();
  term.focus();
  await tick();
  assert.deepEqual(data, ['\x1b[0n', '\x1b[O', '\x1b[I']);

  // Binary mouse tracking (DEC 1000) keeps going out via onBinary while the paste waits.
  await write('\x1b[?1000h');
  term.element.dispatchEvent(new window.MouseEvent('mousedown', { bubbles: true, clientX: 35, clientY: 25, button: 0 }));
  await tick();
  assert.equal(binary.length, 1);
  assert.match(binary[0], /^\x1b\[M/);
  assert.deepEqual(data, ['\x1b[0n', '\x1b[O', '\x1b[I']);

  approval.resolve('waiting');
  await tick();
  assert.deepEqual(data, ['\x1b[0n', '\x1b[O', '\x1b[I', 'waiting']);
});

test('newline normalization, ESC sanitization and bracketed wrapping use the modes at actual send time', async t => {
  const { term, data, write, tick } = await createTerminal(t);
  const cases = [];
  const manual = manualHandler();

  // The handler always sees the raw, unprocessed paste text.
  term.registerPasteHandler((raw, signal) => {
    cases.push({ raw, aborted: signal.aborted });
    return manual.handler(raw, signal);
  });

  term.paste('l1\nl2\x1b[201~');
  assert.equal(cases[0].raw, 'l1\nl2\x1b[201~');

  // Bracketed mode is enabled while the approval is still pending.
  await write('\x1b[?2004h');
  manual.pending[0].resolve('l1\nl2\x1b[201~');
  await tick();
  const expected1 = `${BRACKET_START}l1\rl2␛[201~${BRACKET_END}`;
  assert.deepEqual(data, [expected1]);
  await write('\x1b[?2004l');

  // ignoreBracketedPasteMode, also flipped during the wait, suppresses the wrapping.
  term.paste('p2');
  await write('\x1b[?2004h');
  term.options.ignoreBracketedPasteMode = true;
  manual.pending[1].resolve('p2');
  await tick();
  assert.deepEqual(data, [expected1, 'p2']);
  term.options.ignoreBracketedPasteMode = false;
  await write('\x1b[?2004l');

  // With the mode off at send time there is no wrapping even though it was on at queue time.
  await write('\x1b[?2004h');
  term.paste('p3');
  await write('\x1b[?2004l');
  manual.pending[2].resolve('p3');
  await tick();
  assert.deepEqual(data, [expected1, 'p2', 'p3']);
});

test('cancelled pastes produce no input side effects, sent pastes do', async t => {
  const { term, data, write, tick } = await createTerminal(t);
  await write('line\r\n'.repeat(20));
  term.select(0, 0, 3);
  assert.equal(term.hasSelection(), true);

  const manual = manualHandler();
  term.registerPasteHandler(manual.handler);
  term.paste('blocked');
  await tick();
  // Nothing was sent, so the selection survives and the textarea is untouched.
  assert.equal(term.hasSelection(), true);
  assert.equal(term.textarea.value, '');

  manual.pending[0].resolve(null);
  await tick();
  assert.deepEqual(data, []);
  assert.equal(term.hasSelection(), true);

  term.paste('allowed');
  manual.pending[1].resolve('allowed');
  await tick();
  assert.deepEqual(data, ['allowed']);
  assert.equal(term.hasSelection(), false);
  assert.equal(term.textarea.value, '');
});

test('disposing the registration aborts unsent pastes (including resolved-but-blocked ones) and keeps later text moving', async t => {
  const { term, data, tick } = await createTerminal(t);
  const signals = [];
  const approval = deferred();
  const registration = term.registerPasteHandler((text, signal) => {
    signals.push(signal);
    if (text === 'pending') return approval.promise;
    return 'already-resolved';
  });

  term.paste('pending');
  term.input('typed-after', true);
  term.paste('ready'); // resolves synchronously but is blocked behind "pending"
  await tick();
  assert.deepEqual(data, []);

  registration.dispose();
  assert.deepEqual(signals.map(s => s.aborted), [true, true]);
  await tick();
  // Both pastes are dropped; the ordinary text keeps its position and is still delivered.
  assert.deepEqual(data, ['typed-after']);

  // A late completion of the aborted approval must never reach the terminal.
  approval.resolve('late');
  await tick();
  assert.deepEqual(data, ['typed-after']);
});

test('reset() discards all queued input, aborts approvals and isolates the new session', async t => {
  const { term, data, tick } = await createTerminal(t);
  const signals = [];
  const manual = manualHandler();
  const registration = term.registerPasteHandler((text, signal) => {
    signals.push(signal);
    return manual.handler(text, signal);
  });
  term.paste('gone');
  term.input('queued', true);
  await tick();

  term.reset();
  assert.deepEqual(signals.map(s => s.aborted), [true]);
  manual.pending[0].resolve('late');
  await tick();
  assert.deepEqual(data, []);

  // The registration survives reset and applies to pastes in the new session.
  term.paste('fresh');
  manual.pending[1].resolve('fresh-ok');
  await tick();
  assert.deepEqual(data, ['fresh-ok']);
  registration.dispose();
});

test('dispose() terminates pending approvals and ignores late completions', async t => {
  const { term, data, tick } = await createTerminal(t);
  const signals = [];
  const approval = deferred();
  term.registerPasteHandler((text, signal) => {
    signals.push(signal);
    return approval.promise;
  });
  term.paste('never-sent');
  await tick();
  term.dispose();
  assert.deepEqual(signals.map(s => s.aborted), [true]);

  approval.resolve('too-late');
  await tick();
  assert.deepEqual(data, []);
});

test('reentrant paste, registration disposal and reset from callbacks do not duplicate or stall input', async t => {
  const { term, data, tick } = await createTerminal(t);

  // Pasting again from inside onData appends behind the current entry and keeps order.
  const registration = term.registerPasteHandler(text => Promise.resolve(`<${text}>`));
  term.onData(chunk => {
    if (chunk === '<first>') {
      term.paste('nested');
      term.input('tail', true);
    }
  });
  term.paste('first');
  await tick();
  assert.deepEqual(data, ['<first>', '<nested>', 'tail']);
  registration.dispose();

  // reset() from inside onData drops everything queued behind the triggering input.
  const approval = deferred();
  const registration2 = term.registerPasteHandler(() => approval.promise);
  term.paste('Z');
  term.input('reset-trigger', true);
  term.paste('after');
  term.onData(chunk => {
    if (chunk === 'reset-trigger') {
      term.reset();
    }
  });
  approval.resolve('Z-ok');
  await tick();
  assert.deepEqual(data, ['<first>', '<nested>', 'tail', 'Z-ok', 'reset-trigger']);

  // The terminal still accepts input after the reentrant reset.
  term.input('alive', true);
  await tick();
  assert.deepEqual(data, ['<first>', '<nested>', 'tail', 'Z-ok', 'reset-trigger', 'alive']);
  registration2.dispose();
});

test('input(data, false) bypasses the approval gate and is sent immediately', async t => {
  const { term, data, tick } = await createTerminal(t);
  const approval = deferred();
  term.registerPasteHandler(() => approval.promise);
  term.paste('P');
  term.input('programmatic', false);
  await tick();
  assert.deepEqual(data, ['programmatic']);

  approval.resolve('P');
  await tick();
  assert.deepEqual(data, ['programmatic', 'P']);
});

test('pasting, disposing the registration or resetting from inside callbacks stays consistent', async t => {
  const { term, data, tick } = await createTerminal(t);

  // Pasting again from inside the handler queues the nested paste behind the current one.
  const nested = deferred();
  let firstHandled = false;
  const registration = term.registerPasteHandler(text => {
    if (text === 'first') {
      firstHandled = true;
      term.paste('nested');
      return Promise.resolve('FIRST');
    }
    return nested.promise;
  });
  term.paste('first');
  await tick();
  assert.equal(firstHandled, true);
  assert.deepEqual(data, ['FIRST']);
  nested.resolve('NESTED');
  await tick();
  assert.deepEqual(data, ['FIRST', 'NESTED']);
  registration.dispose();

  // Disposing the registration from inside an onData callback must not stall or double-send.
  const manual = manualHandler();
  const registration2 = term.registerPasteHandler(manual.handler);
  term.paste('one');
  term.paste('two');
  term.onData(chunk => {
    if (chunk === 'one') {
      registration2.dispose();
    }
  });
  manual.pending[0].resolve('one');
  await tick();
  assert.deepEqual(data, ['FIRST', 'NESTED', 'one']);
  // "two" was aborted when the registration was disposed inside the onData callback.
  manual.pending[1].resolve('two-late');
  await tick();
  assert.deepEqual(data, ['FIRST', 'NESTED', 'one']);

  // reset() inside the handler invalidates the current paste immediately; later input is a new
  // session and works normally.
  const manual2 = manualHandler();
  const registration3 = term.registerPasteHandler((text, signal) => {
    if (text === 'reset-me') {
      term.reset();
    }
    return manual2.handler(text, signal);
  });
  term.paste('reset-me');
  await tick();
  assert.deepEqual(data, ['FIRST', 'NESTED', 'one']);
  manual2.pending[0].resolve('reset-me-late');
  await tick();
  // The reset paste is gone; its late approval cannot re-enter the new session.
  assert.deepEqual(data, ['FIRST', 'NESTED', 'one']);
  // After reset the gate is empty so ordinary input is delivered straight away.
  term.input('alive', true);
  await tick();
  assert.deepEqual(data, ['FIRST', 'NESTED', 'one', 'alive']);
  registration3.dispose();
});

test('disableStdin drops pastes and input without invoking the handler or queueing anything', async t => {
  const { term, data, tick } = await createTerminal(t, { disableStdin: true });
  const calls = [];
  term.registerPasteHandler(text => {
    calls.push(text);
    return text;
  });
  term.paste('ignored');
  term.input('also-ignored', true);
  await tick();
  assert.deepEqual(calls, []);
  assert.deepEqual(data, []);
});

test('registration and paste work before the terminal is opened', async t => {  const dom = createHarness(t);
  const { Terminal } = await import('../lib/xterm.mjs');
  const term = new Terminal({ cols: 20, rows: 5, documentOverride: dom.window.document });
  const approval = deferred();
  const registration = term.registerPasteHandler(() => approval.promise);
  term.paste('pre-open');
  term.open(dom.window.document.getElementById('host'));
  t.after(() => term.dispose());

  const data = [];
  term.onData(d => data.push(d));
  await tick();
  assert.deepEqual(data, []);
  approval.resolve('pre-open-ok');
  await tick();
  assert.deepEqual(data, ['pre-open-ok']);
  registration.dispose();
  term.dispose();
});
