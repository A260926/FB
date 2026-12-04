/* eslint-disable @typescript-eslint/no-require-imports */
const puppeteer = require('puppeteer');
const path = require('path');
const fs = require('fs');
const { spawnSync } = require('child_process');
const { pathToFileURL } = require('url');

let browser;
let page;

function resolveChromeExecutablePath() {
  if (process.env.PUPPETEER_EXECUTABLE_PATH) {
    return process.env.PUPPETEER_EXECUTABLE_PATH;
  }

  if (process.platform === 'darwin') {
    const macCandidates = [
      '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
      '/Applications/Chromium.app/Contents/MacOS/Chromium',
    ];
    const found = macCandidates.find((candidate) => fs.existsSync(candidate));
    if (found) return found;
  }

  if (process.platform === 'linux') {
    const linuxCandidates = [
      '/usr/bin/google-chrome-stable',
      '/usr/bin/google-chrome',
      '/usr/bin/chromium-browser',
      '/usr/bin/chromium',
    ];
    const found = linuxCandidates.find((candidate) => fs.existsSync(candidate));
    if (found) return found;
  }

  // `npm ci` (with install scripts) downloads a Puppeteer Chromium.
  try {
    const bundled = puppeteer.executablePath();
    if (bundled && fs.existsSync(bundled)) return bundled;
  } catch {
    // ignore
  }

  return undefined;
}

beforeAll(async () => {
  const executablePath = resolveChromeExecutablePath();
  browser = await puppeteer.launch({
    executablePath,
    headless: true,
    timeout: 60000,
    args: ['--no-sandbox', '--disable-setuid-sandbox', '--disable-dev-shm-usage'],
  });
  page = await browser.newPage();
  await page.goto(
    `file://${path.resolve(__dirname, './document-context.html')}`,
    { waitUntil: 'load' }
  );
}, 1000 * 120);

afterAll(async () => {
  if (browser) await browser.close();
});

jest.setTimeout(120000);

test('UMD global keeps the callable default and exposes createHotkeys', async () => {
  const result = await page.evaluate(() => ({
    hotkeysIsFunction: typeof window.hotkeys === 'function',
    factoryIsFunction: typeof window.hotkeys.createHotkeys === 'function',
    disposeOnDefault: typeof window.hotkeys.dispose === 'function',
    title: document.title,
  }));
  expect(result).toMatchObject({
    hotkeysIsFunction: true,
    factoryIsFunction: true,
    disposeOnDefault: true,
  });
  expect(result.title).toBe('hotkeys.js document-context');
});

test('createHotkeys rejects a Document without defaultView at creation', async () => {
  const result = await page.evaluate(() => {
    const errors = [];
    const cases = [
      ['undefined', undefined],
      ['null', null],
      ['empty-object', {}],
      ['doc-without-view', { nodeType: 9, addEventListener() {}, defaultView: null }],
    ];
    const messages = [];
    for (const [label, candidate] of cases) {
      try {
        window.hotkeys.createHotkeys(candidate);
        errors.push(`${label}: did not throw`);
      } catch (error) {
        messages.push(`${label}: ${error.message}`);
        if (!/defaultView/.test(error.message)) errors.push(`${label}: unexpected message ${error.message}`);
      }
    }
    return { errors, messages };
  });
  expect(result.errors).toEqual([]);
  expect(result.messages).toHaveLength(4);
  expect(result.messages.join('\n')).toMatch(/defaultView/);
});

