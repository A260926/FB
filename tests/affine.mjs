// tests/affine.mjs — real-Chrome checks for the opt-in affine camera mode.
//
// Exports exactly { geometry, coordinates, fit, handoff }; each case receives
// { check, page } and issues observational boolean checks against the live
// review page driven through the same CDP page handle as tools/run.mjs target.
//
// The page exposes window.views / window.remount(kind, affine=true) /
// window.drawing. All geometry assertions read real node geometry
// (getBoundingClientRect / getScreenCTM / applied matrix strings), never the
// camera model alone.

const KINDS = ['dom', 'svg'];
const FRAME_TOL = 0.8; // px tolerance for real browser layout + CDP timing

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function waitFrames(page, n = 2) {
  await page.evaluate(async (count) => {
    for (let i = 0; i < count; i++) {
      await new Promise((resolve) => requestAnimationFrame(resolve));
    }
  }, n);
}

async function mount(page, kind, affine = true) {
  await page.evaluate(({ kind, affine }) => {
    window.remount(kind, affine);
    const v = window.views[kind];
    v.host.scrollLeft = 0;
    v.host.scrollTop = 0;
  }, { kind, affine });
  await waitFrames(page, 3);
}

function parseMatrix6(text) {
  if (!text) return null;
  const nums = [...String(text).matchAll(/-?\d*\.?\d+(?:e[-+]?\d+)?/gi)].map((m) => Number(m[0]));
  if (nums.length < 6) return null;
  const [a, b, c, d, e, f] = nums.slice(-6);
  return { a, b, c, d, e, f };
}

// Measure the real client-space basis of the camera target's drawing axes:
// ex = screen displacement of drawing (1,0) minus (0,0), ey likewise.
async function measureBasis(page, kind) {
  return page.evaluate((kind) => {
    const v = window.views[kind];
    if (kind === 'svg') {
      const ctm = v.target.getScreenCTM();
      const o = new DOMPoint(0, 0).matrixTransform(ctm);
      const ex = new DOMPoint(1, 0).matrixTransform(ctm);
      const ey = new DOMPoint(0, 1).matrixTransform(ctm);
      return { ox: o.x, oy: o.y, exx: ex.x - o.x, exy: ex.y - o.y, eyx: ey.x - o.x, eyy: ey.y - o.y };
    }
    const probe = (x, y) => {
      const n = document.createElement('i');
      Object.assign(n.style, { position: 'absolute', left: x + 'px', top: y + 'px', width: '0', height: '0', margin: '0', padding: '0', border: '0', pointerEvents: 'none' });
      v.target.append(n);
      const r = n.getBoundingClientRect();
      n.remove();
      return { x: r.left, y: r.top };
    };
    const o = probe(0, 0);
    const ex = probe(1, 0);
    const ey = probe(0, 1);
    return { ox: o.x, oy: o.y, exx: ex.x - o.x, exy: ex.y - o.y, eyx: ey.x - o.x, eyy: ey.y - o.y };
  }, kind);
}

// Map a client point to drawing coordinates (independent of the camera math).
async function clientToWorld(page, kind, x, y) {
  return page.evaluate(({ kind, x, y }) => {
    const v = window.views[kind];
    if (kind === 'svg') {
      const w = new DOMPoint(x, y).matrixTransform(v.target.getScreenCTM().inverse());
      return { x: w.x, y: w.y };
    }
    const probe = (a, b) => {
      const n = document.createElement('i');
      Object.assign(n.style, { position: 'absolute', left: a + 'px', top: b + 'px', width: '0', height: '0', margin: '0', padding: '0', border: '0', pointerEvents: 'none' });
      v.target.append(n);
      const r = n.getBoundingClientRect();
      n.remove();
      return { x: r.left, y: r.top };
    };
    const a = probe(0, 0), b = probe(1, 0), c = probe(0, 1);
    const basis = new DOMMatrix([b.x - a.x, b.y - a.y, c.x - a.x, c.y - a.y, a.x, a.y]);
    const w = new DOMPoint(x, y).matrixTransform(basis.inverse());
    return { x: w.x, y: w.y };
  }, { kind, x, y });
}

