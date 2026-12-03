'use strict'

const test = require('node:test')
const assert = require('node:assert/strict')

const {
  VersionSet,
  Range,
  SemVer,
  compare,
} = require('..')

// A completely independent reference implementation. Every expectation about
// the partition is derived by asking each record's existing Range directly,
// never by consulting VersionSet internals.
const oracle = (records, version, options) => {
  const hits = []
  let maxPriority = null

  for (const record of records) {
    if (new Range(record.range, options).test(version)) {
      hits.push(record)
      if (maxPriority === null || record.priority > maxPriority) {
        maxPriority = record.priority
      }
    }
  }

  const recordIds = hits.map(record => record.id).sort()

  if (!hits.length) {
    return {
      status: 'uncovered',
      recordIds,
      decidingRecordIds: [],
      decidingRecordId: null,
      conflict: false,
    }
  }

  const deciding = hits.filter(record => record.priority === maxPriority)
  const statuses = new Set(deciding.map(record => record.status))
  const conflict = statuses.size > 1
  const decidingRecordIds = deciding.map(record => record.id).sort()

  return {
    status: conflict ? 'conflict' : deciding[0].status,
    recordIds,
    decidingRecordIds,
    decidingRecordId: decidingRecordIds.length === 1
      ? decidingRecordIds[0]
      : null,
    conflict,
  }
}

// Versions at, just around, and just past every comparator endpoint named by
// the records, plus generic release/prerelease probes.
const sampleVersions = records => {
  const versions = [
    '0.0.0',
    '0.0.0-0',
    '0.1.0',
    '1.0.0',
    '1.0.0-0',
    '1.0.0-rc.1',
    '1.4.0',
    '1.4.0-rc.1',
    '1.5.0',
    '1.5.0-rc.1',
    '2.0.0',
    '2.0.0-0',
    '2.0.0-alpha',
    '2.0.0-beta.1',
    '2.0.0-rc.1',
    '2.0.5',
    '3.0.0',
    '3.0.0-rc.1',
    '9.9.9',
    '10.0.0',
  ]

  for (const record of records) {
    for (const branch of new Range(record.range).set) {
      for (const comparator of branch) {
        if (!comparator.semver || typeof comparator.semver.version !== 'string') {
          continue
        }
        const v = comparator.semver
        const tuple = `${v.major}.${v.minor}.${v.patch}`
        versions.push(v.version)
        versions.push(`${v.version}+build.probe`)
        versions.push(`${tuple}-0`)
        versions.push(`${tuple}-rc.1`)
        if (v.prerelease.length) {
          versions.push(`${tuple}`, `${tuple}+build.probe`)
          versions.push(`${tuple}-${v.prerelease.join('.')}.0`)
        } else {
          const next = `${v.major}.${v.minor}.${v.patch + 1}`
          versions.push(next, `${next}-0`, `${next}-rc.1`)
          if (v.patch > 0) {
            versions.push(`${v.major}.${v.minor}.${v.patch - 1}`)
          }
        }
      }
    }
  }

  const unique = []
  for (const version of versions) {
    try {
      new SemVer(version)
    } catch (er) {
      continue
    }
    if (!unique.includes(version)) {
      unique.push(version)
    }
  }
  unique.sort(compare)
  return unique
}

