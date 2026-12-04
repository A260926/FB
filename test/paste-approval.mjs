/**
 * Copyright (c) 2026 The xterm.js authors. All rights reserved.
 * @license MIT
 *
 * Directly runnable checks for paste approval (`Terminal.registerPasteHandler`).
 *
 * The checks run a real browser `Terminal` instance inside jsdom (the same jsdom
 * already used by the repository's unit tests), so the DOM `paste` event,
 * composition/IME input and the actual send path are exercised end to end. A
 * small font-measurement shim is installed because jsdom implements neither
 * layout nor a 2D canvas; input and data-sending logic are untouched.
 *
 * Run with:
 *   node bin/esbuild.mjs && node test/paste-approval.mjs
 */
import assert from 'node:assert/strict';
import { JSDOM } from 'jsdom';

/**
 * Sets up a minimal jsdom browsing context good enough to open a real Terminal,
 * adding only the font measurement (offsetWidth/offsetHeight and 2D canvas
 * metrics) that jsdom lacks.
 */
function setupDom() {
  const dom = new JSDOM(
    '<!doctype html><html><body><div id="terminal"></div></body></html>',
    { pretendToBeVisual: true, url: 'http://localhost/' }
  );
  const window = dom.window;
  const document = window.document;

  globalThis.window = window;
  globalThis.document = document;
  Object.defineProperty(globalThis, 'navigator', { value: window.navigator, configurable: true });
  globalThis.self = window;
  for (const key of [
    'HTMLElement', 'HTMLTextAreaElement', 'Event', 'CustomEvent', 'KeyboardEvent',
    'InputEvent', 'CompositionEvent', 'FocusEvent', 'MouseEvent', 'Document', 'Node',
    'getComputedStyle', 'MutationObserver', 'DOMException', 'AbortController'
  ]) {
    if (window[key] !== undefined) {
      globalThis[key] = window[key];
    }
  }

  // jsdom has no layout engine and no 2D canvas. Provide just enough font
  // measurement for CharSizeService and the DOM renderer to initialize.
  const fontSizeOf = el => {
    const parsed = parseFloat(el?.style?.fontSize ?? '');
    return Number.isFinite(parsed) && parsed > 0 ? parsed : 15;
  };
  Object.defineProperty(window.HTMLElement.prototype, 'offsetWidth', {
    configurable: true,
    get() {
      const text = typeof this.textContent === 'string' ? this.textContent : 'W';
      return Math.max(1, Math.round(fontSizeOf(this) * 0.6 * (text.length || 1)));
    }
  });
  Object.defineProperty(window.HTMLElement.prototype, 'offsetHeight', {
    configurable: true,
    get() {
      return Math.max(1, Math.ceil(fontSizeOf(this) * 1.2));
    }
  });
  window.HTMLElement.prototype.getBoundingClientRect = function () {
    return { x: 0, y: 0, left: 0, top: 0, right: 800, bottom: 400, width: 800, height: 400 };
  };
  const context2d = {
    font: '15px monospace',
    fillStyle: '#000000',
    globalCompositeOperation: 'copy',
    measureText(text) {
      const size = parseFloat(this.font) || 15;
      return {
        width: size * 0.6 * text.length,
        fontBoundingBoxAscent: size * 0.8,
        fontBoundingBoxDescent: size * 0.2
      };
    },
    createLinearGradient() {
      return { addColorStop() { /* noop */ } };
    },
    fillRect() { /* noop */ },
    getImageData() {
      return { data: [0, 0, 0, 255] };
    }
  };
  window.HTMLCanvasElement.prototype.getContext = () => context2d;

  // jsdom does not implement matchMedia, which the DPR monitor uses.
  window.devicePixelRatio = 1;
  window.matchMedia = () => ({
    matches: false,
    media: '',
    onchange: null,
    addListener() { /* noop */ },
    removeListener() { /* noop */ },
    addEventListener() { /* noop */ },
    removeEventListener() { /* noop */ },
    dispatchEvent() { return false; }
  });

  return { window, document };
}

const { window, document } = setupDom();
const { Terminal } = await import('../lib/xterm.mjs');