test('same-document dual instances: Ctrl on A element then bare k on B element hits B only', async () => {
  const result = await page.evaluate(() => {
    const errors = [];
    const h = window.hotkeys;
    const A = h.createHotkeys(document);
    const B = h.createHotkeys(document);
    const elA = document.createElement('div');
    elA.className = 'dc-sibling';
    elA.textContent = 'A';
    document.body.appendChild(elA);
    const elB = document.createElement('div');
    elB.className = 'dc-sibling';
    elB.textContent = 'B';
    document.body.appendChild(elB);
    const logA = [];
    const logB = [];
    const send = (win, type, init, target) => {
      target.dispatchEvent(new win.KeyboardEvent(type, { bubbles: true, cancelable: true, ...init }));
    };
    try {
      A('ctrl', { element: elA }, (_event, handler) => {
        logA.push({ shortcut: handler.shortcut, codes: A.getPressedKeyCodes().slice(), ctrl: A.ctrl });
      });
      B('k', { element: elB }, () => {
        logB.push({ codes: B.getPressedKeyCodes().slice(), strings: B.getPressedKeyString().slice() });
      });

      // Ctrl keydown delivered only to A's sibling element.
      send(window, 'keydown', { key: 'Control', code: 'ControlLeft', keyCode: 17, which: 17, ctrlKey: true }, elA);
      if (JSON.stringify(logA) !== JSON.stringify([{ shortcut: 'ctrl', codes: [17], ctrl: true }])) {
        errors.push(`logA=${JSON.stringify(logA)}`);
      }
      if (JSON.stringify(A.getPressedKeyCodes()) !== '[17]') errors.push(`A codes after ctrl=${JSON.stringify(A.getPressedKeyCodes())}`);
      if (A.ctrl !== true) errors.push('A.ctrl is not true');
      if (B.getPressedKeyCodes().length !== 0) errors.push('B must not track A ctrl');

      // Bare k (no modifier flags) delivered only to B's sibling element.
      send(window, 'keydown', { key: 'k', code: 'KeyK', keyCode: 75, which: 75 }, elB);
      if (logB.length !== 1 || JSON.stringify(logB[0].codes) !== '[75]') {
        errors.push(`logB=${JSON.stringify(logB)}`);
      }
      if (JSON.stringify(B.getPressedKeyCodes()) !== '[75]') errors.push(`B codes after k=${JSON.stringify(B.getPressedKeyCodes())}`);
      // A never received k and keeps its own modifier state.
      if (JSON.stringify(A.getPressedKeyCodes()) !== '[17]' || A.ctrl !== true) {
        errors.push(`A state leaked: codes=${JSON.stringify(A.getPressedKeyCodes())} ctrl=${A.ctrl}`);
      }

      // Switching A scope and registering a new shortcut must not clear B's held k.
      A.setScope('a-scope');
      A('z', { element: elA }, () => {});
      if (A.getScope() !== 'a-scope') errors.push(`A scope=${A.getScope()}`);
      if (JSON.stringify(B.getPressedKeyCodes()) !== '[75]') errors.push('B held k cleared by A scope/bind');
      if (B.getScope() !== 'all') errors.push(`B scope changed to ${B.getScope()}`);

      send(window, 'keyup', { key: 'k', code: 'KeyK', keyCode: 75, which: 75 }, elB);
      send(window, 'keyup', { key: 'Control', code: 'ControlLeft', keyCode: 17, which: 17 }, elA);
      if (A.getPressedKeyCodes().length !== 0) errors.push('A did not clear on keyup');
      if (B.getPressedKeyCodes().length !== 0) errors.push('B did not clear on keyup');

      // Factory noConflict only returns itself and never touches globals.
      if (A.noConflict(true) !== A) errors.push('A.noConflict did not return A');
      if (B.noConflict() !== B) errors.push('B.noConflict did not return B');
      if (window.hotkeys !== h) errors.push('window.hotkeys was replaced by a factory');
    } catch (error) {
      errors.push(`threw: ${error.message}`);
    } finally {
      A.dispose();
      B.dispose();
      elA.remove();
      elB.remove();
    }
    return { errors, logA, logB };
  });

  expect(result.errors).toEqual([]);
  expect(result.logA).toEqual([{ shortcut: 'ctrl', codes: [17], ctrl: true }]);
  expect(result.logB).toEqual([{ codes: [75], strings: ['K'] }]);
});

