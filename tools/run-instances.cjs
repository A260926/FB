/*!
 * tools/run-instances.cjs
 *
 * Integration suite for the multi-instance deck.js API ($.deck.create).
 *
 * The required entry point tools/check-instances.cjs loads the real
 * jQuery / Modernizr / deck core and the status, navigation and menu
 * extensions inside a jsdom window, performs its own direct controller
 * checks, and then calls run() exported by this module.  run() executes
 * the full integration suite and returns the actual counts:
 *
 *   { passed, failed, skipped, failures }
 *
 * No runtime dependencies are added: jsdom is the same test harness the
 * check entry already uses (resolved from .support-env/node_modules or the
 * adjacent support install).
 */
'use strict';

const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');

let JSDOM, VirtualConsole;
try {
  ({ JSDOM, VirtualConsole } = require('jsdom'));
}
catch (err) {
  const support = path.join(__dirname, '..', '.support-env', 'node_modules', 'jsdom');
  ({ JSDOM, VirtualConsole } = require(support));
}

const ROOT = path.resolve(__dirname, '..');
const SOURCE_FILES = [
  'jquery.min.js',
  'modernizr.custom.js',
  'core/deck.core.js',
  'extensions/status/deck.status.js',
  'extensions/navigation/deck.navigation.js',
  'extensions/menu/deck.menu.js'
];

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function waitFor(fn, timeout, interval) {
  const deadline = Date.now() + (timeout || 1500);
  const step = interval || 10;
  let lastError = null;
  while (Date.now() < deadline) {
    try {
      const value = fn();
      if (value) {
        return value;
      }
    }
    catch (e) {
      lastError = e;
    }
    await sleep(step);
  }
  throw new Error('waitFor timed out' + (lastError ? ': ' + (lastError.message || lastError) : ''));
}

/* ---- DOM harness ------------------------------------------------------- */

function loadDom(bodyHtml, options) {
  options = options || {};
  const virtualConsole = new VirtualConsole();
  const jsdomErrors = [];
  virtualConsole.on('jsdomError', (error) => {
    const message = String(error && error.message || error);
    // Modernizr's canvas probe asks jsdom for a 2d context without the
    // optional canvas package; that is harness noise, not a deck failure.
    if (message.indexOf('Not implemented: HTMLCanvasElement') === -1) {
      jsdomErrors.push(error);
    }
  });
  const html = '<!doctype html><head><meta charset="utf-8">' +
    '<script></script></head><body>' + bodyHtml + '</body>';
  const dom = new JSDOM(html, {
    url: options.url || 'https://course.local/course.html',
    runScripts: 'outside-only',
    pretendToBeVisual: true,
    virtualConsole
  });
  const w = dom.window;
  for (const file of SOURCE_FILES) {
    w.eval(fs.readFileSync(path.join(ROOT, file), 'utf8'));
  }
  return {
    dom,
    w,
    $: w.jQuery,
    doc: w.document,
    jsdomErrors,
    close() {
      try { dom.window.close(); } catch (e) { /* already closed */ }
    }
  };
}

/* ---- Fixtures ---------------------------------------------------------- */

// Two side-by-side decks that deliberately reuse the same local keys.
// Deck A has four top-level slides with one nested chapter (2 nested);
// deck B has three top-level slides with one nested chapter (3 nested).
const PAIR_BODY = [
  '<section id="deck-a" class="deck-container dual-deck">',
  '  <div class="dual-toolbar"><span class="dual-title">Course A</span>',
  '    <button type="button" class="dual-menu-toggle" data-target="deck-a">Menu (m)</button></div>',
  '  <article class="slide" data-deck-key="intro"><h2>A Intro</h2>',
  '    <input type="text" class="a-search" aria-label="A search"></article>',
  '  <article class="slide" data-deck-key="outline"><h2>A Outline</h2></article>',
  '  <article class="slide" data-deck-key="chapter-a"><h2>A Chapter</h2>',
  '    <section class="slide" data-deck-key="a-point-1"><p>A point 1</p></section>',
  '    <section class="slide" data-deck-key="a-point-2"><p>A point 2</p></section>',
  '  </article>',
  '  <article class="slide" data-deck-key="summary"><h2>A Summary</h2></article>',
  '  <div class="deck-nav" aria-role="navigation">',
  '    <a href="#" class="deck-prev-link">A prev</a>',
  '    <a href="#" class="deck-next-link">A next</a></div>',
  '  <p class="deck-status" aria-role="status"><span class="deck-status-current"></span>/<span class="deck-status-total"></span></p>',
  '</section>',
  '<section id="deck-b" class="deck-container dual-deck">',
  '  <div class="dual-toolbar"><span class="dual-title">Course B</span>',
  '    <button type="button" class="dual-menu-toggle" data-target="deck-b">Menu (m)</button></div>',
  '  <article class="slide" data-deck-key="intro"><h2>B Intro</h2></article>',
  '  <article class="slide" data-deck-key="chapter-b"><h2>B Chapter</h2>',
  '    <section class="slide" data-deck-key="b-point-1"><p>B point 1</p></section>',
  '    <section class="slide" data-deck-key="b-point-2"><p>B point 2</p></section>',
  '    <section class="slide" data-deck-key="b-point-3"><p>B point 3</p></section>',
  '  </article>',
  '  <article class="slide" data-deck-key="summary"><h2>B Summary</h2></article>',
  '  <div class="deck-nav" aria-role="navigation">',
  '    <a href="#" class="deck-prev-link">B prev</a>',
  '    <a href="#" class="deck-next-link">B next</a></div>',
  '  <p class="deck-status" aria-role="status"><span class="deck-status-current"></span>/<span class="deck-status-total"></span></p>',
  '</section>'
].join('\n');

