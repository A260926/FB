'use strict'

const SemVer = require('./semver')
const Range = require('./range')
const Comparator = require('./comparator')
const compare = require('../functions/compare')
const parseOptions = require('../internal/parse-options')
const { MAX_SAFE_INTEGER } = require('../internal/constants')

const AFFECTED = 'affected'
const FIXED = 'fixed'
const CONFLICT = 'conflict'
const UNCOVERED = 'uncovered'

// The lowest version that can occur in the SemVer universe.
const MIN_VERSION = new SemVer('0.0.0-0')

const STATUS_ALIASES = new Map([
  ['affected', AFFECTED],
  ['vulnerable', AFFECTED],
  ['vuln', AFFECTED],
  ['fixed', FIXED],
  ['patched', FIXED],
  ['unaffected', FIXED],
  ['not-affected', FIXED],
  ['not_affected', FIXED],
  ['notaffected', FIXED],
  ['resolved', FIXED],
])

const tupleOf = version => `${version.major}.${version.minor}.${version.patch}`

// The tuple immediately after `version`, carrying no prerelease. Used as a
// safe lower bound for any version that sorts after a release boundary.
const nextTupleOf = version => {
  if (version.patch < MAX_SAFE_INTEGER) {
    return `${version.major}.${version.minor}.${version.patch + 1}`
  }
  if (version.minor < MAX_SAFE_INTEGER) {
    return `${version.major}.${version.minor + 1}.0`
  }
  if (version.major < MAX_SAFE_INTEGER) {
    return `${version.major + 1}.0.0`
  }
  return `${version.major}.${version.minor}.${version.patch}`
}

const idCompare = (a, b) => {
  const as = String(a)
  const bs = String(b)
  return as < bs ? -1 : as > bs ? 1 : 0
}

const compareTuple = (a, b) => (
  a.major === b.major
    ? a.minor === b.minor
      ? a.patch === b.patch ? 0 : a.patch - b.patch
      : a.minor - b.minor
    : a.major - b.major
)

const compareBound = (a, b) => {
  if (a === null) {
    return b === null ? 0 : -1
  }
  if (b === null) {
    return 1
  }
  return compare(a, b)
}

const _parseVersion = (version, options) => {
  if (version instanceof SemVer) {
    return version
  }
  if (typeof version !== 'string') {
    throw new TypeError('a version string is required')
  }
  try {
    return new SemVer(version, options)
  } catch (er) {
    throw new TypeError(`Invalid Version: ${version}`)
  }
}

/**
 * A single, disjoint part of the partition produced by a {@link VersionSet}.
 *
 * A segment behaves like a set of versions: `test()` reports whether a
 * version belongs to it.  Segments are ordered in the report by their first
 * possible version.
 */
class VersionSegment {
  constructor (options, fields) {
    this.options = options
    this.kind = fields.kind
    this.tuple = fields.tuple || null
    this.excludeTuples = fields.excludeTuples ? [...fields.excludeTuples] : null
    this.start = fields.start || null
    this.startInclusive = !!fields.startInclusive
    this.end = fields.end || null
    this.endInclusive = !!fields.endInclusive
    this.status = fields.status
    this.recordIds = [...fields.recordIds]
    this.matches = fields.matches
      ? fields.matches.map(match => ({ ...match }))
      : this.recordIds.map(id => ({ id, status: this.status, priority: null }))
    this.decidingRecordIds = [...fields.decidingRecordIds]
    this.decidingRecordId = fields.decidingRecordId
    this.conflict = !!fields.conflict
    this.index = -1
  }

  /**
   * Does `version` belong to this segment?
   *
   * Build metadata never changes precedence, so a version that only differs
   * from an endpoint in its build is treated as equal to that endpoint.
   */
  test (version) {
    let sv
    try {
      sv = _parseVersion(version, this.options)
    } catch (er) {
      return false
    }

    if (this.kind === 'release' && sv.prerelease.length) {
      return false
    }
    if ((this.kind === 'prerelease' || this.kind === 'prereleaseTuple') &&
      !sv.prerelease.length) {
      return false
    }

    if (this.kind === 'prereleaseTuple') {
      if (tupleOf(sv) !== this.tuple) {
        return false
      }
    } else if (this.kind === 'prerelease') {
      if (this.excludeTuples && this.excludeTuples.includes(tupleOf(sv))) {
        return false
      }
    }

    if (this.start !== null) {
      const c = sv.compare(this.start)
      if (c < 0 || (c === 0 && !this.startInclusive)) {
        return false
      }
    }
    if (this.end !== null) {
      const c = sv.compare(this.end)
      if (c > 0 || (c === 0 && !this.endInclusive)) {
        return false
      }
    }
    return true
  }

