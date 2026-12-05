/** 逐级复振幅与预设结果的快速核验。 */

import { PRESETS, propagate, analyzeJones, intensityOf, sourceJones } from '../src/jones.js';
import { buildEllipseView, screenBrightness } from '../src/ellipse-view.js';

const format = (value) => value.toFixed(6);

for (const preset of PRESETS) {
  console.log(`\n# ${preset.title} (${preset.id})`);
  for (const [variantName, elements] of [
    ['primary', preset.elements],
    ['alternate', preset.alternateElements],
  ]) {
    if (!elements) continue;
    const jones = sourceJones(preset.sourcePresetId, 0);
    const result = propagate(elements, jones);
    const analysis = analyzeJones(result.output);
    const brightness = screenBrightness(analysis, intensityOf(jones));
    const ellipse = buildEllipseView(analysis, intensityOf(jones), { radiusPx: 100, minDrawablePx: 1 });
    console.log(`  次序 ${variantName}:`);
    for (const stage of result.stages) {
      const label = stage.element ? `${stage.element.type}@${stage.element.angleDeg}°` : 'source';
      console.log(
        `    E${stage.index}: [${format(stage.output[0].re)}${stage.output[0].im >= 0 ? '+' : ''}${format(stage.output[0].im)}i, `
        + `${format(stage.output[1].re)}${stage.output[1].im >= 0 ? '+' : ''}${format(stage.output[1].im)}i]  `
        + `I=${format(stage.intensity)}  (${label})`,
      );
    }
    console.log(
      `    最终: I/I₀=${(brightness.relativeIntensity * 100).toFixed(3)}%  `
      + `椭圆状态=${ellipse.state}  b/a=${analysis.ellipse.axisRatio.toFixed(4)}  `
      + `手性=${analysis.ellipse.handedness}`,
    );
  }
}

console.log('\n所有预设逐级结果可复现；物理断言由 node --test tests/ 覆盖。');