function setupPair(sharedOptions) {
  const env = loadDom(PAIR_BODY);
  const shared = sharedOptions || { countNested: false };
  const a = env.$.deck.create(env.doc.getElementById('deck-a'), shared);
  const b = env.$.deck.create(env.doc.getElementById('deck-b'), shared);
  return Object.assign(env, { a, b, shared });
}

function keyOf(controller, index) {
  return controller.getSlide(index).attr('data-deck-key');
}

function pressKey(env, which, target) {
  const event = env.$.Event('keydown');
  event.which = which;
  if (target) {
    env.$(target).trigger(event);
  }
  else {
    env.$(env.doc).trigger(event);
  }
}

/* ---- Tiny test registry / runner --------------------------------------- */

const tests = [];
function test(name, fn) {
  tests.push({ name, fn });
}

async function run() {
  const result = { passed: 0, failed: 0, skipped: 0, failures: [] };
  for (let i = 0; i < tests.length; i++) {
    const t = tests[i];
    process.stderr.write('[run ' + (i + 1) + '/' + tests.length + '] ' + t.name + '\n');
    try {
      await t.fn();
      ++result.passed;
      process.stderr.write('  PASS\n');
    }
    catch (error) {
      ++result.failed;
      result.failures.push({
        name: t.name,
        message: error && error.message ? error.message : String(error),
        stack: error && error.stack ? String(error.stack) : null
      });
      process.stderr.write('\n[FAIL] ' + t.name + '\n' +
        (error && error.stack ? error.stack : String(error)) + '\n');
    }
  }
  process.stdout.write('RUN_INSTANCES_SUMMARY passed=' + result.passed +
    ' failed=' + result.failed + ' skipped=' + result.skipped + '\n');
  return result;
}

/* ---- Tests ------------------------------------------------------------- */

test('create returns the full controller API with original query return types', () => {
  const env = setupPair();
  try {
    const { a } = env;
    for (const method of ['go', 'next', 'prev', 'getSlide', 'getSlides',
      'getTopLevelSlides', 'getOptions', 'showMenu', 'hideMenu',
      'toggleMenu', 'destroy']) {
      assert.equal(typeof a[method], 'function', 'controller.' + method + ' must be a function');
    }
    assert.ok(a.getSlide() && a.getSlide().jquery, 'getSlide() returns a jQuery object');
    assert.equal(a.getSlide(0).attr('data-deck-key'), 'intro');
    assert.equal(a.getSlide(99), null, 'out-of-range getSlide returns null');
    assert.ok(Array.isArray(a.getSlides()), 'getSlides() returns an array');
    assert.equal(a.getSlides().length, 6);
    assert.ok(a.getSlides()[0].jquery, 'getSlides() entries are jQuery objects');
    const top = a.getTopLevelSlides();
    assert.ok(Array.isArray(top));
    assert.equal(top.length, 4, 'A has four top-level slides');
    assert.ok(top[0].jquery);
    assert.equal(a.getOptions().classes.current, 'deck-current');
    // Both instances expose the same local keys independently.
    assert.equal(env.b.getSlide(0).attr('data-deck-key'), 'intro');
    assert.equal(keyOf(env.b, 5), 'summary');
  }
  finally {
    env.close();
  }
});

test('repeated create on the same root returns the same controller without rebinding or resetting progress', () => {
  const env = setupPair();
  try {
    const { $, doc, a } = env;
    a.go('outline');
    const again = $.deck.create(doc.getElementById('deck-a'), { countNested: true });
    assert.equal(again, a, 'same root must return the original controller');
    assert.equal(a.getSlide().attr('data-deck-key'), 'outline', 'progress is preserved');

    // A single arrow press must advance exactly one slide (no rebound stack).
    $('#deck-a').trigger('click');
    pressKey(env, 39); // ArrowRight
    assert.equal(a.getSlide().attr('data-deck-key'), 'chapter-a');
    pressKey(env, 39);
    assert.equal(a.getSlide().attr('data-deck-key'), 'a-point-1');
  }
  finally {
    env.close();
  }
});

test('invalid roots and duplicate keys are rejected before DOM changes or listeners', () => {
  const env = loadDom([
    '<section id="good"><article class="slide" data-deck-key="dup"></article>',
    '<article class="slide" data-deck-key="dup"></article></section>',
    '<section id="plain"><article class="slide" data-deck-key="one"></article></section>'
  ].join(''));
  try {
    const { $, doc } = env;
    assert.throws(() => $.deck.create(null), /HTMLElement|root/);
    assert.throws(() => $.deck.create(undefined), /root/);
    assert.throws(() => $.deck.create({}), /HTMLElement/);

    const detached = doc.createElement('section');
    detached.id = 'detached';
    assert.throws(() => $.deck.create(detached), /connected/);

    const noId = doc.createElement('section');
    doc.body.appendChild(noId);
    assert.throws(() => $.deck.create(noId), /id/);

    const dup1 = doc.createElement('section');
    dup1.id = 'dup-id';
    doc.body.appendChild(dup1);
    const dup2 = doc.createElement('section');
    dup2.id = 'dup-id';
    doc.body.appendChild(dup2);
    assert.throws(() => $.deck.create(dup1), /unique/);
    assert.throws(() => $.deck.create(dup2), /unique/);

    // Duplicate local keys inside one root.
    const root = doc.getElementById('good');
    assert.equal(root.className, '', 'no classes added before validation');
    assert.equal($._data(root, 'events'), undefined, 'no listeners bound before validation');
    assert.throws(() => $.deck.create(root), /duplicate deck key/);
    assert.equal(root.className, '', 'no loading/state class after rejected create');
    assert.equal(root.querySelectorAll('.deck-current').length, 0);
    assert.equal($._data(root, 'events'), undefined, 'no listeners after rejected create');
    assert.equal($.deck.getInstance(root), null);

    // A valid root still creates normally after the rejections.
    const ok = $.deck.create(doc.getElementById('plain'), {});
    assert.equal(ok.getSlide().attr('data-deck-key'), 'one');
    ok.destroy();
  }
  finally {
    env.close();
  }
});

