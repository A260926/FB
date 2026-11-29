const assert = require('node:assert/strict');
const { CVSS40, Vector } = require('../cvss40.js');

const raw = 'CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N';
const vector = new Vector(raw);
const initial = new CVSS40(vector);
assert.equal(initial.score, 9.3);
assert.equal(initial.severity, 'Critical');
assert.equal(vector.raw, raw);
vector.updateMetric('E', 'U');
const threat = new CVSS40(vector);
assert.equal(threat.score, 8.1);
assert.equal(threat.severity, 'High');
assert.equal(initial.score, 9.3);
console.log('BASELINE_CVSS base=9.3 threat=8.1');
