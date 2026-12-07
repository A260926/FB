const assert = require('node:assert/strict');
const Diff = require('../src/diff');
const parse = require('../src/diff-parser');

const change = new Diff('alpha\nold\nomega', 'alpha\nnew\nomega');
assert.equal(change.normal_form(), '2c2\n< old\n---\n> new\n');
assert.deepEqual(parse(change.normal_form()), [{
  'lhs-line-from': 1, 'lhs-line-to': 1,
  'rhs-line-from': 1, 'rhs-line-to': 1, op: 'c'
}]);
console.log('BASELINE_REPLACE old_line=2 new_line=2 op=c');
const added = new Diff('alpha\nomega', 'alpha\nnew\nomega');
assert.equal(added.normal_form(), '1a2\n> new\n');
assert.deepEqual(parse(added.normal_form()), [{
  'lhs-line-from': 0, 'lhs-line-to': 0,
  'rhs-line-from': 1, 'rhs-line-to': 1, op: 'a'
}]);
console.log('BASELINE_INSERT old_after=1 new_line=2 op=a');
const whitespace = new Diff('alpha \nomega', 'alpha\nomega', { ignorews: true });
assert.equal(whitespace.normal_form(), '');
assert.deepEqual(parse(whitespace.normal_form()), []);
console.log('BASELINE_IGNOREWS changes=0');
console.log('BASELINE_OK');
