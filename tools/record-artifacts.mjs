// Headless generator for the committed reference artifacts.
//
//   node tools/record-artifacts.mjs
//
// writes:
//   artifacts/ramp-table.json       analytic-ramp closed form vs marched table
//   artifacts/ramp-table.csv        same table, CSV
//   artifacts/occlusion-map.json    stair self-occlusion coverage (96 x 96)
//   artifacts/occlusion-map.png     8-bit preview of the coverage map
//
// The PNG encoder is local and dependency-free.

import { writeFile, mkdir } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { buildRampComparison, buildOcclusionMap } from '../src/artifacts.js';
import { encodeGrayPng } from '../src/png.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

function rampCsv(ramp) {
  const lines = ['elevationDeg,azimuthDeg,u0,v0,k,expectedU,expectedV,expectedZ,marchedU,marchedV,marchedZ,absErrorU,absErrorV,absErrorZ,steps'];
  for (const r of ramp.rows) {
    const e = r.expected || {};
    const m = r.marched || {};
    lines.push([
      r.elevationDeg, r.azimuthDeg, r.u0, r.v0, r.k,
      e.u, e.v, e.z, m.u, m.v, m.z,
      r.absErrorU, r.absErrorV, r.absErrorZ, r.steps,
    ].join(','));
  }
  return lines.join('\n') + '\n';
}

const artifactsDir = path.join(root, 'artifacts');
await mkdir(artifactsDir, { recursive: true });

const ramp = buildRampComparison();
await writeFile(path.join(artifactsDir, 'ramp-table.json'), JSON.stringify(ramp, null, 2) + '\n');
await writeFile(path.join(artifactsDir, 'ramp-table.csv'), rampCsv(ramp));

const occ = buildOcclusionMap();
await writeFile(path.join(artifactsDir, 'occlusion-map.json'), JSON.stringify({
  ...occ,
  cells: undefined,
  cellsBase64: Buffer.from(occ.cells).toString('base64'),
}, null, 2) + '\n');
await writeFile(path.join(artifactsDir, 'occlusion-map.png'), encodeGrayPng(occ.res, occ.res, occ.cells));

console.log('ramp table rows=' + ramp.rows.length + ' maxErrorU=' + ramp.maxErrorU.toExponential(2) + ' maxErrorZ=' + ramp.maxErrorZ.toExponential(2) + ' pass=' + ramp.pass);
console.log('occlusion map ' + occ.res + 'x' + occ.res + ' hits=' + occ.stats.hitCount + ' occluded=' + (occ.stats.occludedFraction * 100).toFixed(1) + '%');
console.log('wrote artifacts/ramp-table.json, artifacts/ramp-table.csv, artifacts/occlusion-map.json, artifacts/occlusion-map.png');