function createTerminal(options = {}) {
  const term = new Terminal({ cols: 80, rows: 24, allowProposedApi: true, ...options });
  const outgoing = [];
  term.onData(data => outgoing.push(data));
  term.open(document.getElementById('terminal'));
  return {
    term,
    outgoing,
    /** Waits until queued promise callbacks and zero-delay timers have run. */
    flush: () => new Promise(resolve => setTimeout(resolve, 0))
  };
}

/**
 * A handler that returns a manually completed Promise. Each call is exposed so
 * the test can pick the completion order deliberately.
 */
class ManualPastes {
  constructor() {
    this.calls = [];
    this.handler = (text, signal) => {
      return new Promise((resolve, reject) => {
        this.calls.push({ text, signal, resolve, reject });
      });
    };
  }
  get latest() {
    return this.calls[this.calls.length - 1];
  }
}

/** Dispatches a real DOM `paste` event carrying plain clipboard text. */
function dispatchPaste(term, text) {
  const event = new window.Event('paste', { bubbles: true, cancelable: true });
  Object.defineProperty(event, 'clipboardData', {
    value: { getData: type => type === 'text/plain' ? text : '' }
  });
  term.textarea.dispatchEvent(event);
  return event;
}

/** Types text through the real textarea `input` event used for IME input. */
function typeViaInputEvent(term, text) {
  term.textarea.dispatchEvent(new window.InputEvent('input', {
    data: text,
    inputType: 'insertText',
    composed: true,
    bubbles: true,
    cancelable: true
  }));
}

/**
 * Commits text through compositionstart/compositionupdate/compositionend, the
 * path used by IMEs.
 */
function commitComposition(term, text) {
  const textarea = term.textarea;
  textarea.value = '';
  textarea.dispatchEvent(new window.CompositionEvent('compositionstart'));
  textarea.value = text;
  textarea.dispatchEvent(new window.CompositionEvent('compositionupdate', { data: text }));
  textarea.dispatchEvent(new window.CompositionEvent('compositionend', { data: text }));
}

/** Presses Enter through the real keydown handler. */
function pressEnter(term) {
  term.textarea.dispatchEvent(new window.KeyboardEvent('keydown', {
    key: 'Enter', keyCode: 13, which: 13, bubbles: true, cancelable: true
  }));
}

const tests = [];
function test(name, run) {
  tests.push({ name, run });
}

// ---------------------------------------------------------------------------
// Registration semantics
// ---------------------------------------------------------------------------
test('registerPasteHandler: single registration, dispose allows re-registration', async () => {
  const { term } = createTerminal();
  const first = term.registerPasteHandler(() => null);
  assert.throws(() => term.registerPasteHandler(() => null), /already registered/);
  first.dispose();
  const second = term.registerPasteHandler(() => null);
  assert.equal(typeof second.dispose, 'function');
  second.dispose();
});

test('registerPasteHandler: no handler keeps the original synchronous paste behavior', async () => {
  const { term, outgoing } = createTerminal();
  term.paste('a\r\nb');
  assert.deepEqual(outgoing, ['a\rb']);
});

// ---------------------------------------------------------------------------
// Ordering
// ---------------------------------------------------------------------------
test('ordering: out-of-order completion still sends in arrival order', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.paste('A');
  typeViaInputEvent(term, 'x');
  term.paste('B');
  pressEnter(term);
  await flush();

  assert.equal(pastes.calls.length, 2, 'both pastes reach the handler immediately');
  assert.equal(outgoing.length, 0, 'nothing is sent while both approvals are pending');

  // B completes first but must wait for A, which arrived before it.
  pastes.calls[1].resolve('B');
  await flush();
  assert.deepEqual(outgoing, [], 'B cannot overtake A');

  // A is cancelled. The remaining text then drains in arrival order.
  pastes.calls[0].resolve(null);
  await flush();
  assert.deepEqual(outgoing, ['x', 'B', '\r']);
});

test('ordering: cancelled paste leaves only a skippable slot', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.paste('cancelled');
  typeViaInputEvent(term, 'x');
  await flush();
  pastes.latest.resolve(null);
  await flush();
  assert.deepEqual(outgoing, ['x']);
});