  contains (version) {
    return this.test(version)
  }

  get channel () {
    return this.kind
  }

  describe () {
    let bounds
    if (this.start === null && this.end === null) {
      bounds = '*'
    } else if (this.start === null) {
      bounds = `${this.endInclusive ? '<=' : '<'}${this.end.version}`
    } else if (this.end === null) {
      bounds = `${this.startInclusive ? '>=' : '>'}${this.start.version}`
    } else {
      bounds = `${this.startInclusive ? '>=' : '>'}${this.start.version} ${
        this.endInclusive ? '<=' : '<'}${this.end.version}`
    }

    switch (this.kind) {
      case 'release':
        return `release ${bounds}`
      case 'prereleaseTuple':
        return `prerelease ${this.tuple} ${bounds}`
      case 'prerelease':
        return this.excludeTuples && this.excludeTuples.length
          ? `other prereleases ${bounds} (not ${this.excludeTuples.join(', ')})`
          : `prerelease ${bounds}`
      default:
        return `all versions ${bounds}`
    }
  }

  toString () {
    return this.describe()
  }

  toJSON (index) {
    return {
      index,
      channel: this.kind,
      tuple: this.tuple,
      excludeTuples: this.excludeTuples ? [...this.excludeTuples] : null,
      start: this.start === null ? null : this.start.version,
      startInclusive: this.startInclusive,
      end: this.end === null ? null : this.end.version,
      endInclusive: this.endInclusive,
      status: this.status,
      recordIds: [...this.recordIds],
      matches: this.matches.map(match => ({ ...match })),
      decidingRecordIds: [...this.decidingRecordIds],
      decidingRecordId: this.decidingRecordId,
      conflict: this.conflict,
      description: this.describe(),
    }
  }
}

/**
 * Partition the version space described by a set of security advisory
 * records.
 *
 * Each record is `{ id, range, status, priority }`, where `status` is
 * `"affected"` or `"fixed"`.  A numeric `priority` orders the records; the
 * larger the number, the higher the priority.  Input order never matters.
 *
 * The resulting partition is available as `set.segments` and `set.report()`.
 * `set.query(version)` gives the single answer for a concrete version.
 *
 * Options are the usual node-semver options.  `includePrerelease` controls
 * whether prerelease versions are eligible inside a range's bounds using
 * exactly the same rules as `Range#test`.
 */
class VersionSet {
  constructor (records, options) {
    options = Object.assign({}, parseOptions(options))
    this.options = options
    this.includePrerelease = !!options.includePrerelease
    this.loose = !!options.loose

    if (!Array.isArray(records)) {
      throw new TypeError('records must be an array')
    }

    this.records = records.map((record, index) => {
      if (!record || typeof record !== 'object') {
        throw new TypeError(`record at index ${index} must be an object`)
      }

      const id = record.id
      if (id === undefined || id === null || id === '') {
        throw new TypeError(`record at index ${index} is missing an id`)
      }

      const status = record.status === undefined ? record.type : record.status
      if (status === undefined) {
        throw new TypeError(`record ${id} is missing a status`)
      }
      const normalizedStatus = STATUS_ALIASES.get(String(status).toLowerCase())
      if (!normalizedStatus) {
        throw new TypeError(
          `record ${id} has an unknown status: ${String(status)}`
        )
      }

      const priority = record.priority
      if (typeof priority !== 'number' || !Number.isFinite(priority)) {
        throw new TypeError(`record ${id} must have a finite numeric priority`)
      }

      if (record.range === undefined || record.range === null) {
        throw new TypeError(`record ${id} is missing a range`)
      }

      let range
      try {
        range = new Range(record.range, options)
      } catch (er) {
        throw new TypeError(`record ${id} has an invalid range: ${er.message}`)
      }

      return {
        id,
        idKey: String(id),
        status: normalizedStatus,
        priority,
        range,
      }
    })

    const ids = new Set()
    for (const record of this.records) {
      if (ids.has(record.idKey)) {
        throw new TypeError(`duplicate record id: ${record.idKey}`)
      }
      ids.add(record.idKey)
    }

    this._preTupleKeys = new Set()
    this._endpoints = this._collectEndpoints()
    this.segments = this._buildSegments()
  }

