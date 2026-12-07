// Headless GLSL sanity harness.
//
// There is no browser in this sandbox, so this script performs the checks
// that do not need a GPU:
//   1. both shader stages parse as a single well-formed GLSL ES 3.00 source
//      with balanced braces/parens and matching #version;
//   2. every uniform the JS layer writes exists in the shader source, and
//      every uniform declared in the source is written by gl.js;
//   3. the frozen evidence invariants hold (single intersection used by both
//      the colour sample and the shadow start, guarded observation depth,
//      bounded step loops, explicit UV rule in each sampler).
//
//   node tools/check-shaders.mjs

import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { VERT, FRAG } from '../src/glsl.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
let failures = 0;
const fail = (msg) => { failures++; console.error('FAIL: ' + msg); };
const pass = (msg) => console.log('ok   ' + msg);

function balanced(src) {
  const stack = [];
  const pairs = { ')': '(', '}': '{', ']': '[' };
  // Strip comments and strings to avoid false positives.
  const stripped = src
    .replace(/\/\*[\s\S]*?\*\//g, '')
    .replace(/\/\/[^]*?\n/g, '\n');
  for (let i = 0; i < stripped.length; i++) {
    const ch = stripped[i];
    if ('([{'.includes(ch)) stack.push(ch);
    else if (')]}'.includes(ch)) {
      if (stack.pop() !== pairs[ch]) return false;
    }
  }
  return stack.length === 0;
}

for (const [name, src] of [['vertex', VERT], ['fragment', FRAG]]) {
  if (!src.startsWith('#version 300 es')) fail(`${name} missing #version 300 es`);
  else pass(`${name} #version 300 es`);
  if (!balanced(src)) fail(`${name} unbalanced delimiters`);
  else pass(`${name} balanced delimiters`);
  if (src.includes('gl_FragColor')) fail(`${name} uses legacy gl_FragColor`);
}

const declared = [...FRAG.matchAll(/uniform\s+(?:sampler2D|int|float|vec2|vec3|vec4|mat3|mat4)\s+([A-Za-z_][A-Za-z0-9_]*)/g)].map((m) => m[1]);
const written = [...readFileSync(path.join(root, 'src/gl.js'), 'utf8').matchAll(/uniform[0-9ivf]+[a-zA-Z]*\s*\(\s*u\.([A-Za-z_][A-Za-z0-9_]*)/g)].map((m) => m[1]);
const writtenSet = new Set(written);
const declaredSet = new Set(declared);
const missingSets = [...declaredSet].filter((n) => !writtenSet.has(n));
const missingDecl = [...writtenSet].filter((n) => !declaredSet.has(n));
if (missingSets.length) fail('declared but never set: ' + missingSets.join(', '));
else pass(`all ${declaredSet.size} fragment uniforms are set by gl.js`);
if (missingDecl.length) fail('set but not declared: ' + missingDecl.join(', '));
else pass('no JS uniforms are missing from the shader');

const invariants = [
  [/float lightVisibility\(vec2 startUv, float zHit/, 'shadow ray takes the primary hit uv/height'],
  [/vis = lightVisibility\(hitUv, hitZ, lightObj\)/, 'shadow starts at the primary intersection'],
  [/vec2 shadeUv = hitFound \? hitUv : baseUv;/, 'colour sample uses the hit uv'],
  [/vec3 albedo = albedoAt\(shadeUv\);/, 'albedo sampled at the hit uv'],
  [/max\(toEyeObj\.z, VIEW_DEPTH_EPS\)/, 'observation depth guarded'],
  [/float denom = dHi - dLo;/, 'refine divides by a depth difference'],
  [/zm = 0\.5 \* \(hi \+ lo\)/, 'bisection fallback'],
  [/if \(i > uMaxSteps\) break;/, 'primary step budget'],
  [/if \(i > uShadowSteps\) break;/, 'shadow step budget'],
  [/resolveUv\(uv\)/, 'texture samples resolve uv'],
];
for (const [re, label] of invariants) {
  if (re.test(FRAG)) pass(label);
  else fail(label);
}

// Guard against a regression where refine divides by depth itself.
if (/dHi\s*\/\s*hi|dLo\s*\/\s*lo|dm\s*\/\s*zm|depthAt\([^)]*\)\s*\/\s*z/.test(FRAG)) {
  fail('refinement divides by a depth value');
} else {
  pass('no division by a depth value');
}

if (failures) {
  console.error(`\n${failures} shader static check(s) failed`);
  process.exit(1);
}
console.log('\nSHADER_STATIC_CHECKS_OK');
