// Storage for annotations that live beside a Trix document.
//
// An annotation never wraps editor content in markup. It is a separate record
// keyed by a stable id, pointing at a half-open range in the document through
// two biased endpoints. The document's exported HTML therefore contains no
// annotation data.
//
// The set is immutable under document edits: transform() returns a new set.
// Application-owned content fields and deletion intents are revisioned so an
// undo/redo, which restores endpoint positions captured in a snapshot, cannot
// overwrite content the application changed after the edit.

import BasicObject from "../core/basic_object.js"
import { normalizeRange } from "../core/helpers/index.js"
import { normalizeBias, transformAnnotation } from "./position_transform.js"

const POSITION_FIELDS = [ "start", "end", "startBias", "endBias", "detached" ]
const RESERVED_FIELDS = POSITION_FIELDS.concat([ "id", "revision" ])

let annotationSequence = 0

export default class AnnotationSet extends BasicObject {
  static box(annotations) {
    if (annotations instanceof this) return annotations
    return new this(annotations)
  }

  static restore(set, snapshot) {
    return this.box(set).restoreSnapshot(snapshot)
  }

  constructor(annotations = []) {
    super(...arguments)
    this.records = []
    this.byId = {}
    this.tombstones = {}

    for (const annotation of annotations) {
      this.ingest(annotation)
    }
  }

  // Building
  //
  // descriptor: { id, range: [start, end], startBias?, endBias?, ...content }
  add(descriptor = {}) {
    const id = descriptor.id
    if (id == null || id === "") {
      throw new Error("annotations require a stable id")
    }
    if (this.byId[id] != null) {
      throw new Error(`an annotation with id ${String(id)} already exists`)
    }

    const range = normalizeRange(descriptor.range ?? [ descriptor.start, descriptor.end ])
    if (!range || range[0] < 0 || range[1] < range[0]) {
      throw new Error("annotations require a valid half-open range")
    }

    const record = this.copyContent(descriptor)
    Object.assign(record, {
      id,
      start: range[0],
      end: range[1],
      startBias: normalizeBias(descriptor.startBias ?? "before"),
      endBias: normalizeBias(descriptor.endBias ?? "after"),
      detached: !!descriptor.detached,
      revision: descriptor.revision ?? ++annotationSequence,
    })

    return this.copyWith({ records: this.records.concat(record), tombstones: this.tombstones })
  }

  // Application content edits never move endpoints, but bump a revision so a
  // later undo/redo cannot clobber them with snapshot content.
  update(id, content = {}) {
    const existing = this.byId[id]
    if (!existing) return this
    const record = Object.assign(this.copyContent(existing), this.copyContent(content), {
      id,
      start: existing.start,
      end: existing.end,
      startBias: existing.startBias,
      endBias: existing.endBias,
      detached: existing.detached,
      revision: existing.revision + 1,
    })
    return this.copyWith({ records: this.replaceRecord(record), tombstones: this.tombstones })
  }

  // Removal is a tombstone, not just a splice: the id must stay gone even if
  // an older undo snapshot still contains a record for it.
  remove(id) {
    if (this.byId[id] == null && !this.tombstones[id]) return this
    const records = this.records.filter((record) => record.id !== id)
    const tombstones = Object.assign({}, this.tombstones, { [id]: true })
    return this.copyWith({ records, tombstones })
  }

  // Document edits: numeric span transforms only, no string re-anchoring.
  transform(changes) {
    const records = this.records.map((record) =>
      Object.assign(this.copyContent(record), transformAnnotation(record, changes), {
        id: record.id,
        revision: record.revision,
      })
    )
    return this.copyWith({ records, tombstones: this.tombstones })
  }

  // Queries against the current document
  //
  // getAnnotationRange returns the live half-open range for an attached
  // annotation, or null for a detached/missing one. Detached records keep
  // their id and last positions instead of silently pointing at nearby text.
  getAnnotationRange(id) {
    const record = this.byId[id]
    if (!record || record.detached) return null
    return [ record.start, record.end ]
  }

  isDetached(id) {
    return !!this.byId[id]?.detached
  }

  getAnnotation(id) {
    const record = this.byId[id]
    return record ? this.copyRecord(record) : undefined
  }

  getAnnotations() {
    return this.records.map((record) => this.copyRecord(record))
  }

  getActiveAnnotations() {
    return this.getAnnotations().filter((record) => !record.detached)
  }

  getDetachedAnnotations() {
    return this.getAnnotations().filter((record) => record.detached)
  }

  // Snapshots
  //
  // A snapshot deep-copies records and tombstones. Undo entries are created
  // before an edit, so they capture pre-edit endpoint positions.
  getSnapshot() {
    return {
      records: this.records.map((record) => this.copyRecord(record)),
      tombstones: Object.assign({}, this.tombstones),
    }
  }

  // Reconcile a snapshot back over the live set:
  //   * endpoint positions/bias/detached come from the snapshot (the edit
  //     being undone/redone owns positional state),
  //   * application content newer than the snapshot is preserved,
  //   * tombstones (deletion intent) always win,
  //   * records created after the snapshot are left in place.
  restoreSnapshot(snapshot) {
    if (!snapshot) return this
    const currentById = this.byId
    const tombstones = Object.assign({}, this.tombstones, snapshot.tombstones || {})
    const restored = []
    const consumedIds = {}

    for (const snap of snapshot.records || []) {
      consumedIds[snap.id] = true
      if (tombstones[snap.id] || this.tombstones[snap.id]) continue

      const current = currentById[snap.id]
      const base = current && current.revision > snap.revision ? current : snap
      const record = Object.assign(this.copyContent(base), {
        id: snap.id,
        start: snap.start,
        end: snap.end,
        startBias: normalizeBias(snap.startBias),
        endBias: normalizeBias(snap.endBias),
        detached: !!snap.detached,
        revision: current ? Math.max(current.revision, snap.revision) : snap.revision,
      })
      restored.push(record)
    }

    for (const record of this.records) {
      if (!consumedIds[record.id] && !tombstones[record.id]) {
        restored.push(this.copyRecord(record))
      }
    }

    return this.copyWith({ records: restored, tombstones })
  }

  // Internal

  ingest(annotation) {
    const record = this.copyRecord(annotation)
    if (record.id == null) throw new Error("annotations require a stable id")
    record.startBias = normalizeBias(record.startBias ?? "before")
    record.endBias = normalizeBias(record.endBias ?? "after")
    record.detached = !!record.detached
    record.revision = record.revision ?? ++annotationSequence
    this.records.push(record)
    this.byId[record.id] = record
    if (annotation.tombstones) Object.assign(this.tombstones, annotation.tombstones)
  }

  replaceRecord(record) {
    return this.records.map((existing) => (existing.id === record.id ? record : existing))
  }

  copyWith({ records, tombstones }) {
    const copy = new this.constructor()
    copy.records = records.slice()
    copy.byId = {}
    for (const record of copy.records) copy.byId[record.id] = record
    copy.tombstones = Object.assign({}, tombstones)
    return copy
  }

  copyRecord(record) {
    return Object.assign(this.copyContent(record), {
      id: record.id,
      start: record.start,
      end: record.end,
      startBias: normalizeBias(record.startBias),
      endBias: normalizeBias(record.endBias),
      detached: !!record.detached,
      revision: record.revision ?? ++annotationSequence,
    })
  }

  copyContent(source = {}) {
    const content = {}
    for (const key in source) {
      if (!RESERVED_FIELDS.includes(key)) content[key] = source[key]
    }
    return content
  }
}