// Map a drawing point to current client coordinates via real rendered geometry.
async function worldToClient(page, kind, w) {
  return page.evaluate(({ kind, w }) => {
    const v = window.views[kind];
    if (kind === 'svg') {
      const p = new DOMPoint(w.x, w.y).matrixTransform(v.target.getScreenCTM());
      return { x: p.x, y: p.y };
    }
    const n = document.createElement('i');
    Object.assign(n.style, { position: 'absolute', left: w.x + 'px', top: w.y + 'px', width: '0', height: '0', margin: '0', padding: '0', border: '0', pointerEvents: 'none' });
    v.target.append(n);
    const r = n.getBoundingClientRect();
    n.remove();
    return { x: r.left, y: r.top };
  }, { kind, w });
}

async function ownerCenterClient(page, kind) {
  return page.evaluate((kind) => {
    const v = window.views[kind];
    v.host.scrollIntoView({ block: 'center' });
    const r = v.owner.getBoundingClientRect();
    return { x: r.left + r.width / 2, y: r.top + r.height / 2, rect: { left: r.left, top: r.top, width: r.width, height: r.height } };
  }, kind);
}

// ---------------------------------------------------------------------------
// geometry: real rendered matrix composition, clockwise sign, anchor and the
// preservation of the two controllers' external chains.
// ---------------------------------------------------------------------------
export async function geometry({ check, page }) {
  for (const kind of KINDS) {
    await mount(page, kind, true);
    const b0 = await measureBasis(page, kind);
    const anchor0 = await page.evaluate((kind) => window.views[kind].screenPoint('anchor'), kind);

    // Rotate +90 degrees about the real anchor screen point through the app
    // wrapper (client coordinates -> owner-relative convention inside).
    await page.evaluate(({ kind, x, y }) => {
      window.views[kind].rotateClient(x, y, Math.PI / 2);
    }, { kind, x: anchor0.x, y: anchor0.y });
    await waitFrames(page, 3);

    const state = await page.evaluate((kind) => {
      const v = window.views[kind];
      const model = { ...v.camera.getTransform() };
      const matrixText = kind === 'svg' ? v.target.getAttribute('transform') : v.target.style.transform;
      return { model, matrixText, initial: v.initial, viewBox: v.owner.getAttribute('viewBox'), parentTransform: v.parent.getAttribute('transform'), ownerTransform: v.owner.style.transform };
    }, kind);
    const m = parseMatrix6(state.matrixText);

    check(Math.abs(state.model.angle - Math.PI / 2) < 1e-12, kind + ' geometry stores absolute angle PI/2');
    check(Math.abs(state.model.scale - 1) < 1e-12, kind + ' geometry rotation keeps scale');
    check(!!m && Math.abs(m.a) < 1e-9 && Math.abs(m.b - 1) < 1e-9 && Math.abs(m.c + 1) < 1e-9 && Math.abs(m.d) < 1e-9,
      kind + ' geometry applied matrix is T S R(+90) with clockwise fields a=0 b=1 c=-1 d=0 (got ' + state.matrixText + ')');

    const b1 = await measureBasis(page, kind);
    // Through any fixed outer affine, R(+90) maps the old x-axis basis column
    // onto the old y-axis column and the old y column onto -x.
    check(Math.hypot(b1.exx - b0.eyx, b1.exy - b0.eyy) < FRAME_TOL,
      kind + ' geometry +90 clockwise maps drawing x axis onto previous y axis in real pixels');
    check(Math.hypot(b1.eyx + b0.exx, b1.eyy + b0.exy) < FRAME_TOL,
      kind + ' geometry +90 clockwise maps drawing y axis onto previous -x axis in real pixels');

    const anchor1 = await page.evaluate((kind) => window.views[kind].screenPoint('anchor'), kind);
    check(Math.hypot(anchor1.x - anchor0.x, anchor1.y - anchor0.y) < FRAME_TOL,
      kind + ' geometry pivot anchor stays at its observed screen point');

    if (kind === 'svg') {
      check(state.viewBox === state.initial.viewBox && state.parentTransform === state.initial.parentTransform,
        'svg geometry keeps original non-square viewBox and parent g transform');
    } else {
      check(state.ownerTransform === state.initial.ownerTransform,
        'dom geometry keeps the owner CSS shear/translation untouched');
    }
  }
}