  /**
   * The stable answer for one concrete version.
   *
   * Returns `{ status, recordIds, decidingRecordIds, decidingRecordId,
   * conflict, segmentIndex }`.  `recordIds` contains every record whose
   * range matches.  `decidingRecordIds` contains the records at the highest
   * priority.  If the highest-priority records disagree, `status` is
   * `"conflict"` and `conflict` is true; no record is selected by input
   * order.
   */
  query (version) {
    const sv = _parseVersion(version, this.options)
    const result = this._classify(sv)

    let segmentIndex = -1
    let segment = null
    for (let i = 0; i < this.segments.length; i++) {
      if (this.segments[i].test(sv)) {
        if (segmentIndex !== -1) {
          throw new Error(`version ${sv.version} belongs to more than one segment`)
        }
        segmentIndex = i
        segment = this.segments[i]
      }
    }
    if (segmentIndex === -1) {
      throw new Error(`version ${sv.version} does not belong to the partition`)
    }

    return {
      version: sv.version,
      raw: typeof version === 'string' ? version : version.raw,
      status: result.status,
      recordIds: result.recordIds,
      matches: result.matches,
      decidingRecordIds: result.decidingRecordIds,
      decidingRecordId: result.decidingRecordId,
      conflict: result.conflict,
      segmentIndex,
      segment,
    }
  }

  /** A JSON-safe, stable-ordered report of every segment. */
  report () {
    return this.segments.map((segment, index) => segment.toJSON(index))
  }

  toJSON () {
    return {
      options: { ...this.options },
      records: this.records.map(record => ({
        id: record.id,
        status: record.status,
        priority: record.priority,
        range: record.range.raw,
      })),
      segments: this.report(),
    }
  }

  _collectEndpoints () {
    const endpoints = []
    for (const record of this.records) {
      for (const branch of record.range.set) {
        for (const comparator of branch) {
          if (comparator.semver === Comparator.ANY) {
            continue
          }
          endpoints.push(comparator.semver)
          if (comparator.semver.prerelease.length) {
            this._preTupleKeys.add(tupleOf(comparator.semver))
          }
        }
      }
    }

    // In prerelease-inclusive mode the Range class still applies its own
    // undocumented prerelease allow-list, so any tuple named by a prerelease
    // comparator keeps a distinct prerelease channel; that is recorded above.

    endpoints.sort(compare)
    const unique = []
    for (const endpoint of endpoints) {
      if (!unique.length || compare(unique[unique.length - 1], endpoint) !== 0) {
        unique.push(endpoint)
      }
    }
    return unique
  }

  _classify (version) {
    let maxPriority = null
    const hits = []

    for (const record of this.records) {
      if (record.range.test(version)) {
        hits.push(record)
        if (maxPriority === null || record.priority > maxPriority) {
          maxPriority = record.priority
        }
      }
    }

    const recordIds = hits.map(record => record.id).sort(idCompare)
    if (!hits.length) {
      return {
        status: UNCOVERED,
        recordIds,
        matches: [],
        decidingRecordIds: [],
        decidingRecordId: null,
        conflict: false,
      }
    }

    const top = hits.filter(record => record.priority === maxPriority)
    const statuses = new Set(top.map(record => record.status))
    const conflict = statuses.size > 1
    const decidingRecordIds = top.map(record => record.id).sort(idCompare)

    return {
      status: conflict ? CONFLICT : top[0].status,
      recordIds,
      matches: hits
        .slice()
        .sort((a, b) => idCompare(a.id, b.id))
        .map(record => ({
          id: record.id,
          status: record.status,
          priority: record.priority,
        })),
      decidingRecordIds,
      decidingRecordId: decidingRecordIds.length === 1
        ? decidingRecordIds[0]
        : null,
      conflict,
    }
  }

  _cell (kind, tuple, excludeTuples, start, startInclusive, end, endInclusive, version) {
    const meta = this._classify(version)
    return {
      kind,
      tuple,
      excludeTuples,
      start,
      startInclusive,
      end,
      endInclusive,
      meta,
      metaKey: JSON.stringify([
        meta.status,
        meta.conflict,
        meta.recordIds,
        meta.decidingRecordIds,
        meta.decidingRecordId,
      ]),
    }
  }

  _pointCell (version) {
    if (this.includePrerelease) {
      return this._cell(
        'all', null, null, version, true, version, true, version
      )
    }
    if (version.prerelease.length) {
      const tuple = tupleOf(version)
      if (this._preTupleKeys.has(tuple)) {
        return this._cell(
          'prereleaseTuple', tuple, null,
          version, true, version, true, version
        )
      }
      return this._cell(
        'prerelease', null, [...this._preTupleKeys].sort(),
        version, true, version, true, version
      )
    }
    return this._cell(
      'release', null, null, version, true, version, true, version
    )
  }