test('ordering: handler throwing or rejecting is treated as cancellation', async () => {
  const { term, outgoing, flush } = createTerminal();
  let mode = 'throw';
  term.registerPasteHandler(() => {
    if (mode === 'throw') {
      throw new Error('nope');
    }
    return Promise.reject(new Error('nope'));
  });

  term.paste('sync-throw');
  typeViaInputEvent(term, 'x');
  await flush();
  assert.deepEqual(outgoing, ['x']);

  mode = 'reject';
  term.paste('async-reject');
  typeViaInputEvent(term, 'y');
  await flush();
  assert.deepEqual(outgoing, ['x', 'y']);
});

test('ordering: input(data, true) keeps its arrival position relative to pastes', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.paste('A');
  term.input('x', true);
  term.paste('B');
  term.input('\r', true);
  await flush();
  assert.equal(outgoing.length, 0);

  pastes.calls[1].resolve('B');
  await flush();
  assert.deepEqual(outgoing, []);

  pastes.calls[0].resolve(null);
  await flush();
  assert.deepEqual(outgoing, ['x', 'B', '\r']);
});

test('ordering: input(data, false) is sent immediately without transformations', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.paste('A');
  // Explicit non-user input is not queued behind the paste and passes through
  // untouched (no line-ending normalization).
  term.input('z\r\nq', false);
  assert.deepEqual(outgoing, ['z\r\nq']);

  pastes.latest.resolve(null);
  await flush();
  assert.deepEqual(outgoing, ['z\r\nq']);
});

// ---------------------------------------------------------------------------
// Immediate channels
// ---------------------------------------------------------------------------
test('immediacy: protocol replies pass through a pending approval', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.paste('A');
  // CSI 6 n - Device Status Report; the terminal replies immediately.
  term.write('\x1b[6n');
  await flush();
  const reply = outgoing.find(data => data.endsWith('R'));
  assert.ok(reply, 'device status report reply is not blocked');
  assert.ok(!outgoing.includes('A'), 'paste is still pending');

  pastes.latest.resolve(null);
  await flush();
  assert.ok(outgoing.includes(reply), 'reply remains sent');
});

test('immediacy: focus reports pass through a pending approval', async () => {
  const { term, outgoing, flush } = createTerminal();
  term.write('\x1b[?1004h');
  await flush();

  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);
  term.paste('A');

  term.textarea.dispatchEvent(new window.FocusEvent('focus'));
  term.textarea.dispatchEvent(new window.FocusEvent('blur'));
  await flush();
  assert.ok(!outgoing.includes('A'), 'paste content is still pending');
  // Focus reports (CSI I / CSI O) are not held behind the approval.
  assert.ok(outgoing.some(data => data === '\x1b[I' || data === '\x1b[O'), 'focus report is immediate');

  pastes.latest.resolve(null);
  await flush();
});

test('immediacy: binary mouse events pass through a pending approval', async () => {
  const { term, flush } = createTerminal();
  const binary = [];
  term.onBinary(data => binary.push(data));
  const pastes = new ManualPastes();

  // Enable VT200 mouse tracking; the default encoding is binary.
  term.write('\x1b[?1000h');
  await flush();
  term.registerPasteHandler(pastes.handler);
  term.paste('A');

  term.element.dispatchEvent(new window.MouseEvent('mousedown', {
    button: 0, bubbles: true, cancelable: true, clientX: 30, clientY: 30
  }));
  await flush();
  assert.equal(binary.length, 1, 'binary mouse report is sent while paste is pending');

  pastes.latest.resolve(null);
  await flush();
});

// ---------------------------------------------------------------------------
// Send-time transformations
// ---------------------------------------------------------------------------
test('transformations: bracketed paste wraps at send time, not approval time', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.paste('foo');
  await flush();
  // Mode changes while the approval is pending.
  term.write('\x1b[?2004h');
  await flush();
  assert.deepEqual(outgoing, []);

  pastes.latest.resolve('foo');
  await flush();
  assert.deepEqual(outgoing, ['\x1b[200~foo\x1b[201~']);
});

test('transformations: ignoreBracketedPasteMode is honored at send time', async () => {
  const { term, outgoing, flush } = createTerminal({ ignoreBracketedPasteMode: true });
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.write('\x1b[?2004h');
  await flush();
  term.paste('foo');
  pastes.latest.resolve('foo');
  await flush();
  assert.deepEqual(outgoing, ['foo']);
});