test('each instance keeps its own scope and a shared event fans out to both listeners', async () => {
  const result = await page.evaluate(() => {
    const errors = [];
    const h = window.hotkeys;
    const calls = [];
    const C = h.createHotkeys(document);
    const D = h.createHotkeys(document);
    const E = h.createHotkeys(document);
    const F = h.createHotkeys(document);
    const send = (type, init, target) => {
      target.dispatchEvent(new KeyboardEvent(type, { bubbles: true, cancelable: true, ...init }));
    };
    try {
      C('q', { scope: 'scope-c' }, () => calls.push('C'));
      D('q', { scope: 'scope-d' }, () => calls.push('D'));
      C.setScope('scope-c');
      send('keydown', { key: 'q', code: 'KeyQ', keyCode: 81, which: 81 }, document.body);
      send('keyup', { key: 'q', code: 'KeyQ', keyCode: 81, which: 81 }, document.body);
      if (JSON.stringify(calls) !== JSON.stringify(['C'])) errors.push(`scope-c dispatch calls=${JSON.stringify(calls)}`);

      D.setScope('scope-d');
      send('keydown', { key: 'q', code: 'KeyQ', keyCode: 81, which: 81 }, document.body);
      send('keyup', { key: 'q', code: 'KeyQ', keyCode: 81, which: 81 }, document.body);
      // Scopes are independent: C still evaluates with scope-c, D with scope-d.
      if (JSON.stringify(calls) !== JSON.stringify(['C', 'C', 'D'])) errors.push(`independent scopes calls=${JSON.stringify(calls)}`);

      C.unbind('q', 'scope-c');
      if (C.getAllKeyCodes().length !== 0) errors.push('C bindings not removed');
      if (D.getAllKeyCodes().length !== 1) errors.push('D bindings affected by C unbind');
      send('keydown', { key: 'q', code: 'KeyQ', keyCode: 81, which: 81 }, document.body);
      send('keyup', { key: 'q', code: 'KeyQ', keyCode: 81, which: 81 }, document.body);
      if (JSON.stringify(calls) !== JSON.stringify(['C', 'C', 'D', 'D'])) errors.push(`after C unbind calls=${JSON.stringify(calls)}`);

      // One real event reaching two document listeners dispatches to each.
      let mHits = 0;
      E('m', () => { mHits += 1; });
      F('m', () => { mHits += 1; });
      send('keydown', { key: 'm', code: 'KeyM', keyCode: 77, which: 77 }, document.body);
      if (mHits !== 2) errors.push(`shared event fan-out hits=${mHits}`);
      send('keyup', { key: 'm', code: 'KeyM', keyCode: 77, which: 77 }, document.body);
      if (E.getPressedKeyCodes().length !== 0 || F.getPressedKeyCodes().length !== 0) {
        errors.push('E/F state not cleared after keyup');
      }
    } catch (error) {
      errors.push(`threw: ${error.message}`);
    } finally {
      C.dispose();
      D.dispose();
      E.dispose();
      F.dispose();
    }
    return { errors, calls };
  });
  expect(result.errors).toEqual([]);
  expect(result.calls).toEqual(['C', 'C', 'D', 'D']);
});

test('synchronous trigger() reentrancy across instances restores each instance state', async () => {
  const result = await page.evaluate(() => {
    const errors = [];
    const h = window.hotkeys;
    const A = h.createHotkeys(document);
    const B = h.createHotkeys(document);
    const elA = document.createElement('div');
    document.body.appendChild(elA);
    const elB = document.createElement('div');
    document.body.appendChild(elB);
    let duringA = null;
    let duringB = null;
    const send = (win, type, init, target) => {
      target.dispatchEvent(new win.KeyboardEvent(type, { bubbles: true, cancelable: true, ...init }));
    };
    try {
      // Bind before holding keys: registering resets that instance's transient record.
      B('b', { element: elB }, () => {
        duringB = { codes: B.getPressedKeyCodes().slice(), ctrl: B.ctrl };
      });
      A('a', { element: elA }, () => {
        B.trigger('b');
        duringA = { codes: A.getPressedKeyCodes().slice(), ctrl: A.ctrl };
      });

      send(window, 'keydown', { key: 'z', code: 'KeyZ', keyCode: 90, which: 90 }, elA);
      if (JSON.stringify(A.getPressedKeyCodes()) !== '[90]') errors.push(`A held z=${JSON.stringify(A.getPressedKeyCodes())}`);
      send(window, 'keydown', { key: 'Control', code: 'ControlLeft', keyCode: 17, which: 17, ctrlKey: true }, elB);
      if (JSON.stringify(B.getPressedKeyCodes()) !== '[17]' || B.ctrl !== true) {
        errors.push(`B held ctrl codes=${JSON.stringify(B.getPressedKeyCodes())} ctrl=${B.ctrl}`);
      }

      A.trigger('a');

      if (JSON.stringify(duringB) !== JSON.stringify({ codes: [66], ctrl: false })) {
        errors.push(`duringB=${JSON.stringify(duringB)}`);
      }
      if (JSON.stringify(duringA) !== JSON.stringify({ codes: [65], ctrl: false })) {
        errors.push(`duringA=${JSON.stringify(duringA)}`);
      }
      // After the outer trigger returns each instance restores its own real state.
      if (JSON.stringify(A.getPressedKeyCodes()) !== '[90]') errors.push(`A restored=${JSON.stringify(A.getPressedKeyCodes())}`);
      if (A.ctrl === true) errors.push('A.ctrl unexpectedly true');
      if (JSON.stringify(B.getPressedKeyCodes()) !== '[17]' || B.ctrl !== true) {
        errors.push(`B restored codes=${JSON.stringify(B.getPressedKeyCodes())} ctrl=${B.ctrl}`);
      }

      send(window, 'keyup', { key: 'z', code: 'KeyZ', keyCode: 90, which: 90 }, elA);
      send(window, 'keyup', { key: 'Control', code: 'ControlLeft', keyCode: 17, which: 17 }, elB);
    } catch (error) {
      errors.push(`threw: ${error.message}`);
    } finally {
      A.dispose();
      B.dispose();
      elA.remove();
      elB.remove();
    }
    return { errors, duringA, duringB };
  });
  expect(result.errors).toEqual([]);
  expect(result.duringB).toEqual({ codes: [66], ctrl: false });
  expect(result.duringA).toEqual({ codes: [65], ctrl: false });
});