  _between (version, low, high) {
    if (low !== null && compare(version, low) <= 0) {
      return false
    }
    if (high !== null && compare(version, high) >= 0) {
      return false
    }
    return true
  }

  // The smallest release version strictly greater than `low`.
  _releaseAfter (low) {
    if (low === null) {
      return new SemVer('0.0.0', this.options)
    }
    if (low.prerelease.length) {
      return new SemVer(`${low.major}.${low.minor}.${low.patch}`, this.options)
    }
    return new SemVer(nextTupleOf(low), this.options)
  }

  // A prerelease version of `tuple` strictly after `low`, if one exists
  // before `high`.  Appending `.0` is always a greater prerelease.
  _prereleaseAfterTuple (tupleVersion, low, high) {
    let candidate
    if (low === null || compareTuple(low, tupleVersion) < 0) {
      candidate = new SemVer(`${tupleOf(tupleVersion)}-0`, this.options)
    } else if (compareTuple(low, tupleVersion) > 0) {
      return null
    } else {
      if (!low.prerelease.length) {
        // All prereleases of this tuple sort before its release.
        return null
      }
      candidate = new SemVer(
        `${tupleOf(tupleVersion)}-${low.prerelease.join('.')}.0`,
        this.options
      )
    }

    return this._between(candidate, low, high) ? candidate : null
  }

  // The smallest generic version strictly greater than `low`.  This works
  // for both release and prerelease boundaries.
  _anyVersionAfter (low) {
    let candidate
    if (low === null) {
      candidate = new SemVer('0.0.0-0', this.options)
    } else if (low.prerelease.length) {
      candidate = new SemVer(
        `${low.major}.${low.minor}.${low.patch}-${low.prerelease.join('.')}.0`,
        this.options
      )
    } else {
      // The lowest version of the next tuple is strictly greater than the
      // `low` release boundary, and no later than anything semver can place
      // after it.
      candidate = new SemVer(`${nextTupleOf(low)}-0`, this.options)
    }
    return candidate
  }

  _nextFreeTuple (major, minor, patch) {
    let p = patch
    while (this._preTupleKeys.has(`${major}.${minor}.${p}`)) {
      p++
    }
    return `${major}.${minor}.${p}`
  }

  // A prerelease version of a tuple that no record can opt into, strictly
  // between `low` and `high`.  In the default pre-release mode such versions
  // are never matched, so one representative is enough to classify the whole
  // sub-interval.
  _genericPrereleaseAfter (low, high) {
    if (low === null) {
      const tuple = this._nextFreeTuple(0, 0, 0)
      const candidate = new SemVer(`${tuple}-0`, this.options)
      return this._between(candidate, low, high) ? candidate : null
    }

    const tuple = tupleOf(low)
    if (low.prerelease.length && !this._preTupleKeys.has(tuple)) {
      const candidate = new SemVer(
        `${tuple}-${low.prerelease.join('.')}.0`, this.options
      )
      return this._between(candidate, low, high) ? candidate : null
    }

    const nextTuple = this._nextFreeTuple(
      low.major, low.minor, low.patch + 1
    )
    const candidate = new SemVer(`${nextTuple}-0`, this.options)
    return this._between(candidate, low, high) ? candidate : null
  }

  _buildSegments () {
    const cells = []
    const endpoints = this._endpoints
    const tupleVersions = [...this._preTupleKeys]
      .sort()
      .map(key => new SemVer(key, this.options))
    const excludeTuples = [...this._preTupleKeys].sort()

    for (const endpoint of endpoints) {
      cells.push(this._pointCell(endpoint))
    }

    // Walk every open interval between consecutive comparator endpoints.
    // There are only finitely many endpoints, so open-ended ranges do not
    // require enumerating minor versions.
    for (let i = -1; i < endpoints.length; i++) {
      const low = i >= 0 ? endpoints[i] : null
      const high = i + 1 < endpoints.length ? endpoints[i + 1] : null

      if (this.includePrerelease) {
        // Prefer a version that is not an exact comparator boundary. `low`
        // is always closed off by its own point cell; even when the next
        // endpoint is far away, a boundary prerelease can still be subject
        // to Range's per-tuple prerelease allow-list.
        const version = this._anyVersionAfter(low)
        if (this._between(version, low, high)) {
          cells.push(this._cell(
            'all', null, null, low, false, high, false, version
          ))
        }
        continue
      }

      // Prerelease versions are not eligible in this mode, so a single
      // non-prerelease representative per interval suffices.
      const version = this._releaseAfter(low)
      if (this._between(version, low, high)) {
        cells.push(this._cell(
          'release', null, null, low, false, high, false, version
        ))
      }

      for (const tupleVersion of tupleVersions) {
        const tuple = tupleOf(tupleVersion)
        const version = this._prereleaseAfterTuple(tupleVersion, low, high)
        if (version !== null) {
          cells.push(this._cell(
            'prereleaseTuple', tuple, null,
            low, false, high, false, version
          ))
        }
      }

      const genericVersion = this._genericPrereleaseAfter(low, high)
      if (genericVersion !== null) {
        cells.push(this._cell(
          'prerelease', null, excludeTuples,
          low, false, high, false, genericVersion
        ))
      }
    }

    return this._mergeAndOrder(cells)
  }

