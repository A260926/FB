// State-recording example for FBO.bindScope() / FBO.switchInScope().
//
// It runs the REAL litegl FBO class against two mock GL contexts (one WebGL1, one WebGL2) that
// record every bindFramebuffer/viewport call and keep their own binding/viewport state. No browser
// and no GPU are involved. The script records read/draw bindings, viewport, FBO.current and the
// texture attachment-occupation flag at scope entry, switch and exit, and covers:
//   - nested scopes rebinding the same FBO and switchInScope() to another FBO,
//   - an exception thrown inside an inner scope (outer state must survive),
//   - reusing the same FBO for a successful draw afterwards,
//   - WebGL2 READ_FRAMEBUFFER / DRAW_FRAMEBUFFER restored separately when they differed,
//   - two interleaved canvas contexts restoring the correct context and each other's state.
//
// Run: node task_support/fbo-scope-example.mjs
import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import { readFileSync, existsSync } from 'node:fs';
import { runInThisContext } from 'node:vm';

const root = new URL('../', import.meta.url);
runInThisContext(readFileSync(new URL('external/gl-matrix.js', root), 'utf8'));
registerHooks({
  resolve(s, ctx, next) {
    if (s.startsWith('.') && ctx.parentURL && !s.endsWith('.ts') && !s.endsWith('.js')) {
      const u = new URL(s + '.ts', ctx.parentURL);
      if (u.href.startsWith(root.href) && existsSync(u)) return next(u.href, ctx);
    }
    return next(s, ctx);
  },
});
const { FBO } = await import('../src/fbo.ts');
const { Texture } = await import('../src/texture.ts');

// ---------------------------------------------------------------------------
// Recording mock GL contexts
// ---------------------------------------------------------------------------

const TARGET_NAMES = {
  [0x8d40]: 'FRAMEBUFFER',
  [0x8ca8]: 'READ_FRAMEBUFFER',
  [0x8ca9]: 'DRAW_FRAMEBUFFER',
};
const hname = (v) => (v ? v.name : 'null');

function createMockGL({ id, version, initialViewport }) {
  const calls = [];
  const gl = {
    context_id: id,
    webgl_version: version,
    canvas: { id: `canvas-${id}` },
    extensions: {},

    FRAMEBUFFER: 0x8d40,
    READ_FRAMEBUFFER: 0x8ca8,
    DRAW_FRAMEBUFFER: 0x8ca9,
    FRAMEBUFFER_BINDING: 0x8ca6,
    READ_FRAMEBUFFER_BINDING: 0x8ca8,
    DRAW_FRAMEBUFFER_BINDING: 0x8ca9,

    viewport_data: new Float32Array(initialViewport),
    //target -> currently bound framebuffer handler
    _bound: { [0x8d40]: null, [0x8ca8]: null, [0x8ca9]: null },

    getParameter(p) {
      if (p === this.FRAMEBUFFER_BINDING)
        return this.webgl_version === 2 ? this._bound[0x8ca9] : this._bound[0x8d40];
      return this._bound[p] ?? null;
    },

    bindFramebuffer(target, handler) {
      //real GL semantics: binding plain FRAMEBUFFER sets both WebGL2 targets as well
      this._bound[target] = handler;
      if (target === 0x8d40 && this.webgl_version === 2) {
        this._bound[0x8ca8] = handler;
        this._bound[0x8ca9] = handler;
      }
      calls.push(`gl${id}.bindFramebuffer(${TARGET_NAMES[target]}, ${hname(handler)})`);
    },

    viewport(x, y, w, h) {
      this.viewport_data.set([x, y, w, h]);
      calls.push(`gl${id}.viewport(${x}, ${y}, ${w}, ${h})`);
    },

    setViewport(v) {
      this.viewport_data.set(v);
      calls.push(`gl${id}.setViewport(${[...v].join(', ')})`);
    },

    createFramebuffer() {
      return { name: `fb-gl${id}-${calls.length}` };
    },

    _calls: calls,
  };
  return gl;
}

// ---------------------------------------------------------------------------
// FBO / texture construction without touching a real GPU (same trick as baseline.mjs):
// build an empty FBO, then attach fake Texture objects whose constructor is Texture so the
// attachment-occupation flag logic (isTexture -> x.constructor === Texture) runs for real.
// ---------------------------------------------------------------------------

function fakeTexture(gl, name, width, height) {
  const texture = Object.create(Texture.prototype);
  texture.gl = gl;
  texture.handler = { name: `tex-${name}` };
  texture.width = width;
  texture.height = height;
  texture.texture_type = gl.TEXTURE_2D ?? 3553;
  texture._in_current_fbo = false;
  texture.name = name;
  return texture;
}

function makeFBO(gl, name, width, height, textureNames) {
  const fbo = new FBO(null, null, false, gl);
  fbo.handler = { name: `fb-${name}` };
  fbo.width = width;
  fbo.height = height;
  fbo.color_textures = textureNames.map((t, i) => fakeTexture(gl, `${name}-color${i}-${t}`, width, height));
  fbo.name = name;
  return fbo;
}