// ---------------------------------------------------------------------------
// coordinates: owner-relative screen-axis convention survives outer shear and
// scrolling; production mouse drag, single-finger pan and two-finger pinch
// all enter through the real listeners and keep their anchors.
// ---------------------------------------------------------------------------
export async function coordinates({ check, page }) {
  for (const kind of KINDS) {
    // --- outer scroll changes client geometry but rotation stays anchored ---
    await mount(page, kind, true);
    const scrollInfo = await page.evaluate((kind) => {
      const v = window.views[kind];
      const before = v.owner.getBoundingClientRect();
      v.host.scrollLeft = 140;
      v.host.scrollTop = 70;
      const after = v.owner.getBoundingClientRect();
      const anchor = v.screenPoint('anchor');
      return { beforeLeft: before.left, afterLeft: after.left, anchor };
    }, kind);
    await waitFrames(page, 2);
    check(scrollInfo.afterLeft < scrollInfo.beforeLeft - 20, kind + ' coordinates inner scroll actually shifts owner on screen');

    const anchorScrolled = await page.evaluate((kind) => window.views[kind].screenPoint('anchor'), kind);
    await page.evaluate(({ kind, x, y }) => {
      window.views[kind].rotateClient(x, y, 0.42);
    }, { kind, x: anchorScrolled.x, y: anchorScrolled.y });
    await waitFrames(page, 3);
    const anchorRot = await page.evaluate((kind) => window.views[kind].screenPoint('anchor'), kind);
    check(Math.hypot(anchorRot.x - anchorScrolled.x, anchorRot.y - anchorScrolled.y) < FRAME_TOL,
      kind + ' coordinates rotate anchor holds after scrolling and outer shear');

    // --- native CDP mouse drag follows client displacement under scroll ---
    await mount(page, kind, true);
    await page.evaluate((kind) => {
      const v = window.views[kind];
      v.host.scrollLeft = 60;
      v.host.scrollTop = 40;
    }, kind);
    await waitFrames(page, 2);
    const drag = await page.evaluate((kind) => {
      const v = window.views[kind];
      const r = v.owner.getBoundingClientRect();
      return { x: r.left + r.width * 0.5, y: r.top + r.height * 0.5, before: v.screenPoint('anchor') };
    }, kind);
    await page.mouse('mousePressed', drag.x, drag.y, { button: 'left', buttons: 1, clickCount: 1 });
    await page.mouse('mouseMoved', drag.x + 30, drag.y - 18, { button: 'left', buttons: 1 });
    await page.mouse('mouseReleased', drag.x + 30, drag.y - 18, { button: 'left', buttons: 0, clickCount: 1 });
    await waitFrames(page, 3);
    const dragged = await page.evaluate((kind) => window.views[kind].screenPoint('anchor'), kind);
    check(Math.hypot(dragged.x - drag.before.x - 30, dragged.y - drag.before.y + 18) < 1.0,
      kind + ' coordinates native mouse drag follows (30,-18) client px through shear/scroll');

    // --- real single-finger touch pan ---
    await mount(page, kind, true);
    const t1 = await ownerCenterClient(page, kind);
    const touchBefore = await page.evaluate((kind) => window.views[kind].screenPoint('anchor'), kind);
    const tx = t1.x, ty = t1.y;
    await page.touch('touchStart', [{ x: tx, y: ty, id: 7 }]);
    await page.touch('touchMove', [{ x: tx + 22, y: ty + 14, id: 7 }]);
    await page.touch('touchMove', [{ x: tx + 40, y: ty + 26, id: 7 }]);
    await page.touch('touchEnd', []);
    await waitFrames(page, 3);
    const touchAfter = await page.evaluate((kind) => window.views[kind].screenPoint('anchor'), kind);
    check(Math.hypot(touchAfter.x - touchBefore.x - 40, touchAfter.y - touchBefore.y - 26) < 2.0,
      kind + ' coordinates single-finger touch pan follows the finger displacement');

    // --- real two-finger pinch zooms about the midpoint drawing point ---
    await mount(page, kind, true);
    const c = await ownerCenterClient(page, kind);
    const cx = c.x, cy = c.y;
    const worldUnderMid = await clientToWorld(page, kind, cx, cy);
    await page.touch('touchStart', [{ x: cx - 70, y: cy, id: 11 }, { x: cx + 70, y: cy, id: 12 }]);
    await page.touch('touchMove', [{ x: cx - 105, y: cy, id: 11 }, { x: cx + 105, y: cy, id: 12 }]);
    await page.touch('touchEnd', []);
    await waitFrames(page, 3);
    const pinch = await page.evaluate((kind) => {
      const v = window.views[kind];
      return { scale: v.camera.getTransform().scale, angle: v.camera.getTransform().angle };
    }, kind);
    const midAfter = await worldToClient(page, kind, worldUnderMid);
    check(Math.abs(pinch.scale - 1.5) < 1e-6 && Math.abs(pinch.angle) < 1e-12,
      kind + ' coordinates two-finger pinch applies the 140->210 distance ratio to camera scale');
    check(Math.hypot(midAfter.x - cx, midAfter.y - cy) < 1.5,
      kind + ' coordinates pinch keeps the drawing point under the two-finger midpoint fixed');
  }
}