test('transformations: line endings are normalized at send time', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.paste('a\r\nb\nc');
  pastes.latest.resolve('a\r\nb\nc');
  await flush();
  assert.deepEqual(outgoing, ['a\rb\rc']);
});

// ---------------------------------------------------------------------------
// DOM paste event
// ---------------------------------------------------------------------------
test('dom paste: the textarea paste event goes through the handler', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  const event = dispatchPaste(term, 'from clipboard');
  assert.equal(pastes.calls.length, 1);
  assert.equal(pastes.calls[0].text, 'from clipboard');
  assert.equal(event.defaultPrevented, true, 'default insertion is prevented while approval is pending');
  assert.equal(term.textarea.value, '', 'the clipboard text does not leak into the textarea');

  pastes.latest.resolve('approved');
  await flush();
  assert.deepEqual(outgoing, ['approved']);
});

test('dom paste: no handler keeps the original synchronous DOM behavior', async () => {
  const { term, outgoing } = createTerminal();
  const event = dispatchPaste(term, 'raw');
  assert.equal(event.defaultPrevented, false, 'default is not prevented without a handler');
  assert.deepEqual(outgoing, ['raw']);
});

// ---------------------------------------------------------------------------
// Composition input
// ---------------------------------------------------------------------------
test('composition: committed IME text keeps its arrival position', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.paste('A');
  commitComposition(term, 'あ');
  // The commit is delivered on the composition's own timer; let it arrive at
  // its real position before typing/pasting anything else.
  await flush();
  term.paste('B');
  pressEnter(term);
  await flush();

  assert.equal(outgoing.length, 0, 'composition commit is blocked behind A');
  pastes.calls[1].resolve('B');
  await flush();
  assert.deepEqual(outgoing, []);

  pastes.calls[0].resolve(null);
  await flush();
  assert.deepEqual(outgoing, ['あ', 'B', '\r']);
});

// ---------------------------------------------------------------------------
// Cancellation and lifecycle
// ---------------------------------------------------------------------------
test('dispose: aborts pending approvals and later text still drains', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  const registration = term.registerPasteHandler(pastes.handler);

  term.paste('A');
  typeViaInputEvent(term, 'x');
  const signal = pastes.latest.signal;

  registration.dispose();
  assert.equal(signal.aborted, true, 'pending paste signal is aborted');
  await flush();
  assert.deepEqual(outgoing, ['x'], 'text queued behind the paste still goes out');

  // A late completion must not send anything.
  pastes.latest.resolve('late');
  await flush();
  assert.deepEqual(outgoing, ['x']);
});

test('dispose: an approved-but-blocked paste is also cancelled', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  const registration = term.registerPasteHandler(pastes.handler);

  term.paste('A');
  term.paste('B');
  typeViaInputEvent(term, 'x');
  await flush();
  // B completes while blocked behind A.
  pastes.calls[1].resolve('B');
  await flush();
  assert.deepEqual(outgoing, [], 'B waits for A');

  registration.dispose();
  assert.equal(pastes.calls[0].signal.aborted, true);
  assert.equal(pastes.calls[1].signal.aborted, true);
  await flush();
  assert.deepEqual(outgoing, ['x'], 'text behind the cancelled pastes still drains');
});

test('reset: discards pending text and aborts old approvals', async () => {
  const { term, outgoing, flush } = createTerminal();
  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);

  term.paste('A');
  typeViaInputEvent(term, 'x');
  const signal = pastes.latest.signal;
  term.reset();
  assert.equal(signal.aborted, true);

  pastes.latest.resolve('late');
  await flush();
  assert.deepEqual(outgoing, [], 'late completion does not enter the reset session');
});

test('reset: late results do not affect a new registration', async () => {
  const { term, outgoing, flush } = createTerminal();
  const oldPastes = new ManualPastes();
  const registration = term.registerPasteHandler(oldPastes.handler);
  term.paste('old');
  term.reset();
  registration.dispose();

  const newPastes = new ManualPastes();
  term.registerPasteHandler(newPastes.handler);
  term.paste('new');
  oldPastes.latest.resolve('old');
  await flush();
  newPastes.latest.resolve('new');
  await flush();
  assert.deepEqual(outgoing, ['new']);
});