const assertQueriesAgree = (set, records, versions, options) => {
  for (const version of versions) {
    const expected = oracle(records, version, options)
    const actual = set.query(version)

    assert.equal(actual.status, expected.status, `${version}: status`)
    assert.deepEqual(actual.recordIds, expected.recordIds, `${version}: ids`)
    assert.deepEqual(
      actual.decidingRecordIds,
      expected.decidingRecordIds,
      `${version}: deciding ids`
    )
    assert.equal(
      actual.decidingRecordId,
      expected.decidingRecordId,
      `${version}: deciding id`
    )
    assert.equal(actual.conflict, expected.conflict, `${version}: conflict`)

    // The conclusion must come from exactly one segment, and that segment
    // must carry the same covering sources and status.
    const containing = set.segments.filter(segment => segment.test(version))
    assert.equal(containing.length, 1, `${version}: segment count`)
    assert.equal(containing[0].index, actual.segmentIndex, `${version}: index`)
    assert.equal(actual.segment.status, expected.status, `${version}: seg status`)
    assert.deepEqual(
      actual.segment.recordIds,
      expected.recordIds,
      `${version}: seg ids`
    )
    assert.deepEqual(
      actual.segment.decidingRecordIds,
      expected.decidingRecordIds,
      `${version}: seg deciding ids`
    )
  }
}

// Every segment must be exercised by at least one sampled point.
const assertSegmentsWitnessed = (set, records, versions, options) => {
  for (const segment of set.segments) {
    const witness = versions.find(version => segment.test(version))
    assert.ok(
      witness,
      `segment ${segment.index} (${segment.describe()}) has a point witness`
    )
    const expected = oracle(records, witness, options)
    assert.equal(segment.status, expected.status, `segment ${segment.index}: status`)
    assert.deepEqual(
      segment.recordIds,
      expected.recordIds,
      `segment ${segment.index}: ids`
    )
  }
}

// A realistic split advisory: upstream affected bands, a backported fix,
// a follow-up advisory, and a release fix.
const splitAdvisory = () => [
  {
    id: 'CVE-2024-1111',
    range: '>=1.4.0 <1.4.6 || >=1.5.0 <1.5.4',
    status: 'affected',
    priority: 10,
  },
  {
    id: 'CVE-2024-1111-backport',
    range: '>=1.4.4 <1.5.0',
    status: 'fixed',
    priority: 20,
  },
  {
    id: 'CVE-2024-1111-followup',
    range: '>=1.5.0 <1.5.2',
    status: 'affected',
    priority: 30,
  },
  {
    id: 'CVE-2024-1111-release',
    range: '>=1.5.4 <1.5.6',
    status: 'fixed',
    priority: 20,
  },
]

test('split advisory: segments and point queries', () => {
  const records = splitAdvisory()
  const set = new VersionSet(records)
  const report = set.report()

  // Adjacent regions with the same answer are merged, so boundaries are only
  // where the status or covering record set actually changes.
  assert.deepEqual(
    report.map(segment => [
      segment.channel,
      segment.start,
      segment.startInclusive,
      segment.end,
      segment.endInclusive,
      segment.status,
      segment.recordIds,
    ]),
    [
      ['prerelease', null, false, null, false, 'uncovered', []],
      ['release', null, false, '1.4.0', false, 'uncovered', []],
      ['release', '1.4.0', true, '1.4.4', false, 'affected', ['CVE-2024-1111']],
      ['release', '1.4.4', true, '1.4.6', false, 'fixed', ['CVE-2024-1111', 'CVE-2024-1111-backport']],
      ['release', '1.4.6', true, '1.5.0', false, 'fixed', ['CVE-2024-1111-backport']],
      ['release', '1.5.0', true, '1.5.2', false, 'affected', ['CVE-2024-1111', 'CVE-2024-1111-followup']],
      ['release', '1.5.2', true, '1.5.4', false, 'affected', ['CVE-2024-1111']],
      ['release', '1.5.4', true, '1.5.6', false, 'fixed', ['CVE-2024-1111-release']],
      ['release', '1.5.6', true, null, false, 'uncovered', []],
    ]
  )

  // Highest priority decides within an overlap, while every matching source
  // stays visible.
  assert.equal(set.query('1.4.4').status, 'fixed')
  assert.deepEqual(set.query('1.4.4').recordIds, ['CVE-2024-1111', 'CVE-2024-1111-backport'])
  assert.equal(set.query('1.4.4').decidingRecordId, 'CVE-2024-1111-backport')

  const versions = sampleVersions(records)
  assertQueriesAgree(set, records, versions)
  assertSegmentsWitnessed(set, records, versions)
})