// ---------------------------------------------------------------------------
// fit: rotated rectangle framing into the real owner content box (including SVG
// letterboxing), maxZoom clamping, minZoom RangeError and validation before
// mutation.
// ---------------------------------------------------------------------------
export async function fit({ check, page }) {
  for (const kind of KINDS) {
    await mount(page, kind, true);
    const anchor = await page.evaluate((kind) => window.views[kind].screenPoint('anchor'), kind);
    await page.evaluate(({ kind, x, y }) => {
      window.views[kind].rotateClient(x, y, 0.6);
    }, { kind, x: anchor.x, y: anchor.y });
    await waitFrames(page, 2);

    await page.evaluate((kind) => window.views[kind].fit(), kind);
    await waitFrames(page, 3);

    const metrics = await page.evaluate((kind) => {
      const v = window.views[kind];
      const rect = window.drawing.fit;
      const corners = [[rect.left, rect.top], [rect.right, rect.top], [rect.right, rect.bottom], [rect.left, rect.bottom]];
      const coords = [];
      if (kind === 'svg') {
        const r = v.owner.getBoundingClientRect();
        for (const [x, y] of corners) {
          const p = new DOMPoint(x, y).matrixTransform(v.target.getScreenCTM());
          coords.push({ x: p.x - r.left, y: p.y - r.top });
        }
      } else {
        const at = (x, y) => {
          const n = document.createElement('i');
          Object.assign(n.style, { position: 'absolute', left: x + 'px', top: y + 'px', width: '0', height: '0' });
          v.target.append(n);
          const s = n.getBoundingClientRect();
          n.remove();
          return { x: s.left, y: s.top };
        };
        const screen = corners.map(([x, y]) => at(x, y));
        const probe = (lx, ly) => {
          const p = document.createElement('i');
          Object.assign(p.style, { position: 'absolute', left: lx + 'px', top: ly + 'px', width: '0', height: '0' });
          v.owner.append(p);
          const r = p.getBoundingClientRect();
          p.remove();
          return { x: r.left, y: r.top };
        };
        const a = probe(0, 0), b = probe(100, 0), c = probe(0, 100);
        const basis = new DOMMatrix([(b.x - a.x) / 100, (b.y - a.y) / 100, (c.x - a.x) / 100, (c.y - a.y) / 100, a.x, a.y]);
        for (const s of screen) {
          const p = new DOMPoint(s.x, s.y).matrixTransform(basis.inverse());
          coords.push({ x: p.x, y: p.y });
        }
      }
      const xs = coords.map((p) => p.x), ys = coords.map((p) => p.y);
      return {
        left: Math.min(...xs), right: Math.max(...xs), top: Math.min(...ys), bottom: Math.max(...ys),
        width: 440, height: 300, angle: v.camera.getTransform().angle, scale: v.camera.getTransform().scale
      };
    }, kind);

    check(metrics.left >= -0.6 && metrics.top >= -0.6 && metrics.right <= 440.6 && metrics.bottom <= 300.6,
      kind + ' fit all four rotated corners stay inside the 440x300 owner content box');
    check(Math.abs(metrics.left + metrics.right - 440) < 0.8 && Math.abs(metrics.top + metrics.bottom - 300) < 0.8,
      kind + ' fit centers the projected rectangle in the content box');
    check(Math.min(Math.abs(metrics.right - metrics.left - 440), Math.abs(metrics.bottom - metrics.top - 300)) < 1.0,
      kind + ' fit is tight against at least one content-box dimension');
    check(Math.abs(metrics.angle - 0.6) < 1e-9, kind + ' fit preserves the current rotation angle');

    if (kind === 'svg') {
      const letterbox = await page.evaluate((kind) => {
        const v = window.views[kind];
        const r = v.owner.getBoundingClientRect();
        const m = v.owner.getScreenCTM();
        const map = (x, y) => new DOMPoint(x, y).matrixTransform(m);
        const a = map(-40, -30), b = map(860, 470);
        return { w: b.x - a.x, h: b.y - a.y, topOffset: a.y - r.top };
      }, kind);
      check(Math.abs(letterbox.w - 440) < 1.5 && Math.abs(letterbox.h - 244.444) < 1.5 && Math.abs(letterbox.topOffset - 27.778) < 1.5,
        'svg fit uses the full root client area while viewBox meet keeps its non-square letterbox (' + JSON.stringify(letterbox) + ')');
    }

    // Zoom limits and pre-mutation validation on a fresh camera.
    const errors = await page.evaluate((kind) => {
      const v = window.views[kind];
      const out = { limited: null, minRange: null, badRect: null, badAngle: null, singularRotate: null, singularFit: null, unchanged: false };
      v.camera.setMaxZoom(0.3);
      v.fit();
      out.limited = v.camera.getTransform().scale;
      v.camera.setMaxZoom(8);
      v.camera.setMinZoom(10);
      const snap = JSON.stringify({ ...v.camera.getTransform() });
      try { v.fit(); } catch (e) { out.minRange = e && e.constructor ? e.constructor.name : String(e); }
      try { v.camera.showRectangle({ left: 0, top: 0, right: 100, bottom: 0 }); } catch (e) { out.badRect = e && e.constructor ? e.constructor.name : String(e); }
      try { v.camera.rotateTo(0, 0, NaN); } catch (e) { out.badAngle = e && e.constructor ? e.constructor.name : String(e); }
      out.unchanged = JSON.stringify({ ...v.camera.getTransform() }) === snap;
      const original = kind === 'dom' ? v.owner.style.transform : v.parent.getAttribute('transform');
      if (kind === 'dom') v.owner.style.transform = 'matrix(0,0,0,1,0,0)';
      else v.parent.setAttribute('transform', 'matrix(0 0 0 1 0 0)');
      try { v.camera.rotateTo(0, 0, 0.5); } catch (e) { out.singularRotate = e && e.constructor ? e.constructor.name : String(e); }
      try { v.fit(); } catch (e) { out.singularFit = e && e.constructor ? e.constructor.name : String(e); }
      out.unchangedAfterSingular = JSON.stringify({ ...v.camera.getTransform() }) === snap;
      if (kind === 'dom') v.owner.style.transform = original;
      else v.parent.setAttribute('transform', original);
      v.camera.setMinZoom(0.05);
      return out;
    }, kind);
    check(Math.abs(errors.limited - 0.3) < 1e-9, kind + ' fit scale is capped by maxZoom (got ' + errors.limited + ')');
    check(errors.minRange === 'RangeError' && errors.unchanged, kind + ' fit below minZoom throws RangeError before changing camera');
    check(errors.badRect === 'TypeError' && errors.badAngle === 'TypeError', kind + ' invalid rectangle/angle throw TypeError before mutation');
    check(errors.singularRotate === 'RangeError' && errors.singularFit === 'RangeError' && errors.unchangedAfterSingular,
      kind + ' singular outer mapping makes rotateTo/showRectangle throw RangeError and preserves camera');
  }
}