//context A: WebGL1, canvas with an offset viewport
const glA = createMockGL({ id: 1, version: 1, initialViewport: [10, 20, 320, 240] });
//context B: WebGL2, different canvas size and offset
const glB = createMockGL({ id: 2, version: 2, initialViewport: [5, 7, 800, 600] });

const A_outer = makeFBO(glA, 'A-outer', 64, 48, ['t0']);
const A_inner = makeFBO(glA, 'A-inner', 32, 24, ['t0']);
const B_main = makeFBO(glB, 'B-main', 128, 96, ['t0']);
const B_resolve = makeFBO(glB, 'B-resolve', 64, 48, ['t0']);

const A_outer_tex = A_outer.color_textures[0];
const A_inner_tex = A_inner.color_textures[0];
//a texture may be sampled again as soon as its FBO is not the active render target
const canSample = (texture) => !texture._in_current_fbo;

// ---------------------------------------------------------------------------
// State recording
// ---------------------------------------------------------------------------

const timeline = [];
function snapshot(gl, label, extra = '') {
  const v2 = gl.webgl_version === 2;
  timeline.push({
    label,
    ctx: `gl${gl.context_id}(v${gl.webgl_version})`,
    globalCtx: `gl${globalThis.gl.context_id}`,
    viewport: [...gl.viewport_data],
    read: v2 ? hname(gl.getParameter(gl.READ_FRAMEBUFFER_BINDING)) : '-',
    draw: v2
      ? hname(gl.getParameter(gl.DRAW_FRAMEBUFFER_BINDING))
      : hname(gl.getParameter(gl.FRAMEBUFFER_BINDING)),
    current: FBO.current ? FBO.current.name : 'null',
    outerTexBusy: A_outer_tex._in_current_fbo,
    innerTexBusy: A_inner_tex._in_current_fbo,
    outerSampleBlocked: !canSample(A_outer_tex),
    extra,
  });
}

globalThis.gl = glA;
snapshot(glA, 'initial state (canvas A current)');

// ===========================================================================
// Part 1: WebGL1 context A — nested scopes, switchTo-style switch, throw, reuse
// ===========================================================================

A_outer.bindScope(() => {
  snapshot(glA, 'A outer scope entry');
  assert.equal(FBO.current, A_outer);
  assert.equal(canSample(A_outer_tex), false, 'active render target must not be open for sampling');

  //inner scope rebinding the SAME fbo: outer must resume untouched when it closes
  A_outer.bindScope(() => {
    snapshot(glA, 'A nested scope (same FBO) entry');
    assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), A_outer.handler);
  });
  snapshot(glA, 'A outer resumed after nested same-FBO scope');
  assert.deepEqual([...glA.viewport_data], [0, 0, 64, 48]);
  assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), A_outer.handler);
  assert.equal(canSample(A_outer_tex), false);

  //switch to another FBO without leaving the scope
  A_outer.switchInScope(A_inner, () => {
    snapshot(glA, 'A switchInScope -> inner FBO');
    assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), A_inner.handler);
    assert.deepEqual([...glA.viewport_data], [0, 0, 32, 24]);
    assert.equal(A_inner_tex._in_current_fbo, true);
    //the outer frame is still active on the stack: its write target must not be opened for sampling
    assert.equal(A_outer_tex._in_current_fbo, true, 'outer attachments stay protected while inner renders');
  });
  snapshot(glA, 'A outer resumed after switchInScope');
  assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), A_outer.handler);
  assert.deepEqual([...glA.viewport_data], [0, 0, 64, 48]);
  assert.equal(A_outer_tex._in_current_fbo, true);
  assert.equal(A_inner_tex._in_current_fbo, false);

  //the legacy switchTo() API is still allowed inside a scope; frame restore heals its bookkeeping
  A_inner.bindScope(() => {
    A_inner.switchTo(A_outer);
    assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), A_outer.handler);
    assert.equal(FBO.current, A_outer);
  });
  snapshot(glA, 'A outer resumed after legacy switchTo inside inner scope');
  assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), A_outer.handler);
  assert.deepEqual([...glA.viewport_data], [0, 0, 64, 48]);
  assert.equal(FBO.current, A_outer);
  assert.equal(canSample(A_outer_tex), false);

  //exception inside an inner scope: cleanup must run, outer keeps working
  assert.throws(
    () =>
      A_inner.bindScope(() => {
        snapshot(glA, 'A inner scope about to throw');
        throw new Error('reflection pass blew up');
      }),
    /reflection pass blew up/
  );
  snapshot(glA, 'A outer survived inner exception');
  assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), A_outer.handler);
  assert.deepEqual([...glA.viewport_data], [0, 0, 64, 48]);
  assert.equal(FBO.current, A_outer);
  assert.equal(canSample(A_outer_tex), false);

  //interleave the second canvas (context B, WebGL2) while A's outer scope is still open
  B_main.bindScope(() => {
    snapshot(glB, 'B interleaved scope entry (called from inside A)');
    assert.equal(globalThis.gl, glB, 'scope must run on the FBO own context');

    //resolve-style rebind with deliberately different read/draw targets
    glB.bindFramebuffer(glB.READ_FRAMEBUFFER, B_resolve.handler);
    glB.bindFramebuffer(glB.DRAW_FRAMEBUFFER, B_main.handler);
    snapshot(glB, 'B after resolve rebind (read != draw)');
    assert.notEqual(
      glB.getParameter(glB.READ_FRAMEBUFFER_BINDING),
      glB.getParameter(glB.DRAW_FRAMEBUFFER_BINDING)
    );
  });

  snapshot(glA, 'A outer resumed after interleaved B scope');
  assert.equal(globalThis.gl, glA, 'previous context must be restored, not the other canvas');
  assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), A_outer.handler);
  assert.deepEqual([...glA.viewport_data], [0, 0, 64, 48]);
});