test('two same-origin Documents: sibling-window resets are isolated and owner events clear state', async () => {
  const result = await page.evaluate(() => {
    const errors = [];
    const h = window.hotkeys;
    const d = document;
    const frame = document.createElement('iframe');
    frame.setAttribute('title', 'document-context-second');
    document.body.appendChild(frame);
    const secondWin = frame.contentWindow;
    const secondDoc = frame.contentDocument;
    if (!secondDoc || secondWin === window) {
      return { errors: ['same-origin iframe Document unavailable'] };
    }
    secondDoc.body.innerHTML = '<div id="frame-editor"></div>';
    const frameEl = secondDoc.getElementById('frame-editor');
    const send = (win, type, init, target) => {
      target.dispatchEvent(new win.KeyboardEvent(type, { bubbles: true, cancelable: true, ...init }));
    };
    const sendEvent = (win, doc, type) => {
      if (doc) doc.dispatchEvent(new win.Event(type));
      else win.dispatchEvent(new win.Event(type));
    };
    const instances = [];
    try {
      // Instance owned by the iframe's same-origin Document.
      const C = h.createHotkeys(secondDoc);
      instances.push(C);
      let cCalls = 0;
      C('c', { element: frameEl }, () => { cCalls += 1; });
      send(secondWin, 'keydown', { key: 'c', code: 'KeyC', keyCode: 67, which: 67 }, frameEl);
      if (cCalls !== 1) errors.push(`frame c callback=${cCalls}`);
      if (JSON.stringify(C.getPressedKeyCodes()) !== '[67]') errors.push(`C pressed=${JSON.stringify(C.getPressedKeyCodes())}`);
      if (secondWin.hotkeys !== undefined) errors.push('factory assigned a global on the iframe window');

      // Reset events targeting the top window/document (a sibling context).
      window.dispatchEvent(new window.Event('blur'));
      window.dispatchEvent(new window.Event('focus'));
      d.dispatchEvent(new window.Event('fullscreenchange'));
      d.dispatchEvent(new window.Event('webkitfullscreenchange'));
      window.dispatchEvent(new window.Event('afterprint'));
      if (JSON.stringify(C.getPressedKeyCodes()) !== '[67]') errors.push('C cleared by sibling top-window/document events');

      // Events on the owning iframe window/document clear C's own stuck state.
      secondWin.dispatchEvent(new secondWin.Event('blur'));
      if (C.getPressedKeyCodes().length !== 0) errors.push('C not cleared by owning blur');
      send(secondWin, 'keydown', { key: 'c', code: 'KeyC', keyCode: 67, which: 67 }, frameEl);
      secondDoc.dispatchEvent(new secondWin.Event('fullscreenchange'));
      if (C.getPressedKeyCodes().length !== 0) errors.push('C not cleared by owning fullscreenchange');
      send(secondWin, 'keydown', { key: 'c', code: 'KeyC', keyCode: 67, which: 67 }, frameEl);
      secondDoc.dispatchEvent(new secondWin.Event('webkitfullscreenchange'));
      if (C.getPressedKeyCodes().length !== 0) errors.push('C not cleared by owning webkitfullscreenchange');
      send(secondWin, 'keydown', { key: 'c', code: 'KeyC', keyCode: 67, which: 67 }, frameEl);
      secondWin.dispatchEvent(new secondWin.Event('afterprint'));
      if (C.getPressedKeyCodes().length !== 0) errors.push('C not cleared by owning afterprint');

      // Cross-document element must be rejected before any binding change.
      const X = h.createHotkeys(d);
      instances.push(X);
      X('valid', () => {});
      try {
        X('bad', { element: frameEl }, () => {});
        errors.push('cross-document element binding did not throw');
      } catch (error) {
        if (!/belong to the Document/.test(error.message)) errors.push(`cross-doc message: ${error.message}`);
      }
      if (X.getAllKeyCodes().length !== 1 || X.getAllKeyCodes()[0].shortcut !== 'valid') {
        errors.push('X bindings mutated by rejected cross-doc bind');
      }

      // Two same-document instances both clear on the real top window blur,
      // while a blur from the sibling iframe window does not affect them.
      const G = h.createHotkeys(d);
      const H = h.createHotkeys(d);
      instances.push(G, H);
      G('g', () => {});
      H('h', () => {});
      send(window, 'keydown', { key: 'g', code: 'KeyG', keyCode: 71, which: 71 }, d.body);
      send(window, 'keydown', { key: 'h', code: 'KeyH', keyCode: 72, which: 72 }, d.body);
      if (G.getPressedKeyCodes().length !== 2 || H.getPressedKeyCodes().length !== 2) {
        errors.push(`G/H tracking G=${JSON.stringify(G.getPressedKeyCodes())} H=${JSON.stringify(H.getPressedKeyCodes())}`);
      }
      secondWin.dispatchEvent(new secondWin.Event('blur'));
      if (G.getPressedKeyCodes().length !== 2 || H.getPressedKeyCodes().length !== 2) {
        errors.push('sibling iframe blur cleared a top-document instance');
      }
      window.dispatchEvent(new window.Event('blur'));
      if (G.getPressedKeyCodes().length !== 0 || H.getPressedKeyCodes().length !== 0) {
        errors.push('top window blur did not clear both same-document instances');
      }
    } catch (error) {
      errors.push(`threw: ${error.message}`);
    } finally {
      instances.forEach((instance) => { try { instance.dispose(); } catch { /* already disposed */ } });
      frame.remove();
    }
    return { errors };
  });
  expect(result.errors).toEqual([]);
});

