let count = 0;
export const assertions = () => count;
export function assert(value, message = 'assertion failed') { count++; if (!value) throw Error(message); }
export function equal(actual, expected, message = 'values differ') {
  count++;
  if (((actual && typeof actual === 'object' && 'nodeType' in actual) || (expected && typeof expected === 'object' && 'nodeType' in expected)) ? actual !== expected : JSON.stringify(actual) !== JSON.stringify(expected)) throw Error(`${message}: actual=${JSON.stringify(actual)} expected=${JSON.stringify(expected)}`);
}
export function near(actual, expected, epsilon = 0.01, message = 'geometry differs') {
  count++;
  if (!Number.isFinite(actual) || Math.abs(actual - expected) > epsilon) throw Error(`${message}: actual=${actual} expected=${expected}`);
}
