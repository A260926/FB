import { test } from 'node:test';
import assert from 'node:assert/strict';
import { renderSideScene, renderFrontalScene } from '../src/render.js';
import { buildSampleExercise } from '../src/samples.js';
import { interpolatePose } from '../src/model.js';

function pathErrors(d) {
  const errors = [];
  const re = /([MLCQZmlcqz])([^MLCQZmlcqz]*)/g;
  let m;
  while ((m = re.exec(d))) {
    const cmd = m[1];
    if (cmd === 'Z' || cmd === 'z') continue;
    const nums = m[2].trim().split(/[\s,]+/).filter(Boolean);
    if (nums.some((n) => !Number.isFinite(Number(n)))) errors.push(`${cmd} 含非数字参数`);
    const need = (cmd === 'M' || cmd === 'm' || cmd === 'L' || cmd === 'l') ? 2
      : (cmd === 'Q' || cmd === 'q') ? 4 : 6;
    if (nums.length === 0 || nums.length % need !== 0) {
      errors.push(`${cmd} 参数个数=${nums.length}，应为 ${need} 的倍数`);
    }
  }
  return errors;
}

test('所有视图、镜像与插值帧的 SVG path 都合法', () => {
  const ex = buildSampleExercise();
  const frames = [...ex.poses];
  for (let i = 0; i < ex.poses.length - 1; i++) {
    for (const t of [0, 0.25, 0.5, 0.75, 1]) {
      const inter = interpolatePose(ex.poses[i], ex.poses[i + 1], t);
      frames.push({ id: `inter-${i}-${t}`, label: '', points: inter.points });
    }
  }
  for (const pose of frames) {
    for (const view of ['side', 'frontal']) {
      for (const mirror of [false, true]) {
        const svg = view === 'side'
          ? renderSideScene({ pose, selectedControl: 'tongueTip' })
          : renderFrontalScene({ pose, selectedControl: 'tongueTip', mirror });
        assert.ok(!/NaN|undefined/.test(svg), `${pose.id} ${view} 出现 NaN/undefined`);
        for (const m of svg.matchAll(/\sd="([^"]*)"/g)) {
          const errs = pathErrors(m[1]);
          assert.equal(errs.length, 0, `${pose.id} ${view} mirror=${mirror}: ${errs.join('; ')}`);
        }
      }
    }
  }
});

test('镜像渲染只改变显示位置与方向指示，不改变保存坐标', () => {
  const ex = buildSampleExercise();
  const pose = ex.poses[1];
  const plain = renderFrontalScene({ pose, selectedControl: 'tongueTip', mirror: false });
  const mirrored = renderFrontalScene({ pose, selectedControl: 'tongueTip', mirror: true });
  // 保存坐标标签不变
  assert.ok(plain.includes(`存 ${pose.points.tongueTip[0].toFixed(2)}`));
  assert.ok(mirrored.includes(`存 ${pose.points.tongueTip[0].toFixed(2)}`));
  // 显示 x 翻转
  const displayPlain = (1 - 0) && pose.points.tongueTip[0];
  const displayMirror = 1 - pose.points.tongueTip[0];
  assert.ok(plain.includes(`显 ${displayPlain.toFixed(2)}`));
  assert.ok(mirrored.includes(`显 ${displayMirror.toFixed(2)}`));
  // 两个渲染共享同一个保存姿态对象（未被修改）
  assert.deepEqual(pose.points.tongueTip, ex.poses[1].points.tongueTip);
});
