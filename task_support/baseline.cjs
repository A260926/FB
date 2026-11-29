const assert = require('node:assert/strict');
const { Range, Comparator, minVersion } = require('..');
const range = new Range('>=1.2.0 <1.4.0');
assert.equal(range.test('1.3.0'), true);
assert.equal(range.test('1.4.0-rc.1'), false);
assert.equal(range.test('1.4.0'), false);
assert.equal(new Comparator('<1.4.0').test('1.4.0-rc.1'), true);
assert.equal(minVersion(range).version, '1.2.0');
console.log('BASELINE_SEMVER stable=1.2.0 range-prerelease=excluded');