  _mergeAndOrder (cells) {
    // Cells are only comparable within a channel: a release cell and a
    // prerelease cell may share the same numeric bounds while covering
    // disjoint sets of versions.
    const groups = new Map()
    for (const cell of cells) {
      const key = cell.kind === 'prereleaseTuple'
        ? `prereleaseTuple:${cell.tuple}`
        : cell.kind
      if (!groups.has(key)) {
        groups.set(key, [])
      }
      groups.get(key).push(cell)
    }

    const segments = []
    for (const group of groups.values()) {
      group.sort((a, b) => {
        const byStart = compareBound(a.start, b.start)
        if (byStart) {
          return byStart
        }
        // At the same start the inclusive cell begins with the boundary
        // itself; the exclusive one starts just after it.
        if (a.startInclusive !== b.startInclusive) {
          return a.startInclusive ? -1 : 1
        }
        const byEnd = compareBound(a.end, b.end)
        if (byEnd) {
          return byEnd
        }
        if (a.endInclusive !== b.endInclusive) {
          return a.endInclusive ? 1 : -1
        }
        return 0
      })

      let current = null
      for (const cell of group) {
        if (current && current.metaKey === cell.metaKey &&
          current.end !== null && cell.start !== null &&
          compare(current.end, cell.start) === 0 &&
          !(current.endInclusive && cell.startInclusive)) {
          // The two cells are contiguous: no version lives between them and
          // no version belongs to both, so the later one extends the range.
          current.end = cell.end
          current.endInclusive = cell.endInclusive
          continue
        }
        current = {
          kind: cell.kind,
          tuple: cell.tuple,
          excludeTuples: cell.excludeTuples,
          start: cell.start,
          startInclusive: cell.startInclusive,
          end: cell.end,
          endInclusive: cell.endInclusive,
          meta: cell.meta,
          metaKey: cell.metaKey,
        }
        segments.push(current)
      }
    }

    for (const segment of segments) {
      const meta = segment.meta
      segment.public = new VersionSegment(this.options, {
        kind: segment.kind,
        tuple: segment.tuple,
        excludeTuples: segment.excludeTuples,
        start: segment.start,
        startInclusive: segment.startInclusive,
        end: segment.end,
        endInclusive: segment.endInclusive,
        status: meta.status,
        recordIds: meta.recordIds,
        matches: meta.matches,
        decidingRecordIds: meta.decidingRecordIds,
        decidingRecordId: meta.decidingRecordId,
        conflict: meta.conflict,
      })
    }

    const sortStart = segment => {
      if (segment.start !== null) {
        return segment.start
      }
      switch (segment.kind) {
        case 'prereleaseTuple':
          return new SemVer(`${segment.tuple}-0`, this.options)
        case 'release':
          return new SemVer('0.0.0', this.options)
        default:
          return MIN_VERSION
      }
    }

    const kindRank = {
      prerelease: 0,
      prereleaseTuple: 1,
      release: 2,
      all: 3,
    }

    segments.sort((a, b) => {
      const byStart = compare(sortStart(a), sortStart(b))
      if (byStart) {
        return byStart
      }
      const byKind = kindRank[a.kind] - kindRank[b.kind]
      if (byKind) {
        return byKind
      }
      return idCompare(a.tuple || '', b.tuple || '')
    })

    return segments.map((segment, index) => {
      segment.public.index = index
      return segment.public
    })
  }
}

module.exports = VersionSet
module.exports.AFFECTED = AFFECTED
module.exports.FIXED = FIXED
module.exports.CONFLICT = CONFLICT
module.exports.UNCOVERED = UNCOVERED