test('dispose removes listeners, neutralizes queries, throws on mutation, and keeps other instances alive', async () => {
  const result = await page.evaluate(() => {
    const errors = [];
    const h = window.hotkeys;
    const d = document;
    const Ds = h.createHotkeys(d);
    const el = document.createElement('div');
    d.body.appendChild(el);
    let calls = 0;
    Ds('dkey', { element: el }, () => { calls += 1; });
    const send = (type, init, target) => {
      target.dispatchEvent(new KeyboardEvent(type, { bubbles: true, cancelable: true, ...init }));
    };
    send('keydown', { key: 'd', code: 'KeyD', keyCode: 68, which: 68 }, el);
    if (calls !== 1) errors.push(`initial callback calls=${calls}`);

    const removed = { el: [], win: [], doc: [] };
    const elRemove = el.removeEventListener.bind(el);
    el.removeEventListener = (type, fn, capture) => { removed.el.push(type); return elRemove(type, fn, capture); };
    const winRemove = window.removeEventListener.bind(window);
    window.removeEventListener = (type, fn, capture) => { removed.win.push(type); return winRemove(type, fn, capture); };
    const docRemove = d.removeEventListener.bind(d);
    d.removeEventListener = (type, fn, capture) => { removed.doc.push(type); return docRemove(type, fn, capture); };

    try {
      Ds.dispose();
      Ds.dispose(); // idempotent

      if (Ds.getAllKeyCodes().length !== 0) errors.push('getAllKeyCodes not empty');
      if (Ds.getPressedKeyCodes().length !== 0) errors.push('getPressedKeyCodes not empty');
      if (Ds.getPressedKeyString().length !== 0) errors.push('getPressedKeyString not empty');
      if (Ds.isPressed('d') !== false || Ds.isPressed(68) !== false) errors.push('isPressed not false');
      if (Ds.getScope() !== 'all') errors.push(`scope after dispose=${Ds.getScope()}`);

      for (const type of ['keydown', 'keyup']) {
        if (!removed.el.includes(type)) errors.push(`element ${type} listener not removed`);
      }
      for (const type of ['focus', 'blur', 'afterprint']) {
        if (!removed.win.includes(type)) errors.push(`window ${type} listener not removed`);
      }
      for (const type of ['fullscreenchange', 'webkitfullscreenchange']) {
        if (!removed.doc.includes(type)) errors.push(`document ${type} listener not removed`);
      }

      const safeOps = [
        () => Ds.unbind('dkey'),
        () => Ds.unbind(),
        () => Ds.unbind([{ key: 'dkey' }]),
        () => Ds.unbind({ key: 'dkey' }),
        () => Ds.deleteScope('whatever'),
        () => Ds.dispose(),
      ];
      safeOps.forEach((op, index) => {
        try { op(); } catch (error) { errors.push(`safe op #${index} threw: ${error.message}`); }
      });

      const throwingOps = [
        ['callable', () => Ds('x', () => {})],
        ['setScope', () => Ds.setScope('s')],
        ['trigger', () => Ds.trigger('dkey')],
      ];
      throwingOps.forEach(([name, op]) => {
        try { op(); errors.push(`${name} did not throw after dispose`); }
        catch (error) {
          if (!/disposed/.test(error.message)) errors.push(`${name} threw wrong error: ${error.message}`);
        }
      });

      // Events arriving after disposal must not run the old callback.
      send('keydown', { key: 'd', code: 'KeyD', keyCode: 68, which: 68 }, el);
      send('keyup', { key: 'd', code: 'KeyD', keyCode: 68, which: 68 }, el);
      if (calls !== 1) errors.push(`callback ran after dispose calls=${calls}`);

      // A fresh factory instance and the default export keep working.
      const K = h.createHotkeys(d);
      const elK = document.createElement('div');
      d.body.appendChild(elK);
      let kCalls = 0;
      K('k', { element: elK }, () => { kCalls += 1; });
      send('keydown', { key: 'k', code: 'KeyK', keyCode: 75, which: 75 }, elK);
      if (kCalls !== 1) errors.push(`sibling factory instance calls=${kCalls}`);

      let defaultCalls = 0;
      h('j', () => { defaultCalls += 1; });
      send('keydown', { key: 'j', code: 'KeyJ', keyCode: 74, which: 74 }, d.body);
      if (defaultCalls !== 1) errors.push(`default export calls=${defaultCalls}`);
      h.unbind('j');
      K.dispose();
      elK.remove();
    } catch (error) {
      errors.push(`threw: ${error.message}`);
    } finally {
      el.remove();
    }
    return { errors, calls, removed };
  });

  expect(result.errors).toEqual([]);
  expect(result.calls).toBe(1);
});

