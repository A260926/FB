const { test } = require('node:test');
const assert = require('node:assert/strict');
const { CVSS40, Vector } = require('../cvss40.js');

const BASE = 'CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N';
const BASE_AV_A = 'CVSS:4.0/AV:A/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N';

const SEVERITY_ORDER = ['None', 'Low', 'Medium', 'High', 'Critical'];

// Independent reference implementation: enumerate the same option table and
// score every raw combination with a freshly instantiated original calculator.
// No scoring formula is duplicated here — CVSS40 itself produces each score.
function referenceRange(baseline, environmentalOptions) {
    const fields = Object.keys(Vector.METRICS.ENVIRONMENTAL)
        .filter(metric => Object.prototype.hasOwnProperty.call(environmentalOptions, metric));
    const valuesByField = new Map(fields.map(metric =>
        [metric, [...new Set(environmentalOptions[metric])].sort()]));

    const leaves = [];
    const signatures = new Set();
    const walk = (index, choices) => {
        if (index === fields.length) {
            const vector = new Vector(baseline);
            for (const [metric, value] of Object.entries(choices)) {
                vector.metrics[metric] = value;
            }
            const cvss = new CVSS40(vector);
            const signature = Object.keys(CVSS40.METRIC_LEVELS)
                .map(metric => vector.getEffectiveMetricValue(metric))
                .join('/');
            signatures.add(signature);
            leaves.push({
                score: cvss.score,
                severity: cvss.severity,
                choices: { ...choices },
                vector: vector.raw
            });
            return;
        }
        const metric = fields[index];
        for (const value of valuesByField.get(metric)) {
            choices[metric] = value;
            walk(index + 1, choices);
        }
        delete choices[metric];
    };
    walk(0, {});

    const minScore = Math.min(...leaves.map(leaf => leaf.score));
    const maxScore = Math.max(...leaves.map(leaf => leaf.score));
    return {
        minScore,
        maxScore,
        minWitness: leaves.find(leaf => leaf.score === minScore),
        maxWitness: leaves.find(leaf => leaf.score === maxScore),
        severities: SEVERITY_ORDER.filter(severity =>
            leaves.some(leaf => leaf.severity === severity)),
        calculations: signatures.size,
        leaves
    };
}

test('fully determined environmental metrics produce a single outcome', () => {
    const options = { CR: ['H'], MAV: ['N'] };
    const result = CVSS40.environmentalSeverityRange(new Vector(BASE), options);

    assert.equal(result.minScore, 9.3);
    assert.equal(result.maxScore, 9.3);
    assert.deepEqual(result.severities, ['Critical']);
    assert.equal(result.calculations, 1);
    assert.deepEqual(result.minWitness.choices, { CR: 'H', MAV: 'N' });
    assert.deepEqual(result.maxWitness.choices, { CR: 'H', MAV: 'N' });

    // Cross-check the bounds by instantiating the original calculator on the
    // witness vector rather than re-deriving any score here.
    const witnessCalc = new CVSS40(result.minWitness.vector);
    assert.equal(witnessCalc.score, result.minScore);
    assert.equal(witnessCalc.severity, result.minWitness.severity);
});

test('modifying several metrics at once reports the full severity range', () => {
    const options = {
        CR: ['L', 'H'],
        MAV: ['N', 'P'],
        MSI: ['N', 'S']
    };
    const result = CVSS40.environmentalSeverityRange(BASE, options);
    const expected = referenceRange(BASE, options);

    assert.equal(result.minScore, 6.8);
    assert.equal(result.maxScore, 10);
    assert.deepEqual(result.severities, ['Medium', 'High', 'Critical']);

    // All eight raw combinations resolve to distinct effective vectors.
    assert.equal(result.calculations, 8);
    assert.equal(result.calculations, expected.calculations);

    // First witnesses in metric order / lexicographic value order.
    assert.deepEqual(result.minWitness.choices, { CR: 'L', MAV: 'P', MSI: 'N' });
    assert.deepEqual(result.maxWitness.choices, { CR: 'H', MAV: 'N', MSI: 'S' });
    assert.deepEqual(result.minWitness, expected.minWitness);
    assert.deepEqual(result.maxWitness, expected.maxWitness);
    assert.deepEqual(result.severities, expected.severities);

    // Independently instantiated calculators confirm both extreme scores.
    assert.equal(new CVSS40(result.minWitness.vector).score, result.minScore);
    assert.equal(new CVSS40(result.maxWitness.vector).score, result.maxScore);
    assert.equal(new CVSS40(result.minWitness.vector).severity, 'Medium');
    assert.equal(new CVSS40(result.maxWitness.vector).severity, 'Critical');
});