test('nested roots are rejected and sibling roots are accepted', () => {
  const env = loadDom([
    '<section id="parent"><article class="slide" data-deck-key="p0"></article>',
    '  <section id="child"><article class="slide" data-deck-key="c0"></article></section>',
    '</section>',
    '<section id="sibling"><article class="slide" data-deck-key="s0"></article></section>'
  ].join(''));
  try {
    const deck = env.$.deck;
    const parent = deck.create(env.doc.getElementById('parent'), {});
    assert.throws(() => deck.create(env.doc.getElementById('child'), {}), /not be nested/);
    const sibling = deck.create(env.doc.getElementById('sibling'), {});
    assert.equal(sibling.getSlide().attr('data-deck-key'), 's0');
    parent.destroy();
    sibling.destroy();
  }
  finally {
    env.close();
  }
});

test('two instances may share local keys but keep independent positions', () => {
  const env = setupPair();
  try {
    const { a, b } = env;
    assert.equal(a.getSlides().length, 6);
    assert.equal(b.getSlides().length, 6);

    a.go('summary');
    assert.equal(a.getSlide().attr('data-deck-key'), 'summary');
    assert.equal(b.getSlide().attr('data-deck-key'), 'intro');

    b.go('summary');
    assert.equal(b.getSlide().attr('data-deck-key'), 'summary');
    assert.equal(a.getSlide().attr('data-deck-key'), 'summary');

    a.go('intro');
    assert.equal(a.getSlide().attr('data-deck-key'), 'intro');
    assert.equal(b.getSlide().attr('data-deck-key'), 'summary');
  }
  finally {
    env.close();
  }
});

test('keys fall back to slide ids and shared options objects are cloned per instance', () => {
  const shared = { countNested: false, classes: { current: 'shared-current' } };
  const env = loadDom([
    '<section id="id-deck-a">',
    '  <article class="slide" id="alpha"></article>',
    '  <article class="slide" id="beta"></article>',
    '  <a class="deck-next-link" href="#"></a>',
    '  <span class="deck-status-current"></span>',
    '</section>',
    '<section id="id-deck-b">',
    '  <article class="slide" id="alpha"></article>',
    '  <article class="slide" id="gamma"></article>',
    '</section>'
  ].join(''));
  try {
    const { $, doc, w } = env;
    const a = $.deck.create(doc.getElementById('id-deck-a'), shared);
    const b = $.deck.create(doc.getElementById('id-deck-b'), shared);

    // Missing data-deck-key -> the slide id is the local key.
    a.go('beta');
    assert.equal(a.getSlide().attr('id'), 'beta');
    assert.ok(w.location.hash.indexOf('#deck=id-deck-a&slide=beta') !== -1,
      'id fallback feeds the named fragment: ' + w.location.hash);
    assert.ok(a.getSlide().hasClass('shared-current'), 'shared option class is applied');

    // Mutating one controller's options (or the shared source after create)
    // must not reconfigure the other instance.
    a.getOptions().classes.current = 'a-only-current';
    assert.equal(b.getOptions().classes.current, 'shared-current');
    assert.equal(shared.classes.current, 'shared-current');
    shared.countNested = true;
    assert.equal(a.getOptions().countNested, false);
    assert.equal(b.getOptions().countNested, false);

    // The same fallback id may exist in both roots; fragments stay root scoped.
    b.go('alpha');
    assert.equal(b.getSlide().attr('id'), 'alpha');
    assert.ok(w.location.hash.indexOf('#deck=id-deck-b&slide=alpha') !== -1);
    assert.equal(a.getSlide().attr('id'), 'beta', 'A position untouched by B navigation');

    a.destroy();
    b.destroy();
  }
  finally {
    env.close();
  }
});

test('independent nested slide page numbers (countNested false) are attributed per root', () => {
  const env = setupPair();
  try {
    const { $, a, b } = env;
    // A flat indices: 0 intro, 1 outline, 2 chapter-a(top),
    // 3 a-point-1, 4 a-point-2, 5 summary(top).
    a.go('a-point-2');
    assert.equal(a.getSlide(4).data('rootSlide'), 3);
    assert.equal($('#deck-a .deck-status-current').text(), '3');
    assert.equal($('#deck-a .deck-status-total').text(), '4');

    // B stays at its intro with its own totals.
    assert.equal(b.getSlide().attr('data-deck-key'), 'intro');
    assert.equal($('#deck-b .deck-status-current').text(), '1');
    assert.equal($('#deck-b .deck-status-total').text(), '3');

    // B navigates into its own nested chapter; its numbering is independent.
    b.go('b-point-2'); // flat index 3 -> chapter-b is top-level #2
    assert.equal(b.getSlide(3).data('rootSlide'), 2);
    assert.equal($('#deck-b .deck-status-current').text(), '2');
    assert.equal($('#deck-b .deck-status-total').text(), '3');

    // A's status did not move with B.
    assert.equal($('#deck-a .deck-status-current').text(), '3');
    assert.equal(a.getSlide().attr('data-deck-key'), 'a-point-2');
  }
  finally {
    env.close();
  }
});