// Two maintainers publish overlapping advisories at the same priority and
// disagree; the answer is a conflict, not a winner picked by input order.
const conflictingAdvisory = () => [
  {
    id: 'GHSA-aaaa-bbbb-cccc',
    range: '>=1.1.0 <1.3.0 || >=2.0.0 <2.1.0',
    status: 'affected',
    priority: 5,
  },
  {
    id: 'GHSA-dddd-eeee-ffff',
    range: '>=1.2.0 <1.3.0',
    status: 'fixed',
    priority: 5,
  },
  {
    id: 'GHSA-gggg-hhhh-iiii',
    range: '>=2.2.0 <2.4.0',
    status: 'affected',
    priority: 5,
  },
  {
    id: 'GHSA-jjjj-kkkk-llll',
    range: '>=1.3.0 <2.0.0',
    status: 'fixed',
    priority: 1,
  },
]

test('conflicting same-priority advisories are surfaced, not tie-broken', () => {
  const records = conflictingAdvisory()
  const set = new VersionSet(records)

  const inside = set.query('1.2.5')
  assert.equal(inside.status, 'conflict')
  assert.equal(inside.conflict, true)
  assert.deepEqual(inside.recordIds, ['GHSA-aaaa-bbbb-cccc', 'GHSA-dddd-eeee-ffff'])
  assert.deepEqual(
    inside.decidingRecordIds,
    ['GHSA-aaaa-bbbb-cccc', 'GHSA-dddd-eeee-ffff']
  )
  assert.equal(inside.decidingRecordId, null)

  // The exact same conclusion when the publish order is reversed.
  const reversed = new VersionSet([...records].reverse())
  assert.equal(reversed.query('1.2.5').status, 'conflict')
  assert.deepEqual(
    reversed.query('1.2.5').decidingRecordIds,
    ['GHSA-aaaa-bbbb-cccc', 'GHSA-dddd-eeee-ffff']
  )

  // The whole report is stable too: IDs are sorted and segments are ordered
  // by their first version, so input order cannot influence it.
  assert.deepEqual(reversed.report(), set.report())

  const report = set.report()
  assert.deepEqual(
    report.map(segment => [
      segment.start,
      segment.startInclusive,
      segment.end,
      segment.endInclusive,
      segment.status,
      segment.recordIds,
    ]),
    [
      [null, false, null, false, 'uncovered', []],
      [null, false, '1.1.0', false, 'uncovered', []],
      ['1.1.0', true, '1.2.0', false, 'affected', ['GHSA-aaaa-bbbb-cccc']],
      ['1.2.0', true, '1.3.0', false, 'conflict', ['GHSA-aaaa-bbbb-cccc', 'GHSA-dddd-eeee-ffff']],
      ['1.3.0', true, '2.0.0', false, 'fixed', ['GHSA-jjjj-kkkk-llll']],
      ['2.0.0', true, '2.1.0', false, 'affected', ['GHSA-aaaa-bbbb-cccc']],
      ['2.1.0', true, '2.2.0', false, 'uncovered', []],
      ['2.2.0', true, '2.4.0', false, 'affected', ['GHSA-gggg-hhhh-iiii']],
      ['2.4.0', true, null, false, 'uncovered', []],
    ]
  )

  const versions = sampleVersions(records)
  assertQueriesAgree(set, records, versions)
  assertSegmentsWitnessed(set, records, versions)
})

// A prerelease stream and its fix: the release line and the prerelease tuple
// are tracked separately, exactly as Range does by default.
const prereleaseAdvisory = () => [
  {
    id: 'NPM-1234-pre',
    range: '>=2.0.0-rc.1 <2.0.0',
    status: 'affected',
    priority: 4,
  },
  {
    id: 'NPM-1234-rel',
    range: '>=2.0.0 <2.2.0',
    status: 'affected',
    priority: 4,
  },
  {
    id: 'NPM-5678-fix',
    range: '>=2.0.0 <2.0.4',
    status: 'fixed',
    priority: 9,
  },
  {
    id: 'NPM-5678-pre-fix',
    range: '>=2.0.0-beta.1 <2.0.0',
    status: 'fixed',
    priority: 9,
  },
]

