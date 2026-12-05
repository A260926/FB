/* 验证所有渲染出的 SVG path 命令参数个数合法。 */

import { renderSideScene, renderFrontalScene } from '../src/render.js';
import { buildSampleExercise } from '../src/samples.js';

function checkPath(d) {
  const re = /([MLCQZmlcqz])([^MLCQZmlcqz]*)/g;
  const errors = [];
  let m;
  while ((m = re.exec(d))) {
    const cmd = m[1];
    if (cmd === 'Z' || cmd === 'z') continue;
    const nums = m[2].trim().split(/[\s,]+/).filter(Boolean).map(Number);
    if (nums.some((n) => !Number.isFinite(n))) {
      errors.push(`${cmd} 含非数字参数`);
      continue;
    }
    const need = (cmd === 'M' || cmd === 'L') ? 2 : (cmd === 'Q' ? 4 : 6);
    if (nums.length === 0 || nums.length % need !== 0) {
      errors.push(`${cmd} 参数个数=${nums.length}，应为 ${need} 的倍数`);
    }
  }
  return errors;
}

const ex = buildSampleExercise();
let failures = 0;
for (const pose of ex.poses) {
  for (const view of ['side', 'frontal']) {
    for (const mirror of [false, true]) {
      const svg = view === 'side'
        ? renderSideScene({ pose, selectedControl: 'tongueTip' })
        : renderFrontalScene({ pose, selectedControl: 'tongueTip', mirror });
      for (const m of svg.matchAll(/\sd="([^"]*)"/g)) {
        const errs = checkPath(m[1]);
        if (errs.length) {
          failures += 1;
          console.log(`✖ ${pose.id} ${view} mirror=${mirror}`);
          console.log('  ' + errs.join(' | '));
          console.log('  d=' + m[1].slice(0, 200));
        }
      }
    }
  }
}
if (failures) {
  console.log(`PATH_CHECK_FAIL ${failures}`);
  process.exit(1);
}
console.log('PATH_CHECK_OK');