// ---------------------------------------------------------------------------
// handoff: rotateTo and showRectangle take over running smooth animations from
// the currently presented state, cancel stale writes and keep emitting
// transform notifications.
// ---------------------------------------------------------------------------
export async function handoff({ check, page }) {
  for (const kind of KINDS) {
    await mount(page, kind, true);

    // --- rotateTo takes over concurrent smoothZoomAbs + smoothMoveTo ---
    await page.evaluate((kind) => {
      const v = window.views[kind];
      window.__handoffEvents = 0;
      v.camera.on('transform', () => { window.__handoffEvents += 1; });
      const r = v.owner.getBoundingClientRect();
      v.camera.smoothZoomAbs(r.width * 0.5, r.height * 0.5, 2.4);
      v.camera.smoothMoveTo(140, 100);
    }, kind);
    await waitFrames(page, 2);

    const mid = await page.evaluate((kind) => {
      const v = window.views[kind];
      return { model: { ...v.camera.getTransform() }, before: v.screenPoint('anchor'), events: window.__handoffEvents };
    }, kind);
    const evBefore = mid.events;
    await page.evaluate(({ kind, x, y }) => {
      window.views[kind].rotateClient(x, y, -0.5);
    }, { kind, x: mid.before.x, y: mid.before.y });
    await waitFrames(page, 3);
    const after = await page.evaluate((kind) => {
      const v = window.views[kind];
      return { anchor: v.screenPoint('anchor'), model: { ...v.camera.getTransform() }, events: window.__handoffEvents };
    }, kind);
    await sleep(550); // longer than the 400ms amator duration; cancelled loops must stay silent
    const late = await page.evaluate((kind) => {
      const v = window.views[kind];
      return { anchor: v.screenPoint('anchor'), model: { ...v.camera.getTransform() } };
    }, kind);

    check(Math.hypot(mid.before.x - after.anchor.x, mid.before.y - after.anchor.y) < FRAME_TOL,
      kind + ' handoff rotate pivots from the animation-presented anchor position');
    check(Math.abs(after.model.angle + 0.5) < 1e-9 && Math.abs(after.model.scale - mid.model.scale) < 1e-12,
      kind + ' handoff rotate stores absolute angle and preserves the in-flight scale');
    check(after.events > evBefore, kind + ' handoff rotate schedules a display frame and emits transform');
    check(Math.hypot(after.anchor.x - late.anchor.x, after.anchor.y - late.anchor.y) < FRAME_TOL &&
      Math.abs(late.model.angle + 0.5) < 1e-9 &&
      Math.abs(late.model.scale - after.model.scale) < 1e-12 &&
      late.model.x === after.model.x && late.model.y === after.model.y,
      kind + ' handoff cancelled smooth animations cannot overwrite the rotation afterwards');

    // --- showRectangle takes over smoothZoom (relative) + smoothMoveTo ---
    await mount(page, kind, true);
    await page.evaluate((kind) => {
      const v = window.views[kind];
      window.__fitEvents = 0;
      v.camera.on('transform', () => { window.__fitEvents += 1; });
      const r = v.owner.getBoundingClientRect();
      v.camera.smoothZoom(r.width * 0.5, r.height * 0.5, 1.6);
      v.camera.smoothMoveTo(120, 90);
    }, kind);
    await waitFrames(page, 2);
    const ev0 = await page.evaluate(() => window.__fitEvents || 0);
    await page.evaluate((kind) => window.views[kind].fit(), kind);
    await waitFrames(page, 3);
    const fitAfter = await page.evaluate((kind) => {
      const v = window.views[kind];
      return { anchor: v.screenPoint('anchor'), model: { ...v.camera.getTransform() }, events: window.__fitEvents };
    }, kind);
    await sleep(520);
    const fitLate = await page.evaluate((kind) => ({ anchor: window.views[kind].screenPoint('anchor'), model: { ...window.views[kind].camera.getTransform() } }), kind);

    check(fitAfter.events > ev0 && fitAfter.model.scale > 0 && fitAfter.model.scale < 2.2,
      kind + ' handoff fit emits transform and commits its own fit scale instead of the zoom animation target');
    check(Math.hypot(fitAfter.anchor.x - fitLate.anchor.x, fitAfter.anchor.y - fitLate.anchor.y) < FRAME_TOL &&
      fitLate.model.scale === fitAfter.model.scale && fitLate.model.x === fitAfter.model.x && fitLate.model.y === fitAfter.model.y,
      kind + ' handoff fit cancels running animations and keeps the framed camera stable');

    // The takeover fit must really have placed the drawing fit rectangle
    // inside the owner content frame (observed through rendered geometry).
    const corners = await page.evaluate((kind) => {
      const v = window.views[kind];
      const rect = window.drawing.fit;
      const pts = [[rect.left, rect.top], [rect.right, rect.top], [rect.right, rect.bottom], [rect.left, rect.bottom]];
      const out = [];
      if (kind === 'svg') {
        const r = v.owner.getBoundingClientRect();
        for (const [x, y] of pts) {
          const p = new DOMPoint(x, y).matrixTransform(v.target.getScreenCTM());
          out.push({ x: p.x - r.left, y: p.y - r.top });
        }
      } else {
        const at = (x, y) => {
          const n = document.createElement('i');
          Object.assign(n.style, { position: 'absolute', left: x + 'px', top: y + 'px', width: '0', height: '0' });
          v.target.append(n);
          const s = n.getBoundingClientRect();
          n.remove();
          return { x: s.left, y: s.top };
        };
        const screen = pts.map(([x, y]) => at(x, y));
        const probe = (lx, ly) => {
          const p = document.createElement('i');
          Object.assign(p.style, { position: 'absolute', left: lx + 'px', top: ly + 'px', width: '0', height: '0' });
          v.owner.append(p);
          const r = p.getBoundingClientRect();
          p.remove();
          return { x: r.left, y: r.top };
        };
        const a = probe(0, 0), b = probe(100, 0), c = probe(0, 100);
        const basis = new DOMMatrix([(b.x - a.x) / 100, (b.y - a.y) / 100, (c.x - a.x) / 100, (c.y - a.y) / 100, a.x, a.y]);
        for (const s of screen) {
          const p = new DOMPoint(s.x, s.y).matrixTransform(basis.inverse());
          out.push({ x: p.x, y: p.y });
        }
      }
      const xs = out.map((p) => p.x), ys = out.map((p) => p.y);
      return { left: Math.min(...xs), right: Math.max(...xs), top: Math.min(...ys), bottom: Math.max(...ys) };
    }, kind);
    check(corners.left >= -0.8 && corners.top >= -0.8 && corners.right <= 440.8 && corners.bottom <= 300.8 &&
      Math.abs(corners.left + corners.right - 440) < 1.2 && Math.abs(corners.top + corners.bottom - 300) < 1.2,
      kind + ' handoff fit leaves the rotated rectangle framed and centered in the content box');
  }
}

export const cases = { geometry, coordinates, fit, handoff };
