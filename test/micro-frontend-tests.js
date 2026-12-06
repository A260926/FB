/* globals describe, it, beforeEach, afterEach */

/**
 * Multi-instance (micro-frontend) integration tests.
 *
 * Two page.js instances share one document: one owns links under "/studio",
 * the other under "/studio-preview". Every scenario is driven by a real DOM
 * MouseEvent dispatched against real anchors, including anchors rendered inside
 * an open ShadowRoot. These tests intentionally exercise the whole
 * click -> ownership -> history pipeline instead of testing URL helpers in
 * isolation.
 *
 * jsdom 11 (used by test/tests.js) has no Shadow DOM implementation, so this
 * spec runs on jsdom 22, installed under the "jsdom22" alias.
 */

(function() {
  'use strict';

  var assert = require('assert');

  // The UMD build reads document/window once while loading, mirroring how the
  // script behaves in a browser: give it a DOM before requiring it.
  var bootstrap = new (require('jsdom22').JSDOM)(
    '<!doctype html><html><body></body></html>',
    { url: 'http://example.test/' }
  );
  global.window = bootstrap.window;
  global.document = bootstrap.window.document;
  global.history = bootstrap.window.history;

  var page = require('../page.js');
  var JSDOM = require('jsdom22').JSDOM;
  var VirtualConsole = require('jsdom22').VirtualConsole;

  var ORIGIN = 'http://example.test';

  function quietConsole() {
    // Unhandled anchor clicks make jsdom report "Not implemented: navigation".
    // That is the browser-default behavior several of these tests assert on,
    // so keep the expected message out of the test output.
    var vc = new VirtualConsole();
    vc.on('jsdomError', function() {});
    return vc;
  }

  function makeDom() {
    var dom = new JSDOM(
      '<!doctype html><html><body>' +
        '<div id="light"></div>' +
        '<div id="studio-host"></div>' +
        '<div id="preview-host"></div>' +
        '</body></html>',
      { url: ORIGIN + '/', virtualConsole: quietConsole() }
    );
    var w = dom.window, d = w.document;

    // Count every history mutation so a test can prove a single click never
    // produces more than one pushState across both instances.
    w.__pushes = [];
    w.__replaces = [];
    var realPush = w.history.pushState.bind(w.history);
    var realReplace = w.history.replaceState.bind(w.history);
    w.history.pushState = function(state, title, url) {
      w.__pushes.push(String(url));
      return realPush(state, title, url);
    };
    w.history.replaceState = function(state, title, url) {
      w.__replaces.push(String(url));
      return realReplace(state, title, url);
    };
    return dom;
  }

  function anchor(d, parent, attrs, label) {
    var a = d.createElement('a');
    Object.keys(attrs).forEach(function(k) { a.setAttribute(k, attrs[k]); });
    if (label) {
      var span = d.createElement('span');
      span.className = 'label';
      span.textContent = label;
      a.appendChild(span);
    }
    parent.appendChild(a);
    return a;
  }

  function iconAnchor(d, parent, attrs) {
    // Anchor whose visible content is an inline SVG icon, not text.
    var a = anchor(d, parent, attrs, null);
    var svg = d.createElementNS('http://www.w3.org/2000/svg', 'svg');
    var path = d.createElementNS('http://www.w3.org/2000/svg', 'path');
    svg.appendChild(path);
    a.appendChild(svg);
    return a;
  }

  function click(w, node, options) {
    options = options || {};
    var event = new w.MouseEvent('click', {
      bubbles: true,
      cancelable: true,
      composed: true,
      button: options.button || 0,
      metaKey: !!options.metaKey,
      ctrlKey: !!options.ctrlKey,
      shiftKey: !!options.shiftKey
    });
    // jsdom leaves the legacy `which` property at 0; real browsers report 1 for
    // the primary button, which is what page.js's _which() inspects.
    Object.defineProperty(event, 'which', {
      value: options.which != null ? options.which : 1
    });
    if (options.shadyPath) {
      // Simulate a shady-DOM browser that only exposes e.path.
      Object.defineProperty(event, 'composedPath', { value: undefined });
      Object.defineProperty(event, 'path', { value: options.shadyPath });
    }
    node.dispatchEvent(event);
    return event;
  }

  function createInstance(win, base, hashbang, hits) {
    var p = page.create();
    p.base(base);
    p(function(ctx) {
      // catch-all so unregistered paths never reach unhandled(), which would
      // stop() the instance and break the rest of the scenario
      hits.push({ base: base, path: ctx.path, canonical: ctx.canonicalPath,
        pathname: ctx.pathname, querystring: ctx.querystring, hash: ctx.hash });
    });
    p.configure({
      window: win,
      hashbang: !!hashbang,
      popstate: false,
      click: true
    });
    return p;
  }

  describe('multiple page.js instances on one document', function() {
    var dom, w, d, studio, preview, studioHits, previewHits;

    beforeEach(function() {
      dom = makeDom();
      w = dom.window;
      d = w.document;
      studioHits = [];
      previewHits = [];
      studio = createInstance(w, '/studio', false, studioHits);
      preview = createInstance(w, '/studio-preview', false, previewHits);
    });

    afterEach(function() {
      studio.stop();
      preview.stop();
      dom.window.close();
    });

    describe('link ownership on path boundaries', function() {
      var light, studioShadow, previewShadow, shadowLinks;

      beforeEach(function() {
        light = d.getElementById('light');

        // Light-DOM links, including the prefix-collision cases.
        light.__studioDash = anchor(d, light, { href: '/studio/dashboard' }, 'studio');
        light.__previewHome = anchor(d, light, { href: '/studio-preview/home' }, 'preview');
        light.__studioExact = anchor(d, light, { href: '/studio' }, 'studio base');
        light.__previewExact = anchor(d, light, { href: '/studio-preview' }, 'preview base');
        light.__studioExtra = anchor(d, light, { href: '/studio-extra/x' }, 'neither 1');
        light.__studioX = anchor(d, light, { href: '/studiox/y' }, 'neither 2');
        light.__encoded = anchor(d, light, { href: '/studio/seg%2Fment' }, 'encoded');
        light.__encodedCross = anchor(d, light, { href: '/studio%2Fpreview/secret' }, 'encoded cross');
        light.__withQuery = anchor(d, light, { href: '/studio-preview/home?a=1&b=2' }, 'qs');
        light.__withHash = anchor(d, light, { href: '/studio/dashboard#frag' }, 'hash');

        // Open shadow roots, one per micro-frontend, each holding a text link
        // and an icon-only link.
        var studioHost = d.getElementById('studio-host');
        var previewHost = d.getElementById('preview-host');
        studioShadow = studioHost.attachShadow({ mode: 'open' });
        previewShadow = previewHost.attachShadow({ mode: 'open' });
        shadowLinks = {
          studioText: anchor(d, studioShadow, { href: '/studio/shadow/text' }, 'shadow text'),
          studioIcon: iconAnchor(d, studioShadow, { href: '/studio/shadow/icon' }),
          previewText: anchor(d, previewShadow, { href: '/studio-preview/shadow/text' }, 'shadow text'),
          previewIcon: iconAnchor(d, previewShadow, { href: '/studio-preview/shadow/icon' })
        };
      });

      it('routes /studio links only to the studio instance', function() {
        var ev = click(w, light.__studioDash);
        assert.strictEqual(ev.defaultPrevented, true);
        assert.strictEqual(studioHits.length, 1);
        assert.strictEqual(studioHits[0].path, '/dashboard');
        assert.strictEqual(previewHits.length, 0);
        assert.strictEqual(w.__pushes.length, 1);
      });

      it('does not let /studio steal /studio-preview links', function() {
        var ev = click(w, light.__previewHome);
        assert.strictEqual(ev.defaultPrevented, true);
        assert.strictEqual(previewHits.length, 1);
        assert.strictEqual(previewHits[0].path, '/home');
        assert.strictEqual(studioHits.length, 0);
        assert.strictEqual(w.__pushes.length, 1);
      });

      it('treats the base paths themselves as owned by the right instance', function() {
        click(w, light.__studioExact);
        click(w, light.__previewExact);
        assert.strictEqual(studioHits.length, 1);
        assert.strictEqual(studioHits[0].path, '/');
        assert.strictEqual(previewHits.length, 1);
        assert.strictEqual(previewHits[0].path, '/');
        assert.strictEqual(w.__pushes.length, 2);
      });

      it('ignores paths that merely share a string prefix with a base', function() {
        var ev1 = click(w, light.__studioExtra);
        var ev2 = click(w, light.__studioX);
        assert.strictEqual(ev1.defaultPrevented, false);
        assert.strictEqual(ev2.defaultPrevented, false);
        assert.strictEqual(studioHits.length, 0);
        assert.strictEqual(previewHits.length, 0);
        assert.strictEqual(w.__pushes.length, 0);
      });

      it('keeps query strings and hashes with the owning instance', function() {
        click(w, light.__withQuery);
        click(w, light.__withHash);
        assert.strictEqual(previewHits.length, 1);
        assert.strictEqual(previewHits[0].pathname, '/studio-preview/home');
        assert.strictEqual(previewHits[0].querystring, 'a=1&b=2');
        assert.strictEqual(studioHits.length, 1);
        assert.strictEqual(studioHits[0].hash, 'frag');
      });

      it('resolves the real anchor from shadow-tree text and icon clicks', function() {
        click(w, shadowLinks.studioText.querySelector('.label'));
        click(w, shadowLinks.studioIcon.querySelector('svg'));
        click(w, previewShadow.querySelector('.label'));
        click(w, shadowLinks.previewIcon.querySelector('path'));

        assert.strictEqual(studioHits.length, 2);
        assert.deepStrictEqual(
          studioHits.map(function(h) { return h.path; }).sort(),
          ['/shadow/icon', '/shadow/text']
        );
        assert.strictEqual(previewHits.length, 2);
        assert.deepStrictEqual(
          previewHits.map(function(h) { return h.path; }).sort(),
          ['/shadow/icon', '/shadow/text']
        );
        assert.strictEqual(w.__pushes.length, 4);
      });

      it('never lets a shadow link cross into the other instance', function() {
        click(w, shadowLinks.previewText.querySelector('.label'));
        assert.strictEqual(previewHits.length, 1);
        assert.strictEqual(studioHits.length, 0);

        click(w, shadowLinks.studioText.querySelector('.label'));
        assert.strictEqual(studioHits.length, 1);
        assert.strictEqual(previewHits.length, 1);
      });

      it('still finds the anchor through e.path when composedPath is missing', function() {
        var a = light.__studioDash;
        var span = a.querySelector('.label');
        var ev = click(w, span, { shadyPath: [span, a, light, d.body, d.documentElement] });
        assert.strictEqual(ev.defaultPrevented, true);
        assert.strictEqual(studioHits.length, 1);
        assert.strictEqual(previewHits.length, 0);
      });

      it('falls back to parentNode climbing without a composed path', function() {
        // An engine that exposes neither composedPath() nor e.path must still
        // reach the anchor by walking parentNode from the clicked label.
        var a = light.__previewHome;
        var span = a.querySelector('.label');
        var ev = new w.MouseEvent('click', {
          bubbles: true,
          cancelable: true,
          composed: true,
          button: 0
        });
        Object.defineProperty(ev, 'which', { value: 1 });
        Object.defineProperty(ev, 'composedPath', { value: null });
        Object.defineProperty(ev, 'path', { value: null });
        span.dispatchEvent(ev);

        assert.strictEqual(ev.defaultPrevented, true);
        assert.strictEqual(previewHits.length, 1);
        assert.strictEqual(previewHits[0].path, '/home');
        assert.strictEqual(studioHits.length, 0);
      });

      it('judges ownership on the raw encoded path, never decoding %2F into a boundary', function() {
        var ev = click(w, light.__encoded);
        assert.strictEqual(ev.defaultPrevented, true);
        assert.strictEqual(studioHits.length, 1);
        // the route path keeps the encoded segment and drops the base...
        assert.strictEqual(studioHits[0].path, '/seg%2Fment');
        // ...while the decoded pathname retains the base (Context semantics)
        assert.strictEqual(studioHits[0].pathname, '/studio/seg/ment');
        assert.strictEqual(previewHits.length, 0);
        assert.ok(w.__pushes[0].indexOf('/studio/seg%2Fment') === 0);

        // An encoded slash must not smuggle a /studio-preview path past the
        // /studio ownership check, and neither instance may claim it.
        var cross = click(w, light.__encodedCross);
        assert.strictEqual(cross.defaultPrevented, false);
        assert.strictEqual(studioHits.length, 1);
        assert.strictEqual(previewHits.length, 0);
        assert.strictEqual(w.__pushes.length, 1);
      });

      it('updates history at most once per click with two instances', function() {
        click(w, light.__studioDash);
        click(w, light.__previewHome);
        click(w, shadowLinks.studioIcon.querySelector('svg'));
        assert.strictEqual(w.__pushes.length, 3);
        assert.strictEqual(studioHits.length + previewHits.length, 3);
      });

      it('supports a base configured with a trailing slash', function() {
        studio.stop();
        preview.stop();

        var slashHits = [];
        var slash = createInstance(w, '/studio/', false, slashHits);

        var owned = anchor(d, light, { href: '/studio/dashboard' });
        var foreign = anchor(d, light, { href: '/studio-preview/home' });
        var lookalike = anchor(d, light, { href: '/studiox/y' });

        var ev1 = click(w, owned);
        assert.strictEqual(ev1.defaultPrevented, true);
        assert.strictEqual(slashHits.length, 1);
        // Context strips the base itself; canonicalPath always stays full
        assert.strictEqual(slashHits[0].canonical, '/studio/dashboard');

        // prefix lookalikes and the sibling base stay out of this instance
        assert.strictEqual(click(w, foreign).defaultPrevented, false);
        assert.strictEqual(click(w, lookalike).defaultPrevented, false);
        var encodedLookalike = anchor(d, light, { href: '/studio%2Fpreview/secret' });
        assert.strictEqual(click(w, encodedLookalike).defaultPrevented, false);
        assert.strictEqual(slashHits.length, 1);
        slash.stop();
      });
    });

    describe('preserved native behavior', function() {
      var light;
      beforeEach(function() {
        light = d.getElementById('light');
      });

      it('leaves download links alone', function() {
        var a = anchor(d, light, { href: '/studio/report.pdf', download: 'report.pdf' });
        var ev = click(w, a);
        assert.strictEqual(ev.defaultPrevented, false);
        assert.strictEqual(studioHits.length, 0);
        assert.strictEqual(w.__pushes.length, 0);
      });

      it('leaves links with a non-self target alone', function() {
        var a = anchor(d, light, { href: '/studio/dashboard', target: '_blank' });
        var ev = click(w, a);
        assert.strictEqual(ev.defaultPrevented, false);
        assert.strictEqual(studioHits.length, 0);
        assert.strictEqual(w.__pushes.length, 0);
      });

      it('leaves cross-origin links alone', function() {
        var a = anchor(d, light, { href: 'https://other.example.test/studio/dashboard' });
        var ev = click(w, a);
        assert.strictEqual(ev.defaultPrevented, false);
        assert.strictEqual(studioHits.length, 0);
        assert.strictEqual(previewHits.length, 0);
        assert.strictEqual(w.__pushes.length, 0);
      });

      ['metaKey', 'ctrlKey', 'shiftKey'].forEach(function(modifier) {
        it('leaves ' + modifier + ' modified clicks alone', function() {
          var a = anchor(d, light, { href: '/studio/dashboard' });
          var mods = {};
          mods[modifier] = true;
          var ev = click(w, a, mods);
          assert.strictEqual(ev.defaultPrevented, false);
          assert.strictEqual(studioHits.length, 0);
          assert.strictEqual(w.__pushes.length, 0);
        });
      });

      it('ignores non-primary mouse buttons', function() {
        var a = anchor(d, light, { href: '/studio/dashboard' });
        var ev = click(w, a, { button: 2, which: 3 });
        assert.strictEqual(ev.defaultPrevented, false);
        assert.strictEqual(studioHits.length, 0);
      });

      it('respects an event another listener already preventDefaulted', function() {
        var a = anchor(d, light, { href: '/studio/dashboard' });
        var blocker = function(e) { e.preventDefault(); };
        d.addEventListener('click', blocker, true);
        var ev = click(w, a);
        d.removeEventListener('click', blocker, true);
        assert.strictEqual(ev.defaultPrevented, true);
        assert.strictEqual(studioHits.length, 0);
        assert.strictEqual(previewHits.length, 0);
        assert.strictEqual(w.__pushes.length, 0);
      });

      it('ignores clicks that do not resolve to an anchor', function() {
        var ev = click(w, light);
        assert.strictEqual(ev.defaultPrevented, false);
        assert.strictEqual(studioHits.length, 0);
      });
    });

    describe('instance lifecycle', function() {
      it('keeps the surviving instance working after one is unloaded', function() {
        var light = d.getElementById('light');
        var studioLink = anchor(d, light, { href: '/studio/dashboard' });
        var previewLink = anchor(d, light, { href: '/studio-preview/home' });

        preview.stop();

        var previewEv = click(w, previewLink);
        assert.strictEqual(previewEv.defaultPrevented, false);
        assert.strictEqual(previewHits.length, 0);

        var studioEv = click(w, studioLink);
        assert.strictEqual(studioEv.defaultPrevented, true);
        assert.strictEqual(studioHits.length, 1);
        assert.strictEqual(w.__pushes.length, 1);

        // stopping twice must be harmless
        preview.stop();
      });

      it('detaches listeners even when start/dispatch never ran', function() {
        var light = d.getElementById('light');
        var adminHits = [];
        var admin = createInstance(w, '/admin', false, adminHits);
        // configure() attached the document click listener, but start() with
        // dispatch:false keeps _running false; stop() must still clean up.
        admin.stop();

        var a = anchor(d, light, { href: '/admin/panel' });
        var ev = click(w, a);
        assert.strictEqual(ev.defaultPrevented, false);
        assert.strictEqual(adminHits.length, 0);
      });
    });

    describe('hashbang instances', function() {
      var hashStudio, hashPreview, hashStudioHits, hashPreviewHits, light;

      beforeEach(function() {
        studio.stop();
        preview.stop();
        light = d.getElementById('light');
        hashStudioHits = [];
        hashPreviewHits = [];
        hashStudio = createInstance(w, '/studio', true, hashStudioHits);
        hashPreview = createInstance(w, '/studio-preview', true, hashPreviewHits);
      });

      afterEach(function() {
        hashStudio.stop();
        hashPreview.stop();
      });

      it('routes hashbang links by each instance own base', function() {
        // canonical page.js hashbang URLs: base immediately followed by "#!".
        var studioLink = anchor(d, light, { href: '/studio#!/dashboard' });
        var previewLink = anchor(d, light, { href: '/studio-preview#!/home' });

        click(w, studioLink);
        click(w, previewLink);

        assert.strictEqual(hashStudioHits.length, 1);
        assert.strictEqual(hashStudioHits[0].path, '/dashboard');
        assert.strictEqual(hashPreviewHits.length, 1);
        assert.strictEqual(hashPreviewHits[0].path, '/home');
        assert.strictEqual(w.__pushes.length, 2);
      });

      it('refuses hashbang links outside the instance base despite prefix overlap', function() {
        var stolen = anchor(d, light, { href: '/studio-preview#!/home' });
        var ev = click(w, stolen);
        assert.strictEqual(ev.defaultPrevented, true);
        assert.strictEqual(hashPreviewHits.length, 1);
        assert.strictEqual(hashStudioHits.length, 0);

        var foreign = anchor(d, light, { href: '/elsewhere#!/x' });
        var ev2 = click(w, foreign);
        assert.strictEqual(ev2.defaultPrevented, false);
        assert.strictEqual(hashStudioHits.length, 0);
        assert.strictEqual(hashPreviewHits.length, 1);
      });

      it('keeps encoded segments inside the hashbang owning instance', function() {
        var encoded = anchor(d, light, { href: '/studio#!/seg%2Fment' });
        var ev = click(w, encoded);
        assert.strictEqual(ev.defaultPrevented, true);
        assert.strictEqual(hashStudioHits.length, 1);
        assert.strictEqual(hashStudioHits[0].path, '/seg%2Fment');
        assert.strictEqual(hashPreviewHits.length, 0);
      });
    });
  });
}).call(this);