test('prerelease ranges keep release and prerelease channels separate', () => {
  const records = prereleaseAdvisory()
  const set = new VersionSet(records)

  assert.equal(set.query('2.0.0-beta.1').status, 'fixed')
  assert.equal(set.query('2.0.0-beta.5').decidingRecordId, 'NPM-5678-pre-fix')
  assert.equal(set.query('2.0.0-rc.1').status, 'fixed')
  assert.deepEqual(
    set.query('2.0.0-rc.1').recordIds,
    ['NPM-1234-pre', 'NPM-5678-pre-fix']
  )
  assert.equal(set.query('2.0.0').status, 'fixed')
  assert.equal(set.query('2.0.0').decidingRecordId, 'NPM-5678-fix')
  assert.equal(set.query('2.0.4').status, 'affected')
  assert.equal(set.query('2.0.4').decidingRecordId, 'NPM-1234-rel')

  // The prerelease tuple 2.0.0 is explicitly named, so its prereleases are
  // eligible; prereleases of any other tuple are not, in either channel.
  assert.equal(set.query('2.0.0-0').status, 'uncovered')
  assert.equal(set.query('2.0.0-alpha').status, 'uncovered')
  assert.equal(set.query('1.9.9-rc.1').status, 'uncovered')
  assert.equal(set.query('2.1.0-rc.1').status, 'uncovered')

  // The report must not collapse the prerelease tuple into the release
  // number line: both a prerelease segment and a release segment exist for
  // the same numeric bounds.
  const bounding = set.report().filter(segment =>
    segment.start === '2.0.0-rc.1' && segment.end === '2.0.0'
  )
  assert.equal(bounding.length, 1)
  const tupleSegments = set.report().filter(segment =>
    segment.channel === 'prereleaseTuple'
  )
  assert.ok(tupleSegments.length >= 2)
  assert.ok(tupleSegments.every(segment => segment.tuple === '2.0.0'))
  const releaseSegment = set.report().find(segment =>
    segment.channel === 'release' &&
    segment.start === '2.0.0' &&
    segment.end === '2.0.4'
  )
  assert.ok(releaseSegment)

  const versions = sampleVersions(records)
  assertQueriesAgree(set, records, versions)
  assertSegmentsWitnessed(set, records, versions)
})

test('prerelease eligibility matches Range#test for a named tuple', () => {
  const records = [
    {
      id: 'PR-1',
      range: '>=1.2.3-rc.1 <1.3.0',
      status: 'affected',
      priority: 1,
    },
    {
      id: 'PR-2',
      range: '>=1.2.4-alpha <1.3.0',
      status: 'fixed',
      priority: 1,
    },
  ]
  const set = new VersionSet(records)

  // 1.2.3-rc.2 is allowed because 1.2.3 is opted in, while 1.2.4-rc.1 is not
  // opted in by the first record; the second record does opt 1.2.4 in via
  // its alpha comparator, so it is covered there. A naive continuous number
  // line would mark 1.2.4-rc.1 as affected by PR-1 as well.
  const rc13 = set.query('1.2.3-rc.2')
  assert.equal(rc13.status, 'affected')
  assert.deepEqual(rc13.recordIds, ['PR-1'])

  const rc24 = set.query('1.2.4-rc.1')
  assert.equal(rc24.status, 'fixed')
  assert.deepEqual(rc24.recordIds, ['PR-2'])

  // An ineligible prerelease tuple is uncovered, not affected.
  assert.equal(set.query('1.2.5-rc.1').status, 'uncovered')

  const versions = sampleVersions(records)
  assertQueriesAgree(set, records, versions)
  assertSegmentsWitnessed(set, records, versions)
})

