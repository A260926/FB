'use strict';

const assert = require('node:assert/strict');
const { describe, test } = require('node:test');

const {
    CVSS40,
    Vector,
    calculateEnvironmentalSeverityRange
} = require('../cvss40.js');

const BASE_VECTOR = 'CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N';
const SEVERITY_ORDER = ['None', 'Low', 'Medium', 'High', 'Critical'];

/**
 * Independently scores one candidate selection by instantiating the original
 * calculator.  The test never re-implements the CVSS formula; the expected
 * bounds come from this helper.
 */
function scoreSelection(baseRaw, selection) {
    const vector = new Vector(baseRaw);
    for (const [metric, value] of Object.entries(selection)) {
        vector.updateMetric(metric, value);
    }
    const calculator = new CVSS40(vector);
    return { score: calculator.score, severity: calculator.severity, vector: vector.raw };
}

function enumerateSelections(candidateTable) {
    const keys = Object.keys(candidateTable);
    const selections = [];
    const walk = (index, selection) => {
        if (index === keys.length) {
            selections.push(Object.assign({}, selection));
            return;
        }
        const key = keys[index];
        for (const value of candidateTable[key]) {
            selection[key] = value;
            walk(index + 1, selection);
        }
    };
    walk(0, {});
    return selections;
}

/**
 * Counts the distinct effective vectors that a candidate table produces, using
 * the original Vector instance to resolve inheritance.  This is the expected
 * number of distinct calculator runs when equivalent outcomes are shared.
 */
function distinctEffectiveCount(baseRaw, candidateTable) {
    const metricNames = Object.keys(CVSS40.METRIC_LEVELS);
    const environmental = Object.keys(Vector.METRICS.ENVIRONMENTAL);
    const signatures = new Set();
    for (const selection of enumerateSelections(candidateTable)) {
        const vector = new Vector(baseRaw);
        for (const [metric, value] of Object.entries(selection)) {
            vector.updateMetric(metric, value);
        }
        const parts = metricNames.map(
            (metric) => `${metric}:${vector.getEffectiveMetricValue(metric)}`
        );
        for (const metric of environmental) {
            const inheritedMetric = metric.startsWith('M') ? metric.slice(1) : metric;
            parts.push(`${metric}:${vector.getEffectiveMetricValue(inheritedMetric)}`);
        }
        signatures.add(parts.join('/'));
    }
    return signatures.size;
}

function sortedSeverities(severities) {
    return severities.slice().sort((a, b) => SEVERITY_ORDER.indexOf(a) - SEVERITY_ORDER.indexOf(b));
}

