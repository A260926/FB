// Render the three panel modes to PNG without WebGL.
//
//   node tools/render-panels.mjs
//
// Writes artifacts/panels-<pattern>-<rule>.png: a 3-up contact sheet of the
// flat / normal-map / parallax modes produced by the CPU mirror of the
// fragment shader (src/cpu-render.js). This is a verification render for the
// geometry and shading math; the browser draws the same modes with the GPU
// shader.

import { writeFile, mkdir } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { makeBundle, DEFAULT_SCENE, CLEAR_COLOR, sceneEye, sceneLightDir, lightDirObject } from '../src/scene.js';
import { renderPanelCpu } from '../src/cpu-render.js';
import { encodeRgbPng } from '../src/png.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const outDir = path.join(root, 'artifacts');
await mkdir(outDir, { recursive: true });

const SIZE = 220;
const GAP = 8;

function contactSheet(panels) {
  const w = panels.length * SIZE + (panels.length - 1) * GAP;
  const out = new Uint8Array(w * SIZE * 3);
  out.fill(12);
  for (let p = 0; p < panels.length; p++) {
    const img = panels[p];
    for (let y = 0; y < SIZE; y++) {
      for (let x = 0; x < SIZE; x++) {
        const src = (y * SIZE + x) * 3;
        const dst = (y * w + p * (SIZE + GAP) + x) * 3;
        out[dst] = img[src]; out[dst + 1] = img[src + 1]; out[dst + 2] = img[src + 2];
      }
    }
  }
  return { data: out, width: w, height: SIZE };
}

for (const [pattern, rule, scale] of [
  ['steps', 'clamp', [1, 1, 1]],
  ['steps', 'clamp', [1.7, 0.7, 1]],
  ['ramp', 'clamp', [1, 1, 1]],
  ['steps', 'repeat', [1.3, 1.3, 1]],
]) {
  const bundle = makeBundle({ pattern, rule });
  const scene = {
    ...DEFAULT_SCENE,
    scale,
    eye: sceneEye(DEFAULT_SCENE.camera),
    lightDir: sceneLightDir(DEFAULT_SCENE.light),
    lightDirObj: lightDirObject(sceneLightDir(DEFAULT_SCENE.light), scale),
    clearColor: CLEAR_COLOR,
  };
  const imgs = [0, 1, 2].map((mode) => renderPanelCpu({ bundle, scene, mode, res: SIZE, fovyDeg: DEFAULT_SCENE.camera.fovyDeg }));
  const sheet = contactSheet(imgs);
  const name = `panels-${pattern}-${rule}${scale[0] !== 1 ? '-scaled' : ''}.png`;
  await writeFile(path.join(outDir, name), encodeRgbPng(sheet.width, sheet.height, sheet.data));
  console.log('wrote artifacts/' + name);
}