test('inherited combinations equivalent after inheritance are scored once while raw choices survive', () => {
    // Baseline AV:A / CR default H: explicit "A"/"H" and inherited "X" must
    // resolve to the same effective metrics, so only one calculation is needed.
    const withDuplicates = {
        CR: ['H', 'H', 'X'],
        MAV: ['A', 'X', 'A']
    };
    const result = CVSS40.environmentalSeverityRange(new Vector(BASE_AV_A), withDuplicates);

    assert.equal(result.minScore, 8.7);
    assert.equal(result.maxScore, 8.7);
    assert.deepEqual(result.severities, ['High']);
    assert.equal(result.calculations, 1);

    // The explanation still points at a concrete set of raw candidate values.
    assert.deepEqual(result.minWitness.choices, { CR: 'H', MAV: 'A' });
    assert.deepEqual(result.maxWitness.choices, { CR: 'H', MAV: 'A' });
    assert.match(result.minWitness.vector, /CR:H\/MAV:A$/);
    assert.equal(new CVSS40(result.minWitness.vector).score, 8.7);

    // An all-"X" leaf exists among the raw combinations and inherits identically.
    const inherited = new Vector(BASE_AV_A);
    inherited.metrics.CR = 'X';
    inherited.metrics.MAV = 'X';
    assert.equal(new CVSS40(inherited).score, 8.7);

    // min and max witnesses are independent copies.
    assert.notEqual(result.minWitness, result.maxWitness);
    result.minWitness.choices.CR = 'tampered';
    assert.equal(result.maxWitness.choices.CR, 'H');

    const expected = referenceRange(BASE_AV_A, { CR: ['H', 'X'], MAV: ['A', 'X'] });
    assert.equal(result.calculations, expected.calculations);
});

test('option tables above 1024 combinations are rejected and the 1024 boundary is accepted', () => {
    const fourteenFields = {
        CR: ['X', 'L'], IR: ['X', 'L'], AR: ['X', 'L'],
        MAV: ['X', 'N'], MAC: ['X', 'L'], MAT: ['X', 'N'],
        MPR: ['X', 'N'], MUI: ['X', 'N'], MVC: ['X', 'N'],
        MVI: ['X', 'N'], MVA: ['X', 'N'], MSC: ['X', 'N'],
        MSI: ['X', 'N'], MSA: ['X', 'N']
    };
    assert.throws(
        () => CVSS40.environmentalSeverityRange(BASE, fourteenFields),
        /exceed the limit of 1024/
    );

    // Exactly 1024 (ten fields, two values each) must still be evaluated.
    const tenFields = Object.fromEntries(Object.entries(fourteenFields).slice(0, 10));
    const atBoundary = CVSS40.environmentalSeverityRange(BASE, tenFields);
    assert.equal(atBoundary.calculations <= 1024, true);
    assert.equal(atBoundary.minScore <= atBoundary.maxScore, true);
    assert.equal(new CVSS40(atBoundary.minWitness.vector).score, atBoundary.minScore);
    assert.equal(new CVSS40(atBoundary.maxWitness.vector).score, atBoundary.maxScore);
});

test('unsupported fields, empty tables and invalid values are rejected before scoring', () => {
    const vector = new Vector(BASE);
    const rawBefore = vector.raw;

    assert.throws(
        () => CVSS40.environmentalSeverityRange(vector, { AV: ['N'] }),
        /not a supported CVSS v4\.0 environmental metric/
    );
    assert.throws(
        () => CVSS40.environmentalSeverityRange(vector, { CR: [] }),
        /non-empty array/
    );
    assert.throws(
        () => CVSS40.environmentalSeverityRange(vector, { CR: ['Z'] }),
        /Invalid environmental value/
    );
    assert.throws(
        () => CVSS40.environmentalSeverityRange(vector, {}),
        /non-empty object/
    );
    assert.throws(
        () => CVSS40.environmentalSeverityRange(vector, null),
        /non-empty object/
    );

    // A rejected call must not have mutated the caller's vector.
    assert.equal(vector.raw, rawBefore);
});

test('input vectors, option tables and returned results are isolated from each other', () => {
    const input = new Vector(BASE);
    const metricsSnapshot = structuredClone(input.metrics);
    const options = { CR: ['L', 'H'], MAV: ['N', 'P'], MSI: ['N', 'S'] };

    const first = CVSS40.environmentalSeverityRange(input, options);

    // The caller's Vector is frozen as-is for the call and untouched afterwards.
    assert.deepEqual(input.metrics, metricsSnapshot);
    assert.equal(input.raw, BASE);

    input.updateMetric('CR', 'L');
    const second = CVSS40.environmentalSeverityRange(new Vector(BASE), options);
    assert.equal(first.minScore, second.minScore);
    assert.deepEqual(first.minWitness.choices, second.minWitness.choices);

    // Mutating a returned witness cannot affect later results or other witnesses.
    first.minWitness.choices.MSI = 'X';
    first.minWitness.vector = 'tampered';
    const third = CVSS40.environmentalSeverityRange(new Vector(BASE), options);
    assert.notEqual(third.minWitness.vector, 'tampered');
    assert.equal(third.maxWitness.choices.MSI, first.maxWitness.choices.MSI);

    // Mutating the caller's option table after the call cannot change the result.
    options.CR.push('X');
    const fourth = CVSS40.environmentalSeverityRange(
        new Vector(BASE),
        { CR: ['L', 'H'], MAV: ['N', 'P'], MSI: ['N', 'S'] }
    );
    assert.equal(fourth.minScore, second.minScore);
    assert.equal(fourth.calculations, second.calculations);
});