describe('calculateEnvironmentalSeverityRange', () => {
    test('is available from the Node exports and keeps the original API working', () => {
        assert.equal(typeof calculateEnvironmentalSeverityRange, 'function');
        assert.equal(
            CVSS40.calculateEnvironmentalSeverityRange,
            calculateEnvironmentalSeverityRange
        );

        // Original mutable Vector workflow from task_support/baseline.cjs.
        const vector = new Vector(BASE_VECTOR);
        const initial = new CVSS40(vector);
        assert.equal(initial.score, 9.3);
        assert.equal(initial.severity, 'Critical');
        vector.updateMetric('E', 'U');
        const threat = new CVSS40(vector);
        assert.equal(threat.score, 8.1);
        assert.equal(threat.severity, 'High');
        assert.equal(initial.score, 9.3);
    });

    test('fully determined environmental values give a single point range', () => {
        const vector = new Vector(BASE_VECTOR);
        const result = calculateEnvironmentalSeverityRange(vector, {
            MAV: ['N'],
            MAC: ['L']
        });

        assert.equal(result.minScore, 9.3);
        assert.equal(result.maxScore, 9.3);
        assert.equal(result.minSeverity, 'Critical');
        assert.equal(result.maxSeverity, 'Critical');
        assert.deepEqual(result.severities, ['Critical']);
        assert.equal(result.combinations, 1);
        assert.equal(result.calculations, 1);
        assert.deepEqual(result.minWitness, { MAV: 'N', MAC: 'L' });
        assert.deepEqual(result.maxWitness, { MAV: 'N', MAC: 'L' });

        // The boundary witnesses reproduce their scores through the calculator.
        const expected = scoreSelection(BASE_VECTOR, { MAV: 'N', MAC: 'L' });
        assert.equal(expected.score, result.minScore);
        assert.equal(result.minWitness.score, result.minScore);
        assert.equal(result.minWitness.severity, 'Critical');
    });

    test('several environmental metrics changed at once are all considered', () => {
        const vector = new Vector(BASE_VECTOR);
        const candidates = {
            MAV: ['P', 'N'],
            MAC: ['H', 'L'],
            MPR: ['H', 'N'],
            MVC: ['N', 'H']
        };
        const result = calculateEnvironmentalSeverityRange(vector, candidates);

        // Independent oracle: every combination is scored by a fresh calculator.
        const oracle = enumerateSelections(candidates).map((selection) =>
            scoreSelection(BASE_VECTOR, selection)
        );
        const oracleScores = oracle.map((entry) => entry.score);
        const oracleSeverities = sortedSeverities([...new Set(oracle.map((entry) => entry.severity))]);

        assert.equal(result.minScore, Math.min(...oracleScores));
        assert.equal(result.maxScore, Math.max(...oracleScores));
        assert.deepEqual(result.severities, oracleSeverities);
        assert.deepEqual(sortedSeverities(result.severities), result.severities);
        assert.equal(result.combinations, oracle.length);

        // Each reported witness is a concrete selection whose independently
        // computed score matches the reported bound.
        for (const [bound, score] of [
            [result.minWitness, result.minScore],
            [result.maxWitness, result.maxScore]
        ]) {
            const selection = Object.fromEntries(Object.entries(bound));
            const independently = scoreSelection(BASE_VECTOR, selection);
            assert.equal(independently.score, score);
            assert.equal(independently.severity, bound.severity);
        }

        // Example values: worst case Medium, best case Critical.
        assert.equal(result.minScore, 4.4);
        assert.equal(result.minSeverity, 'Medium');
        assert.equal(result.maxScore, 9.3);
        assert.equal(result.maxSeverity, 'Critical');
        assert.deepEqual(result.severities, ['Medium', 'High', 'Critical']);
        assert.equal(result.calculations, 16);
    });

    test('different original combinations that inherit to the same effective vector share one calculation', () => {
        const vector = new Vector(BASE_VECTOR);
        const result = calculateEnvironmentalSeverityRange(vector, {
            MAV: ['X', 'N']
        });

        // MAV:X inherits the frozen base AV:N, so both candidates score 9.3.
        assert.equal(result.combinations, 2);
        assert.equal(result.calculations, 1);
        assert.equal(result.minScore, 9.3);
        assert.equal(result.maxScore, 9.3);
        assert.deepEqual(result.severities, ['Critical']);

        // The stored witness is built from the original candidate choice, not
        // from the equivalent effective vector.
        assert.deepEqual(result.minWitness, { MAV: 'N' });
        assert.equal(result.minWitness.severity, 'Critical');
    });

    test('an inherited X candidate is preserved in the witness explanation', () => {
        const vector = new Vector(BASE_VECTOR);
        const result = calculateEnvironmentalSeverityRange(vector, {
            MAV: ['X']
        });

        assert.equal(result.combinations, 1);
        assert.equal(result.calculations, 1);
        assert.equal(result.minScore, 9.3);
        assert.equal(result.minSeverity, 'Critical');
        assert.deepEqual(result.minWitness, { MAV: 'X' });
        // The witness keeps the explicit X even though the effective value is AV:N.
        assert.equal(result.minWitness.effectiveMetrics.MAV, 'N');
        assert.equal(result.minWitness.candidates.MAV, 'X');
    });

    test('observed severities follow the calculator severity order', () => {
        const vector = new Vector(BASE_VECTOR);
        const result = calculateEnvironmentalSeverityRange(vector, {
            MVC: ['X', 'H', 'N'],
            MVI: ['X', 'H', 'N'],
            MVA: ['X', 'H', 'N']
        });

        assert.equal(result.minScore, 0);
        assert.equal(result.minSeverity, 'None');
        assert.equal(result.maxScore, 9.3);
        assert.equal(result.maxSeverity, 'Critical');
        assert.deepEqual(result.severities, ['None', 'High', 'Critical']);
        assert.equal(result.combinations, 27);

        // Severity details use the same order and every entry has a concrete
        // witness whose independent score matches its severity.
        assert.deepEqual(
            result.severityDetails.map((detail) => detail.severity),
            result.severities
        );
        for (const detail of result.severityDetails) {
            const independently = scoreSelection(BASE_VECTOR, detail.candidates);
            assert.equal(independently.score, detail.score);
            assert.equal(independently.severity, detail.severity);
        }
    });

    test('the 1024 combination boundary is accepted', () => {
        const vector = new Vector(BASE_VECTOR);
        const result = calculateEnvironmentalSeverityRange(vector, {
            MVC: ['X', 'H', 'L', 'N'],
            MVI: ['X', 'H', 'L', 'N'],
            MVA: ['X', 'H', 'L', 'N'],
            MSC: ['X', 'H', 'L', 'N'],
            MSI: ['X', 'S', 'H', 'L']
        });

        assert.equal(result.combinations, 1024);
        assert.ok(result.calculations <= 1024);
        assert.ok(result.calculations > 0);
    });

    test('unsupported fields, empty option lists, empty tables and oversized tables fail before scoring', () => {
        const vector = new Vector(BASE_VECTOR);
        const originalRaw = vector.raw;
        const originalMetrics = Object.assign({}, vector.metrics);

        assert.throws(
            () => calculateEnvironmentalSeverityRange(vector, { MAV: ['X'], E: ['A'] }),
            (error) => {
                assert.equal(vector.raw, originalRaw);
                assert.deepEqual(vector.metrics, originalMetrics);
                return /unsupported environmental metric/i.test(error.message);
            }
        );

        assert.throws(
            () => calculateEnvironmentalSeverityRange(vector, { E: ['U'] }),
            (error) => /unsupported environmental metric/i.test(error.message)
        );

        assert.throws(
            () => calculateEnvironmentalSeverityRange(vector, { AV: ['N'] }),
            (error) => /unsupported environmental metric/i.test(error.message)
        );

        assert.throws(
            () => calculateEnvironmentalSeverityRange(vector, {}),
            (error) => /candidate table is empty/i.test(error.message)
        );

        assert.throws(
            () => calculateEnvironmentalSeverityRange(vector, { MAV: [] }),
            (error) => /must be a non-empty array/i.test(error.message)
        );

        assert.throws(
            () => calculateEnvironmentalSeverityRange(vector, { MAV: ['Q'] }),
            (error) => /unsupported value/i.test(error.message)
        );

        // 4^4 * 5^2 = 1600 combinations, over the limit.
        assert.throws(
            () =>
                calculateEnvironmentalSeverityRange(vector, {
                    MVC: ['X', 'H', 'L', 'N'],
                    MVI: ['X', 'H', 'L', 'N'],
                    MVA: ['X', 'H', 'L', 'N'],
                    MSC: ['X', 'H', 'L', 'N'],
                    MSI: ['X', 'S', 'H', 'L', 'N'],
                    MSA: ['X', 'S', 'H', 'L', 'N']
                }),
            (error) => {
                assert.equal(vector.raw, originalRaw);
                assert.deepEqual(vector.metrics, originalMetrics);
                return /exceed the limit of 1024/i.test(error.message);
            }
        );
    });

    test('duplicate options are merged before the limit is applied', () => {
        const vector = new Vector(BASE_VECTOR);
        const result = calculateEnvironmentalSeverityRange(vector, {
            MAV: ['N', 'N', 'N']
        });

        assert.equal(result.combinations, 1);
        assert.equal(result.calculations, 1);
        assert.equal(result.minScore, 9.3);
    });

    test('input Vector and returned result copies are isolated from mutation', () => {
        const vector = new Vector(BASE_VECTOR);
        const candidates = { MAV: ['P', 'N'], MAC: ['H', 'L'] };
        const result = calculateEnvironmentalSeverityRange(vector, candidates);

        const expected = {
            minScore: result.minScore,
            maxScore: result.maxScore,
            minSeverity: result.minSeverity,
            maxSeverity: result.maxSeverity,
            severities: result.severities.slice(),
            minWitness: Object.assign({}, result.minWitness),
            maxWitness: Object.assign({}, result.maxWitness),
            minCandidates: Object.assign({}, result.min.candidates),
            maxScoreMeta: result.max.score,
            explanation: result.explanation
        };

        // Mutating the input candidate table after the call changes nothing.
        candidates.MAV.push('A');
        candidates.MAC[0] = 'L';
        assert.deepEqual(Object.assign({}, result.minWitness), expected.minWitness);
        assert.deepEqual(result.severities, expected.severities);

        // Mutating returned data and the input Vector does not reach the other
        // copies: witnesses, arrays, nested details and the explanation are
        // each independently owned.
        assert.equal(vector.raw, BASE_VECTOR);
        result.minWitness.MAV = 'Z';
        result.maxWitness.MAC = 'Z';
        result.severities.push('Bogus');
        result.explanation = 'mutated';
        vector.updateMetric('MAV', 'N');
        vector.updateMetric('MAC', 'L');

        assert.equal(vector.metrics.MAV, 'N');
        assert.equal(vector.metrics.MAC, 'L');

        assert.equal(result.minScore, expected.minScore);
        assert.equal(result.maxScore, expected.maxScore);
        assert.equal(result.minSeverity, expected.minSeverity);
        assert.equal(result.maxSeverity, expected.maxSeverity);
        assert.deepEqual(Object.assign({}, result.minWitness), {
            MAV: 'Z',
            MAC: expected.minWitness.MAC
        });
        assert.deepEqual(Object.assign({}, result.maxWitness), {
            MAV: expected.maxWitness.MAV,
            MAC: 'Z'
        });
        assert.deepEqual(Object.assign({}, result.max.candidates), expected.maxWitness);
        // The sibling copy did not inherit minWitness's mutation.
        assert.deepEqual(Object.assign({}, result.min.candidates), expected.minCandidates);
        assert.equal(result.max.score, expected.maxScoreMeta);
        // A fresh call on the changed Vector still leaves the input untouched.
        const again = calculateEnvironmentalSeverityRange(vector, { MAV: ['P', 'N'] });
        assert.ok(Number.isFinite(again.minScore));
        assert.equal(vector.metrics.MAV, 'N');
        assert.equal(vector.metrics.MAC, 'L');
    });

    test('a frozen threat metric stays frozen while environmental candidates vary', () => {
        const raw =
            'CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N/E:U/CR:H';
        const vector = new Vector(raw);
        const result = calculateEnvironmentalSeverityRange(vector, {
            MVC: ['N', 'H'],
            MVA: ['N', 'H']
        });

        // Oracle scores keep E:U (and the pre-existing CR:H) on every candidate.
        const oracle = enumerateSelections({ MVC: ['N', 'H'], MVA: ['N', 'H'] }).map(
            (selection) => scoreSelection(raw, selection)
        );
        assert.equal(result.minScore, Math.min(...oracle.map((entry) => entry.score)));
        assert.equal(result.maxScore, Math.max(...oracle.map((entry) => entry.score)));
        assert.deepEqual(
            result.severities,
            sortedSeverities([...new Set(oracle.map((entry) => entry.severity))])
        );

        // The frozen values are present in the explanatory candidate vectors.
        assert.match(result.min.vector, /\/E:U\//);
        assert.match(result.min.vector, /\/CR:H\//);
        assert.match(result.max.vector, /\/E:U\//);
        assert.equal(vector.raw, raw);
    });

    test('a later MSI candidate is not confused with a cache-equivalent base SI value', () => {
        const vector = new Vector(BASE_VECTOR);
        const table = {
            IR: ['X', 'H', 'M'],
            MAV: ['X', 'A', 'P'],
            MAC: ['L'],
            MSC: ['X', 'H', 'L'],
            MSI: ['H', 'N'],
            MSA: ['S']
        };
        const result = calculateEnvironmentalSeverityRange(vector, table);

        const oracle = enumerateSelections(table).map((selection) =>
            scoreSelection(BASE_VECTOR, selection)
        );
        const scores = oracle.map((entry) => entry.score);
        assert.equal(result.minScore, Math.min(...scores));
        assert.equal(result.maxScore, Math.max(...scores));
        assert.equal(result.minScore, 9.1);
        assert.equal(result.maxScore, 10);
        // This case is only correct if the cache key includes the overriding
        // MSI value; base SI:N and MSI:N are not the same effective vector.
        const expectedCalculations = distinctEffectiveCount(BASE_VECTOR, table);
        assert.equal(expectedCalculations, 36);
        assert.equal(result.calculations, expectedCalculations);
        assert.ok(result.calculations < oracle.length);
    });

    test('a frozen threat metric keeps its severity floor', () => {
        const raw =
            'CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N/E:U';
        const vector = new Vector(raw);
        const result = calculateEnvironmentalSeverityRange(vector, {
            MVC: ['X', 'H', 'N'],
            MVI: ['X', 'H', 'N'],
            MVA: ['X', 'H', 'N']
        });

        assert.equal(result.maxScore, 8.1);
        assert.equal(result.maxSeverity, 'High');
        assert.equal(result.minScore, 0);
        assert.equal(result.minSeverity, 'None');
        assert.deepEqual(result.severities, ['None', 'Medium', 'High']);
        // Every observation is below the 9.3 critical base because E:U is
        // frozen with its worst-case inheritance semantics removed.
        const oracle = enumerateSelections({
            MVC: ['X', 'H', 'N'],
            MVI: ['X', 'H', 'N'],
            MVA: ['X', 'H', 'N']
        }).map((selection) => scoreSelection(raw, selection));
        assert.equal(result.minScore, Math.min(...oracle.map((entry) => entry.score)));
        assert.equal(result.maxScore, Math.max(...oracle.map((entry) => entry.score)));
        assert.deepEqual(
            result.severities,
            sortedSeverities([...new Set(oracle.map((entry) => entry.severity))])
        );

        // Every reported witness scores through the same frozen E:U vector.
        const witness = scoreSelection(raw, Object.fromEntries(Object.entries(result.maxWitness)));
        assert.equal(witness.score, 8.1);
    });

    test('the explanation names concrete minimum and maximum selections', () => {
        const vector = new Vector(BASE_VECTOR);
        const result = calculateEnvironmentalSeverityRange(vector, {
            MAV: ['P', 'N'],
            MVC: ['N', 'H']
        });

        assert.match(result.explanation, /Minimum witness: MAV:P\/MVC:N/);
        assert.match(result.explanation, /maximum witness: MAV:N\/MVC:H/i);
        assert.match(result.explanation, /Medium/);
        assert.match(result.explanation, /Critical/);
        assert.equal(result.scoreRange.min, result.minScore);
        assert.equal(result.scoreRange.max, result.maxScore);
        assert.deepEqual(result.severityRange.severities, result.severities);
    });
});