test('click and focus enter select the keyboard-active instance; arrows route only to it', () => {
  const env = setupPair();
  try {
    const { $, doc, a, b } = env;
    assert.equal($.deck.getActiveInstance(), null);

    $('#deck-b').trigger('click');
    assert.equal($.deck.getActiveInstance(), b);
    pressKey(env, 39); // ArrowRight
    assert.equal(b.getSlide().attr('data-deck-key'), 'chapter-b');
    assert.equal(a.getSlide().attr('data-deck-key'), 'intro');

    // Focus moves into A's input (focusin bubbles to the root).
    env.doc.querySelector('.a-search').focus();
    assert.equal($.deck.getActiveInstance(), a);
    pressKey(env, 39);
    assert.equal(a.getSlide().attr('data-deck-key'), 'outline');
    assert.equal(b.getSlide().attr('data-deck-key'), 'chapter-b');

    // ArrowLeft from A's outline goes back to intro.
    pressKey(env, 37);
    assert.equal(a.getSlide().attr('data-deck-key'), 'intro');
    assert.equal(b.getSlide().attr('data-deck-key'), 'chapter-b');

    // Space (32) is a next key too.
    pressKey(env, 32);
    assert.equal(a.getSlide().attr('data-deck-key'), 'outline');
  }
  finally {
    env.close();
  }
});

test('keydown inside editable fields keeps the original keyboard protection', () => {
  const env = setupPair();
  try {
    const { $, a } = env;
    $('#deck-a').trigger('click');
    const input = env.doc.querySelector('.a-search');
    input.focus();
    pressKey(env, 39, input); // ArrowRight targeted at the input
    assert.equal(a.getSlide().attr('data-deck-key'), 'intro');

    // A keydown triggered on the input via jQuery (Jasmine-style) is protected.
    const event = $.Event('keydown');
    event.which = 40; // ArrowDown
    $(input).trigger(event);
    assert.equal(a.getSlide().attr('data-deck-key'), 'intro');

    // Once the event targets document/body, the active deck responds.
    pressKey(env, 39);
    assert.equal(a.getSlide().attr('data-deck-key'), 'outline');
  }
  finally {
    env.close();
  }
});

test('programmatic go on another instance does not steal keyboard ownership', () => {
  const env = setupPair();
  try {
    const { $, a, b } = env;
    $('#deck-a').trigger('click');
    assert.equal($.deck.getActiveInstance(), a);

    b.go('summary');
    assert.equal(b.getSlide().attr('data-deck-key'), 'summary');
    assert.equal($.deck.getActiveInstance(), a, 'programmatic go must not change active instance');

    pressKey(env, 39);
    assert.equal(a.getSlide().attr('data-deck-key'), 'outline', 'key still routes to A');
    assert.equal(b.getSlide().attr('data-deck-key'), 'summary');
  }
  finally {
    env.close();
  }
});

test('menu shortcut and menu methods act only on the active instance; menu items use the instance', () => {
  const env = setupPair();
  try {
    const { $, doc, a, b } = env;
    $('#deck-a').trigger('click');

    pressKey(env, 77); // 'm'
    assert.ok($('#deck-a').hasClass('deck-menu'), 'A menu opens via shortcut');
    assert.ok(!$('#deck-b').hasClass('deck-menu'), 'B menu untouched');

    pressKey(env, 77);
    assert.ok(!$('#deck-a').hasClass('deck-menu'), 'A menu closes via shortcut');

    $('#deck-b').trigger('click');
    pressKey(env, 77);
    assert.ok($('#deck-b').hasClass('deck-menu'));
    assert.ok(!$('#deck-a').hasClass('deck-menu'));

    b.toggleMenu();
    assert.ok(!$('#deck-b').hasClass('deck-menu'));

    a.showMenu();
    assert.ok($('#deck-a').hasClass('deck-menu'));
    // Clicking a menu slide navigates A through its controller and closes menu.
    const target = a.getSlide(4)[0]; // a-point-2
    $(target).trigger('click');
    assert.equal(a.getSlide().attr('data-deck-key'), 'a-point-2');
    assert.ok(!$('#deck-a').hasClass('deck-menu'), 'menu closes after selection');
    assert.ok(!$('#deck-b').hasClass('deck-menu'));
    assert.ok(env.w.location.hash.indexOf('#deck=deck-a&slide=a-point-2') !== -1,
      'menu item navigation writes the owning instance named fragment: ' + env.w.location.hash);
    a.hideMenu();
  }
  finally {
    env.close();
  }
});

test('beforeChange is cancelable with original args and change fires before index commit; events stay on root', () => {
  const env = loadDom([
    '<section id="cancel-root">',
    '  <article class="slide" data-deck-key="k0"></article>',
    '  <article class="slide" data-deck-key="k1"></article>',
    '  <article class="slide" data-deck-key="k2"></article>',
    '</section>'
  ].join(''));
  try {
    const { $, doc } = env;
    const root = doc.getElementById('cancel-root');
    const c = $.deck.create(root, {});
    const changes = [];
    const beforeCalls = [];
    let documentChanges = 0;

    $(root).on('deck.change', function(event, from, to) {
      changes.push({ from, to, currentKey: c.getSlide().attr('data-deck-key') });
    });
    $(root).on('deck.beforeChange', function(event, from, to) {
      beforeCalls.push({ from, to, prevented: event.isDefaultPrevented() });
      if (to === 2) {
        event.preventDefault();
      }
    });
    $(doc).on('deck.change', () => { ++documentChanges; });

    c.go(1);
    assert.deepEqual(changes, [{ from: 0, to: 1, currentKey: 'k0' }],
      'change observes the pre-commit current slide');
    assert.equal(c.getSlide().attr('data-deck-key'), 'k1');

    c.go(2); // canceled
    assert.equal(c.getSlide().attr('data-deck-key'), 'k1');
    assert.equal(changes.length, 1, 'change must not fire after canceled beforeChange');
    assert.deepEqual(beforeCalls[1], { from: 1, to: 2, prevented: false });
    assert.equal(documentChanges, 0, 'instance events must not become document default events');

    // next()/prev() pass through the same cancel gate.
    c.go(2); // still canceled
    c.prev(); // 1 -> 0 allowed
    assert.equal(c.getSlide().attr('data-deck-key'), 'k0');
    c.destroy();
  }
  finally {
    env.close();
  }
});