test('per-instance filter slots are independent and rewritable', async () => {
  const result = await page.evaluate(() => {
    const errors = [];
    const h = window.hotkeys;
    const P = h.createHotkeys(document);
    const Q = h.createHotkeys(document);
    const elP = document.createElement('div');
    const elQ = document.createElement('div');
    document.body.appendChild(elP);
    document.body.appendChild(elQ);
    let pCalls = 0;
    let qCalls = 0;
    const send = (target) => {
      target.dispatchEvent(new KeyboardEvent('keydown', { key: 'a', code: 'KeyA', keyCode: 65, which: 65, bubbles: true, cancelable: true }));
      target.dispatchEvent(new KeyboardEvent('keyup', { key: 'a', code: 'KeyA', keyCode: 65, which: 65, bubbles: true, cancelable: true }));
    };
    try {
      P('a', { element: elP }, () => { pCalls += 1; });
      Q('a', { element: elQ }, () => { qCalls += 1; });
      P.filter = () => false;
      send(elP);
      send(elQ);
      if (pCalls !== 0 || qCalls !== 1) errors.push(`filter isolation p=${pCalls} q=${qCalls}`);
      P.filter = undefined; // falls back to the built-in filter
      send(elP);
      if (pCalls !== 1) errors.push(`P filter restore p=${pCalls}`);
    } catch (error) {
      errors.push(`threw: ${error.message}`);
    } finally {
      P.dispose();
      Q.dispose();
      elP.remove();
      elQ.remove();
    }
    return { errors, pCalls, qCalls };
  });
  expect(result.errors).toEqual([]);
  expect(result.pCalls).toBe(1);
  expect(result.qCalls).toBe(1);
});

test('ESM build exports createHotkeys as a named export', () => {
  const esmPath = path.resolve(__dirname, '../dist/hotkeys-js.js');
  const code = [
    `const m = await import(${JSON.stringify(pathToFileURL(esmPath).href)});`,
    "if (typeof m.createHotkeys !== 'function' || typeof m.default !== 'function') process.exit(2);",
    "if (m.default.createHotkeys !== m.createHotkeys) process.exit(3);",
    "console.log('esm-ok');",
  ].join('\n');
  const run = spawnSync(process.execPath, ['--input-type=module', '-e', code], { encoding: 'utf8' });
  expect(run.status).toBe(0);
  expect(run.stdout.trim()).toContain('esm-ok');
});