test('includePrerelease follows the Range option', () => {
  const records = prereleaseAdvisory()
  const versions = sampleVersions(records)
  for (const options of [{ includePrerelease: true }, { loose: true }]) {
    const set = new VersionSet(records, options)
    assertQueriesAgree(set, records, versions, options)
    assertSegmentsWitnessed(set, records, versions, options)
  }

  // In inclusive mode versions Range accepts inside the bounds are accepted
  // by the partition as well, including prereleases of foreign tuples where
  // Range allows them.
  const inclusive = new VersionSet(records, { includePrerelease: true })
  assert.equal(inclusive.query('2.1.0-rc.1').status, 'affected')
  assert.equal(inclusive.query('2.2.0-rc.1').status, 'affected')
  assert.equal(inclusive.query('1.0.0-rc.1').status, 'uncovered')
  assert.equal(inclusive.query('2.2.0').status, 'uncovered')
})

test('equality versus open-interval boundaries are preserved', () => {
  const records = [
    { id: 'EQ', range: '=1.2.3', status: 'affected', priority: 1 },
    { id: 'GT', range: '>1.2.3 <1.3.0', status: 'affected', priority: 2 },
    { id: 'LE', range: '<=2.0.0', status: 'fixed', priority: 1 },
  ]
  const set = new VersionSet(records)

  const report = set.report()
  const exact = report.find(segment =>
    segment.start === '1.2.3' && segment.end === '1.2.3'
  )
  assert.ok(exact)
  assert.equal(exact.startInclusive, true)
  assert.equal(exact.endInclusive, true)
  assert.deepEqual(exact.recordIds, ['EQ', 'LE'])

  const open = report.find(segment =>
    segment.start === '1.2.3' && segment.end === '1.3.0'
  )
  assert.ok(open)
  assert.equal(open.startInclusive, false)
  assert.equal(open.endInclusive, false)
  assert.deepEqual(open.recordIds, ['GT', 'LE'])

  assert.equal(set.query('1.2.3').status, 'conflict')
  assert.deepEqual(set.query('1.2.3').decidingRecordIds, ['EQ', 'LE'])
  assert.equal(set.query('1.2.3').decidingRecordId, null)
  assert.deepEqual(set.query('1.2.3').recordIds, ['EQ', 'LE'])
  assert.equal(set.query('1.2.3+build.1').status, 'conflict')
  assert.equal(set.query('1.2.4').status, 'affected')
  assert.equal(set.query('1.2.4').decidingRecordId, 'GT')
  assert.deepEqual(set.query('1.2.4').recordIds, ['GT', 'LE'])
  assert.equal(set.query('1.3.0').status, 'fixed')
  assert.deepEqual(set.query('1.3.0').recordIds, ['LE'])
  assert.equal(set.query('2.0.0').status, 'fixed')
  assert.deepEqual(set.query('2.0.0').recordIds, ['LE'])
  assert.equal(set.query('2.0.1').status, 'uncovered')

  const versions = sampleVersions(records)
  assertQueriesAgree(set, records, versions)
  assertSegmentsWitnessed(set, records, versions)
})

test('build metadata never changes semver precedence', () => {
  const records = [
    { id: 'BUILD-A', range: '=1.2.3', status: 'affected', priority: 1 },
    { id: 'BUILD-B', range: '1.2.3+build.5', status: 'fixed', priority: 2 },
    { id: 'BUILD-C', range: '>=1.2.4 <1.3.0', status: 'affected', priority: 3 },
  ]
  const set = new VersionSet(records)

  for (const version of ['1.2.3', '1.2.3+build.5', '1.2.3+build.9', '1.2.3+other']) {
    const expected = oracle(records, version)
    const actual = set.query(version)
    assert.equal(actual.status, 'fixed')
    assert.deepEqual(actual.recordIds, ['BUILD-A', 'BUILD-B'])
    assert.equal(actual.decidingRecordId, 'BUILD-B')
    assert.equal(actual.status, expected.status)
  }

  assert.equal(set.query('1.2.4+build.1').status, 'affected')
  assert.equal(set.query('1.2.4+build.1').decidingRecordId, 'BUILD-C')
  assert.equal(set.query('1.2.2+build.1').status, 'uncovered')

  const versions = sampleVersions(records)
  assertQueriesAgree(set, records, versions)
})