test('beforeInit and init notifications fire on the owning root with lock API', () => {
  const env = loadDom('<section id="init-root"><article class="slide" data-deck-key="i0"></article></section>');
  try {
    const { $, doc } = env;
    const root = doc.getElementById('init-root');
    let initHit = false;
    let lockType = null;
    let releaseType = null;
    $(root).on('deck.init', () => { initHit = true; });
    $(root).on('deck.beforeInit', function(event) {
      lockType = typeof event.lockInit;
      releaseType = typeof event.releaseInit;
    });
    const c = $.deck.create(root, {});
    assert.equal(initHit, true);
    assert.equal(lockType, 'function');
    assert.equal(releaseType, 'function');
    assert.equal(c.getSlide().attr('data-deck-key'), 'i0');
    c.destroy();
  }
  finally {
    env.close();
  }
});

test('navigation buttons generate encoded named fragments and clicks drive their own instance', () => {
  const env = setupPair();
  try {
    const { $, a, b } = env;
    const aRoot = $('#deck-a');
    const aPrev = aRoot.find('.deck-prev-link');
    const aNext = aRoot.find('.deck-next-link');
    const bNext = $('#deck-b').find('.deck-next-link');

    assert.ok(aNext.attr('href').endsWith('#deck=deck-a&slide=' + encodeURIComponent('outline')),
      'A next href: ' + aNext.attr('href'));
    assert.ok(aPrev.attr('href').endsWith('#'), 'A prev at first slide is a bare fragment');
    assert.ok(bNext.attr('href').endsWith('#deck=deck-b&slide=' + encodeURIComponent('chapter-b')),
      'B next href uses B root id/key: ' + bNext.attr('href'));

    aNext.trigger('click');
    assert.equal(a.getSlide().attr('data-deck-key'), 'outline');
    assert.ok(aNext.attr('href').endsWith('#deck=deck-a&slide=' + encodeURIComponent('chapter-a')));
    assert.ok(aPrev.attr('href').endsWith('#deck=deck-a&slide=' + encodeURIComponent('intro')));

    a.go('summary'); // last A slide
    assert.equal(aNext.hasClass('deck-nav-disabled'), true);
    assert.equal(aNext.attr('aria-disabled'), 'true');
    assert.ok(aNext.attr('href').endsWith('#'), 'next at last slide has empty fragment');
    assert.equal(aPrev.attr('aria-disabled'), 'false');

    // B buttons never reflect A state.
    assert.equal(b.getSlide().attr('data-deck-key'), 'intro');
    assert.equal($('#deck-b .deck-next-link').attr('aria-disabled'), 'false');
  }
  finally {
    env.close();
  }
});

test('fragment values with special characters are encoded and decoded', async () => {
  const env = loadDom(
    '<section id="café deck">' +
    '<article class="slide" data-deck-key="a&b=c?"></article>' +
    '<article class="slide" data-deck-key="next key"></article>' +
    '<a class="deck-prev-link" href="#"></a><a class="deck-next-link" href="#"></a>' +
    '</section>');
  try {
    const { w, doc } = env;
    const root = doc.getElementById('café deck');
    const c = env.$.deck.create(root, {});
    const prev = env.$(root.querySelector('.deck-prev-link'));
    c.go(1); // 'next key'
    const href = prev.attr('href');
    assert.ok(href.indexOf('#deck=caf%C3%A9%20deck&slide=a%26b%3Dc%3F') !== -1,
      'encoded href: ' + href);

    w.location.hash = '#deck=caf%C3%A9%20deck&slide=a%26b%3Dc%3F';
    await waitFor(() => c.getSlide().attr('data-deck-key') === 'a&b=c?');
    assert.equal(env.$.deck.getActiveInstance(), c);
    c.destroy();
  }
  finally {
    env.close();
  }
});

test('named fragments route only the target instance; invalid fragments leave state and ownership', async () => {
  const env = setupPair();
  try {
    const { w, doc, $, a, b } = env;
    $('#deck-a').trigger('click');

    w.location.hash = '#deck=deck-b&slide=summary';
    await waitFor(() => b.getSlide().attr('data-deck-key') === 'summary');
    assert.equal(a.getSlide().attr('data-deck-key'), 'intro');
    assert.equal($.deck.getActiveInstance(), b);
    assert.ok(!doc.getElementById('deck-a').contains(doc.activeElement), 'no focus moved into A');
    assert.ok(!doc.getElementById('deck-b').contains(doc.activeElement), 'fragment nav does not steal DOM focus');

    // Existing instance but unknown local key: no movement, no ownership change.
    w.location.hash = '#deck=deck-a&slide=missing-key';
    await sleep(40);
    assert.equal(a.getSlide().attr('data-deck-key'), 'intro');
    assert.equal(b.getSlide().attr('data-deck-key'), 'summary');
    assert.equal($.deck.getActiveInstance(), b);

    // Unknown root: same.
    w.location.hash = '#deck=does-not-exist&slide=intro';
    await sleep(40);
    assert.equal($.deck.getActiveInstance(), b);
    assert.equal(a.getSlide().attr('data-deck-key'), 'intro');

    // Valid fragment for A's nested key claims A and moves only A.
    w.location.hash = '#deck=deck-a&slide=a-point-2';
    await waitFor(() => a.getSlide().attr('data-deck-key') === 'a-point-2');
    assert.equal(b.getSlide().attr('data-deck-key'), 'summary');
    assert.equal($.deck.getActiveInstance(), a);
  }
  finally {
    env.close();
  }
});