// ---------------------------------------------------------------------------
// Reentrancy
// ---------------------------------------------------------------------------
test('reentrancy: pasting from inside the handler preserves order', async () => {
  const { term, outgoing, flush } = createTerminal();
  const seen = [];
  term.registerPasteHandler(text => {
    seen.push(text);
    if (text === 'A') {
      term.paste('B');
    }
    return text;
  });

  term.paste('A');
  typeViaInputEvent(term, 'x');
  await flush();
  assert.deepEqual(seen, ['A', 'B']);
  assert.deepEqual(outgoing, ['A', 'B', 'x']);
});

test('reentrancy: pasting from inside onData preserves order', async () => {
  const { term, outgoing, flush } = createTerminal();
  let triggered = false;
  term.onData(data => {
    if (!triggered && data === 'A') {
      triggered = true;
      term.paste('C');
    }
  });
  term.registerPasteHandler(text => text);

  term.paste('A');
  await flush();
  assert.deepEqual(outgoing, ['A', 'C']);
});

test('reentrancy: disposing the registration from inside the handler aborts that paste too', async () => {
  const { term, outgoing, flush } = createTerminal();
  let registration;
  registration = term.registerPasteHandler(text => {
    // The paste has not been sent yet, so disposing aborts it as well.
    registration.dispose();
    return text;
  });

  term.paste('A');
  typeViaInputEvent(term, 'x');
  await flush();
  assert.deepEqual(outgoing, ['x'], 'the aborted paste is skipped, following text drains');
});

test('reentrancy: reset from inside the handler drops the pending paste', async () => {
  const { term, outgoing, flush } = createTerminal();
  term.registerPasteHandler(() => {
    term.reset();
    return 'A';
  });

  term.paste('A');
  await flush();
  assert.deepEqual(outgoing, [], 'pending paste is discarded by the reset');

  // Input arriving after the reset belongs to the new session.
  typeViaInputEvent(term, 'x');
  await flush();
  assert.deepEqual(outgoing, ['x']);
});

// ---------------------------------------------------------------------------
// Side effects
// ---------------------------------------------------------------------------
test('side effects: a cancelled paste does not clear the selection', async () => {
  const { term, flush } = createTerminal();
  await new Promise(resolve => term.write('selected words\r\n', resolve));
  term.select(0, 0, 5);
  assert.equal(term.hasSelection(), true);

  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);
  term.paste('A');
  await flush();
  assert.equal(term.hasSelection(), true, 'selection survives the pending approval');

  pastes.latest.resolve(null);
  await flush();
  assert.equal(term.hasSelection(), true, 'cancelled paste does not clear selection');

  pastes.calls.length = 0;
  term.paste('B');
  pastes.latest.resolve('B');
  await flush();
  assert.equal(term.hasSelection(), false, 'a sent paste clears the selection');
});

test('side effects: a cancelled paste does not scroll to the bottom', async () => {
  const { term, flush } = createTerminal();
  await new Promise(resolve => term.write('row\r\n'.repeat(40), resolve));
  term.scrollLines(-5);
  const scrolledTo = term.buffer.active.viewportY;

  const pastes = new ManualPastes();
  term.registerPasteHandler(pastes.handler);
  term.paste('A');
  await flush();
  assert.equal(term.buffer.active.viewportY, scrolledTo, 'pending paste does not scroll');

  pastes.latest.resolve(null);
  await flush();
  assert.equal(term.buffer.active.viewportY, scrolledTo, 'cancelled paste does not scroll');
});

// ---------------------------------------------------------------------------
// Runner
// ---------------------------------------------------------------------------
let passed = 0;
let failed = 0;
for (const { name, run } of tests) {
  try {
    await run();
    passed++;
    console.log(`✔ ${name}`);
  } catch (error) {
    failed++;
    console.error(`✖ ${name}`);
    console.error(error);
  }
}

console.log(`\n${passed} passing, ${failed} failing`);
process.exit(failed === 0 ? 0 : 1);
