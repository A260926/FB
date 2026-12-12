'use strict';

const jStat = require('../dist/jstat.js');
const a = [
  [4e-6, 2e-6, 8e-7],
  [2e-6, 3e-6, -5e-7],
  [8e-7, -5e-7, 2e-6]
];
const [vectors, values] = jStat.jacobi(a);
let residual = 0;
for (let row = 0; row < a.length; row++) {
  for (let component = 0; component < a.length; component++) {
    const predicted = a[row].reduce((sum, v, col) => sum + v * vectors[col][component], 0);
    residual = Math.max(residual, Math.abs(predicted - values[component] * vectors[row][component]));
  }
}
console.log('relative eigen residual', (residual / 4e-6).toPrecision(5));
try {
  const [, eigenvalues, basis, scores] = jStat.PCA([[8, 9, 11, 12]]);
  console.log('single feature result', JSON.stringify({ eigenvalues, basis, scores }));
} catch (error) {
  console.log('single feature exception', error.name);
}