test('a page opened directly with a named fragment restores only the target instance', () => {
  const env = loadDom(PAIR_BODY, {
    url: 'https://course.local/course.html#deck=deck-a&slide=chapter-a'
  });
  try {
    const { doc } = env;
    const a = env.$.deck.create(doc.getElementById('deck-a'), { countNested: false });
    const b = env.$.deck.create(doc.getElementById('deck-b'), { countNested: false });
    assert.equal(a.getSlide().attr('data-deck-key'), 'chapter-a', 'A restores its deep link');
    assert.equal(b.getSlide().attr('data-deck-key'), 'intro', 'B stays at its first slide');
    assert.equal(env.$.deck.getActiveInstance(), a, 'valid direct fragment claims A');
    assert.equal(env.$('#deck-a .deck-status-current').text(), '3');
    a.destroy();
    b.destroy();
  }
  finally {
    env.close();
  }
});

test('browser back and forward traverse named fragments without cross-instance changes', async () => {
  const env = setupPair();
  try {
    const { w, a, b } = env;
    w.location.hash = '#deck=deck-a&slide=chapter-a';
    await waitFor(() => a.getSlide().attr('data-deck-key') === 'chapter-a');

    w.location.hash = '#deck=deck-b&slide=chapter-b';
    await waitFor(() => b.getSlide().attr('data-deck-key') === 'chapter-b');

    w.location.hash = '#deck=deck-a&slide=summary';
    await waitFor(() => a.getSlide().attr('data-deck-key') === 'summary');

    // Back to B chapter entry: B is already there; A stays at summary.
    w.history.back();
    await waitFor(() => w.location.hash.indexOf('deck-b&slide=chapter-b') !== -1);
    await waitFor(() => b.getSlide().attr('data-deck-key') === 'chapter-b');
    assert.equal(a.getSlide().attr('data-deck-key'), 'summary');

    // Back to A chapter entry: A moves summary -> chapter-a; B untouched.
    w.history.back();
    await waitFor(() => w.location.hash.indexOf('deck-a&slide=chapter-a') !== -1);
    await waitFor(() => a.getSlide().attr('data-deck-key') === 'chapter-a');
    assert.equal(b.getSlide().attr('data-deck-key'), 'chapter-b');

    // Forward to B chapter entry.
    w.history.forward();
    await waitFor(() => w.location.hash.indexOf('deck-b&slide=chapter-b') !== -1);
    await sleep(30);
    assert.equal(a.getSlide().attr('data-deck-key'), 'chapter-a');
    assert.equal(b.getSlide().attr('data-deck-key'), 'chapter-b');

    // Forward to A summary entry.
    w.history.forward();
    await waitFor(() => w.location.hash.indexOf('deck-a&slide=summary') !== -1);
    await waitFor(() => a.getSlide().attr('data-deck-key') === 'summary');
    assert.equal(b.getSlide().attr('data-deck-key'), 'chapter-b');
  }
  finally {
    env.close();
  }
});

test('a hashchange echoing the fragment just written by programmatic go does not re-fire change', async () => {
  const env = setupPair();
  try {
    const { $, w, doc, a } = env;
    const changes = [];
    $(doc.getElementById('deck-a')).on('deck.change', (event, from, to) => {
      changes.push([from, to]);
    });
    a.go('outline'); // writes #deck=deck-a&slide=outline via replaceState
    assert.deepEqual(changes, [[0, 1]]);

    // Simulate a hashchange event carrying the exact current fragment.
    const event = $.Event('hashchange');
    event.originalEvent = { newURL: w.location.href, oldURL: 'https://course.local/course.html' };
    $(w).trigger(event);
    await sleep(40);
    assert.deepEqual(changes, [[0, 1]], 'echoed hashchange must not trigger another change');
    assert.equal(a.getSlide().attr('data-deck-key'), 'outline');
  }
  finally {
    env.close();
  }
});

test('destroy releases the instance listeners and a fresh controller can own the same root', () => {
  const env = loadDom([
    '<section id="recreate-root">',
    '  <article class="slide" data-deck-key="r0"></article>',
    '  <article class="slide" data-deck-key="r1"></article>',
    '  <article class="slide" data-deck-key="r2"></article>',
    '  <a class="deck-prev-link" href="#"></a><a class="deck-next-link" href="#"></a>',
    '  <span class="deck-status-current"></span><span class="deck-status-total"></span>',
    '</section>',
    '<section id="sib-root"><article class="slide" data-deck-key="s0"></article>',
    '<article class="slide" data-deck-key="s1"></article></section>'
  ].join(''));
  try {
    const { $, doc, w } = env;
    const root = doc.getElementById('recreate-root');
    const c1 = $.deck.create(root, {});
    const sib = $.deck.create(doc.getElementById('sib-root'), {});
    c1.go('r1');
    const tag = c1._ns.slice(1);

    const keydownNames = () => (($._data(doc, 'events') || {}).keydown || [])
      .map((h) => h.namespace || '');
    const hashNames = () => (($._data(w, 'events') || {}).hashchange || [])
      .map((h) => h.namespace || '');
    assert.ok(keydownNames().some((n) => n.indexOf(tag) !== -1), 'key listener registered');
    assert.ok(hashNames().some((n) => n.indexOf(tag) !== -1), 'hash listener registered');

    c1.destroy();
    assert.equal(c1._isDestroyed(), true);
    assert.ok(!keydownNames().some((n) => n.indexOf(tag) !== -1), 'key listeners released');
    assert.ok(!hashNames().some((n) => n.indexOf(tag) !== -1), 'hash listener released');
    assert.equal($.deck.getInstance(root), null);

    // A destroyed controller is inert and does not move the DOM.
    c1.go('r2');
    assert.equal(root.querySelector('.deck-current').getAttribute('data-deck-key'), 'r1');

    // c1's programmatic navigation left its named fragment in the URL; clear
    // it so the brand-new controller on the same root starts at slide zero.
    w.history.replaceState({}, '', 'https://course.local/course.html');

    // A brand new controller on the same root starts from progress zero.
    const c2 = $.deck.create(root, {});
    assert.notEqual(c2, c1);
    assert.equal(c2.getSlide().attr('data-deck-key'), 'r0');
    c2.go('r2');
    assert.equal(c2.getSlide().attr('data-deck-key'), 'r2');
    assert.equal(root.querySelectorAll('.deck-current').length, 1, 'no duplicate current classes');
    assert.equal(root.querySelectorAll('.deck-status-current').length, 1);

    // The sibling controller survived and still works.
    sib.go('s1');
    assert.equal(sib.getSlide().attr('data-deck-key'), 's1');

    c2.destroy();
    sib.destroy();
  }
  finally {
    env.close();
  }
});