snapshot(glA, 'A outer scope exit');
assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), null, 'WebGL1 binding restored to screen');
assert.deepEqual([...glA.viewport_data], [10, 20, 320, 240], 'original offset viewport restored');
assert.equal(FBO.current, null, 'LiteGL must know no FBO is active after the scope closes');
assert.equal(canSample(A_outer_tex), true, 'attachment flag cleared: sampling allowed again');
assert.equal(globalThis.gl, glA);

//same FBO reused successfully after the failed pass, with return value pass-through
const drawResult = A_outer.bindScope(() => {
  snapshot(glA, 'A reuse: successful draw after exception');
  assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), A_outer.handler);
  return 42;
});
assert.equal(drawResult, 42);
snapshot(glA, 'A reuse scope exit');
assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), null);
assert.deepEqual([...glA.viewport_data], [10, 20, 320, 240]);

// ===========================================================================
// Part 2: WebGL2 context B — distinct read/draw bindings must not be nulled
// ===========================================================================

//pre-existing bindings that differ on purpose
glB.bindFramebuffer(glB.READ_FRAMEBUFFER, B_resolve.handler);
glB.bindFramebuffer(glB.DRAW_FRAMEBUFFER, B_main.handler);
globalThis.gl = glA; //canvas A is current when B's FBO scope starts

B_main.bindScope(() => {
  snapshot(glB, 'B standalone scope entry');
  assert.equal(globalThis.gl, glB);
});

snapshot(glB, 'B standalone scope exit');
assert.equal(
  glB.getParameter(glB.READ_FRAMEBUFFER_BINDING),
  B_resolve.handler,
  'READ binding restored verbatim, not cleared to null'
);
assert.equal(
  glB.getParameter(glB.DRAW_FRAMEBUFFER_BINDING),
  B_main.handler,
  'DRAW binding restored verbatim, not cleared to null'
);
assert.notEqual(
  glB.getParameter(glB.READ_FRAMEBUFFER_BINDING),
  glB.getParameter(glB.DRAW_FRAMEBUFFER_BINDING)
);
assert.deepEqual([...glB.viewport_data], [5, 7, 800, 600], 'B viewport with its own offset restored');
assert.equal(globalThis.gl, glA, 'interleaved canvas restores the context that was active before');
assert.deepEqual([...glA.viewport_data], [10, 20, 320, 240], 'canvas A state never touched by B');

// ===========================================================================
// Part 3: legacy bind()/unbind() still behave as before for existing callers
// ===========================================================================

A_inner.bind(true);
assert.equal(FBO.current, A_inner);
A_inner.unbind();
assert.equal(FBO.current, null);
assert.equal(glA.getParameter(glA.FRAMEBUFFER_BINDING), null);

// ---------------------------------------------------------------------------
// Report
// ---------------------------------------------------------------------------

console.log('--- recorded state timeline ---');
console.table(
  timeline.map((r) => ({
    step: r.label,
    ctx: r.ctx,
    global: r.globalCtx,
    viewport: r.viewport.join(','),
    read: r.read,
    draw: r.draw,
    current: r.current,
    'outerTex.busy': r.outerTexBusy,
    'innerTex.busy': r.innerTexBusy,
    'outerSampleBlocked': r.outerSampleBlocked,
    ...(r.extra ? { note: r.extra } : {}),
  }))
);

console.log('\n--- recorded GL calls (context A) ---');
console.log(glA._calls.join('\n'));
console.log('\n--- recorded GL calls (context B) ---');
console.log(glB._calls.join('\n'));

console.log(
  '\nSCOPE-EXAMPLE OK: nested/restored=1 exception-safe=1 reuse-after-throw=1 ' +
    'webgl2-read-draw-preserved=1 interleaved-context-restored=1 legacy-bind-unbind=1'
);