test('open-ended ranges are not enumerated minor by minor', () => {
  const records = [
    { id: 'OPEN', range: '>=1.0.0', status: 'affected', priority: 1 },
  ]
  const set = new VersionSet(records)

  // One prerelease channel plus a release segment below and above the lower
  // bound. However far the range extends, no per-minor segments are created.
  const report = set.report()
  assert.deepEqual(
    report.map(segment => [segment.channel, segment.start, segment.end, segment.status]),
    [
      ['prerelease', null, null, 'uncovered'],
      ['release', null, '1.0.0', 'uncovered'],
      ['release', '1.0.0', null, 'affected'],
    ]
  )
  assert.equal(set.query('9999.9999.9999').status, 'affected')
  assert.equal(set.query('100000.0.0').status, 'affected')
  assert.equal(set.query('0.9999.9999').status, 'uncovered')

  const records2 = [
    { id: 'OPEN2', range: '>=1.0.0 <1.0.1', status: 'affected', priority: 1 },
  ]
  const set2 = new VersionSet(records2)
  const report2 = set2.report()
  assert.equal(report2.length, 4)
  assert.deepEqual(
    report2.map(segment => [segment.start, segment.startInclusive, segment.end, segment.endInclusive, segment.status]),
    [
      [null, false, null, false, 'uncovered'],
      [null, false, '1.0.0', false, 'uncovered'],
      ['1.0.0', true, '1.0.0', true, 'affected'],
      ['1.0.1', true, null, false, 'uncovered'],
    ]
  )
  assert.equal(set2.query('1.0.0-rc.1').status, 'uncovered')
  assert.equal(set2.query('1.0.0').status, 'affected')
  assert.equal(set2.query('1.0.0+build').status, 'affected')
})

test('records are validated', () => {
  const base = { id: 'ok', range: '*', status: 'affected', priority: 0 }
  assert.throws(() => new VersionSet([base, { ...base }]), /duplicate record id/)
  assert.throws(
    () => new VersionSet([{ id: 'bad', range: '*', status: 'bogus', priority: 0 }]),
    /unknown status/
  )
  assert.throws(
    () => new VersionSet([{ id: 'bad', range: '*', status: 'affected' }]),
    /priority/
  )
  assert.throws(
    () => new VersionSet([{ id: 'bad', range: 'not a range', status: 'affected', priority: 0 }]),
    /invalid range/
  )
  assert.throws(
    () => new VersionSet({ id: 'bad', range: '*', status: 'affected', priority: 0 }),
    /records must be an array/
  )

  // Common advisory vocabulary is normalized to the two statuses.
  const aliases = new VersionSet([
    { id: 'v', range: '>=1.0.0', status: 'vulnerable', priority: 1 },
    { id: 'p', range: '>=1.5.0', status: 'patched', priority: 2 },
  ])
  assert.equal(aliases.query('1.6.0').status, 'fixed')
  assert.deepEqual(aliases.query('1.6.0').recordIds, ['p', 'v'])
})

test('query accepts SemVer instances', () => {
  const set = new VersionSet(splitAdvisory())
  const semver = new SemVer('1.4.4+build.1')
  const actual = set.query(semver)
  assert.equal(actual.status, 'fixed')
  assert.equal(actual.version, '1.4.4')
  assert.equal(actual.raw, semver.raw)
})