test('a late release of a destroyed locked initialization cannot affect the recreated root', async () => {
  const env = loadDom([
    '<section id="lock-root">',
    '  <article class="slide" data-deck-key="l0"></article>',
    '  <article class="slide" data-deck-key="l1"></article>',
    '  <article class="slide" data-deck-key="l2"></article>',
    '</section>',
    '<section id="lock-sib"><article class="slide" data-deck-key="q0"></article>',
    '<article class="slide" data-deck-key="q1"></article></section>'
  ].join(''));
  try {
    const { $, doc } = env;
    const root = doc.getElementById('lock-root');
    const sib = $.deck.create(doc.getElementById('lock-sib'), {});

    let oldEvent = null;
    $(root).one('deck.beforeInit', function(event) {
      oldEvent = event;
      event.lockInit();
    });
    const d1 = $.deck.create(root, { initLockTimeout: 60000 });
    assert.equal(root.classList.contains('deck-loading'), true, 'locked deck stays hidden');
    assert.equal(root.querySelectorAll('.deck-current').length, 0, 'no states while locked');

    d1.destroy();
    // The one-shot beforeInit handler was consumed by d1; d2 initializes fully.
    const d2 = $.deck.create(root, {});
    assert.equal(d2.getSlide().attr('data-deck-key'), 'l0');
    d2.go('l1');
    assert.equal(root.querySelector('.deck-current').getAttribute('data-deck-key'), 'l1');

    // The old locked init completes late (release) and must be a no-op.
    oldEvent.releaseInit();
    await sleep(80);
    assert.equal(root.querySelector('.deck-current').getAttribute('data-deck-key'), 'l1');
    assert.equal(root.querySelectorAll('.deck-current').length, 1);
    assert.equal(root.classList.contains('deck-loading'), false);

    // The new controller still owns keyboard routing and advances exactly once.
    $(root).trigger('click');
    pressKey(env, 39);
    assert.equal(d2.getSlide().attr('data-deck-key'), 'l2');

    // Sibling remains functional throughout.
    sib.go('q1');
    assert.equal(sib.getSlide().attr('data-deck-key'), 'q1');

    d2.destroy();
    sib.destroy();
  }
  finally {
    env.close();
  }
});

test('the init lock timeout releases initialization automatically', async () => {
  const env = loadDom(
    '<section id="timeout-root"><article class="slide" data-deck-key="t0"></article>' +
    '<article class="slide" data-deck-key="t1"></article></section>');
  try {
    const { $, doc } = env;
    const root = doc.getElementById('timeout-root');
    $(root).one('deck.beforeInit', function(event) {
      event.lockInit(); // never released; the timeout must force init
    });
    const t = $.deck.create(root, { initLockTimeout: 40 });
    assert.equal(root.classList.contains('deck-loading'), true);
    await waitFor(() => !root.classList.contains('deck-loading'), 1000);
    assert.equal(root.querySelectorAll('.deck-current').length, 1);
    assert.equal(t.getSlide().attr('data-deck-key'), 't0');
    t.next();
    assert.equal(t.getSlide().attr('data-deck-key'), 't1');
    t.destroy();
  }
  finally {
    env.close();
  }
});

test('destroy inside a beforeInit handler does not invalidate sibling controllers or recreation', () => {
  const env = loadDom([
    '<section id="self-root">',
    '  <article class="slide" data-deck-key="e0"></article>',
    '  <article class="slide" data-deck-key="e1"></article>',
    '</section>',
    '<section id="self-sib"><article class="slide" data-deck-key="z0"></article>',
    '<article class="slide" data-deck-key="z1"></article></section>'
  ].join(''));
  try {
    const { $, doc } = env;
    const selfRoot = doc.getElementById('self-root');
    $(selfRoot).one('deck.beforeInit', function() {
      $.deck.getInstance(selfRoot).destroy();
    });
    const self = $.deck.create(selfRoot, {});
    assert.equal(self._isDestroyed(), true, 'self-destroyed controller is marked destroyed');

    const sib = $.deck.create(doc.getElementById('self-sib'), {});
    sib.go('z1');
    assert.equal(sib.getSlide().attr('data-deck-key'), 'z1', 'sibling controller unaffected');

    const fresh = $.deck.create(selfRoot, {});
    assert.notEqual(fresh, self);
    assert.equal(fresh.getSlide().attr('data-deck-key'), 'e0');
    fresh.next();
    assert.equal(fresh.getSlide().attr('data-deck-key'), 'e1');
    assert.equal(selfRoot.querySelectorAll('.deck-current').length, 1);

    fresh.destroy();
    sib.destroy();
  }
  finally {
    env.close();
  }
});

test('legacy $.deck pages keep document events, old #slide-id hashing and status/nav/menu extensions', async () => {
  const fixture = fs.readFileSync(path.join(ROOT, 'test', 'fixtures', 'standard.html'), 'utf8');
  const env = loadDom(fixture, { url: 'https://legacy.local/test/standard.html' });
  try {
    const { $, doc } = env;
    const changeCalls = [];
    $(doc).on('deck.change', (event, from, to) => changeCalls.push([from, to]));

    $.deck('.slide');
    assert.equal($.deck('getSlides').length, 5);
    assert.ok($.deck('getSlide').hasClass('slide1'));
    assert.ok($.deck('getSlide').hasClass('deck-current'));
    assert.equal($.deck('getOptions').selectors.statusCurrent, '.deck-status-current');

    // Status extension wired to the document default instance.
    assert.equal($('.deck-status-current').text(), '1');
    assert.equal($('.deck-status-total').text(), '5');

    // Navigation extension hrefs use the legacy bare #id form.
    assert.ok($('.deck-prev-link').attr('href').endsWith('#'),
      'legacy prev href: ' + $('.deck-prev-link').attr('href'));
    assert.ok($('.deck-next-link').attr('href').endsWith('#custom-id'),
      'legacy next href: ' + $('.deck-next-link').attr('href'));

    $('.deck-next-link').trigger('click');
    assert.equal($.deck('getSlide').attr('id'), 'custom-id');
    assert.equal($('.deck-status-current').text(), '2');

    // Menu shortcut on the document default instance.
    const menuEvent = $.Event('keydown.deckmenu');
    menuEvent.which = 77;
    $(doc).trigger(menuEvent);
    assert.ok($('.deck-container').hasClass('deck-menu'));
    $(doc).trigger(menuEvent);
    assert.ok(!$('.deck-container').hasClass('deck-menu'));

    // Document-level beforeChange cancellation still works.
    $(doc).on('deck.beforeChange', function(event) { event.preventDefault(); });
    $.deck('go', 4);
    assert.equal($.deck('getSlide').attr('id'), 'custom-id');
    $(doc).off('deck.beforeChange');

    // Old '#slide-id' fragment form is handled by the legacy default instance.
    $.deck('go', 3);
    assert.equal($.deck('getSlide').attr('id'), 'slide-3');
    env.w.location.hash = '#custom-id';
    await waitFor(() => $.deck('getSlide').attr('id') === 'custom-id');
    assert.ok(changeCalls.length > 0);

    // Legacy event parameters remain [from, to].
    const last = changeCalls[changeCalls.length - 1];
    assert.equal(last[0], 3);
    assert.equal(last[1], 1);
  }
  finally {
    env.close();
  }
});

test('the shipped two-deck example loads and runs two isolated controllers', () => {
  const examplePath = path.join(ROOT, 'examples', 'two-decks.html');
  const html = fs.readFileSync(examplePath, 'utf8');
  assert.ok(html.indexOf('id="course-deck-a"') !== -1, 'example defines root A');
  assert.ok(html.indexOf('id="course-deck-b"') !== -1, 'example defines root B');
  const createCalls = (html.match(/\$\.deck\.create\(/g) || []).length;
  assert.ok(createCalls >= 2, 'example creates both decks');
  for (const asset of ['../core/deck.core.js', '../extensions/status/deck.status.js',
    '../extensions/navigation/deck.navigation.js', '../extensions/menu/deck.menu.js',
    '../core/deck.core.css', '../extensions/menu/deck.menu.css',
    '../extensions/navigation/deck.navigation.css', '../extensions/status/deck.status.css',
    'two-decks.css']) {
    assert.ok(fs.existsSync(path.join(path.dirname(examplePath), asset)),
      'example asset exists: ' + asset);
  }

  const inlineScripts = [];
  const scriptRe = /<script\b([^>]*)>([\s\S]*?)<\/script>/g;
  let match;
  while ((match = scriptRe.exec(html)) !== null) {
    if (!/\bsrc\s*=/.test(match[1])) {
      inlineScripts.push(match[2]);
    }
  }
  const env = loadDom(html, { url: 'https://course.local/examples/two-decks.html' });
  try {
    // loadDom already evaluated jQuery/Modernizr/core/extensions; run the
    // example's own inline initialization against that same window.
    env.w.eval(inlineScripts.join('\n'));
    const a = env.w.deckInstances && env.w.deckInstances.a;
    const b = env.w.deckInstances && env.w.deckInstances.b;
    assert.ok(a && b, 'example exposes both controllers');
    assert.notEqual(a, b);
    a.go('summary');
    assert.equal(a.getSlide().attr('data-deck-key'), 'summary');
    assert.equal(b.getSlide().attr('data-deck-key'), 'intro');

    // The example toolbar menu buttons wire to their own controller.
    const buttonA = env.doc.querySelector('.dual-menu-toggle[data-target="course-deck-a"]');
    assert.ok(buttonA, 'A menu toggle button exists');
    buttonA.click();
    assert.ok(env.$('#course-deck-a').hasClass('deck-menu'));
    assert.ok(!env.$('#course-deck-b').hasClass('deck-menu'));
    a.hideMenu();
  }
  finally {
    env.close();
  }
});

test('touch swipe on a root drives only that instance', () => {
  const env = setupPair();
  try {
    const { $, a } = env;
    const root = $('#deck-a');
    root.trigger($.Event('touchstart', {
      originalEvent: { targetTouches: [{ identifier: 0, screenX: 200, screenY: 0 }] }
    }));
    const move = $.Event('touchmove');
    move.originalEvent = { changedTouches: [{ identifier: 0, screenX: 10, screenY: 0 }] };
    root.trigger(move);
    assert.equal(a.getSlide().attr('data-deck-key'), 'outline', 'swipe left advances A');
    assert.equal(env.b.getSlide().attr('data-deck-key'), 'intro', 'B unaffected by A touch');
  }
  finally {
    env.close();
  }
});

module.exports = { run, test, loadDom, PAIR_BODY };

if (require.main === module) {
  run().then((result) => {
    process.exitCode = result.failed > 0 ? 1 : 0;
  });
}
