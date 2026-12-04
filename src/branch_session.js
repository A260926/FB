"use strict";
/**
 * EditSession branch support.
 *
 * A branch is a second EditSession created from a snapshot of the parent
 * session.  Every UTF-16 code unit of the snapshot (newlines included, one
 * code unit each) owns an origin.  Both the parent document and the branch
 * document are followed through their real deltas, so undo/redo, and in
 * particular the restoration of deleted characters, keep their provenance.
 *
 * The merge is computed against those origins rather than against the
 * current row/column of either document.  This makes repeated text harmless
 * and allows edits on disjoint parts of the snapshot to be combined.
 */

var Range = require("./range").Range;

var TRACKER_KEY = "$branchDocumentTracker";
var nextViewId = 0;

function hasOwn(obj, key) {
    return Object.prototype.hasOwnProperty.call(obj, key);
}

function comparePoints(a, b) {
    return Range.comparePoints(a, b);
}

function isNoopDelta(delta) {
    if (delta.action === "insert")
        return delta.lines.length <= 1 && !delta.lines[0];
    return comparePoints(delta.start, delta.end) === 0;
}

/**
 * Number of canonical code units represented by a delta's text.  Documents
 * may expose \r\n through getValue(), but the merge base deliberately treats
 * a newline as one unit.
 */
function deltaTextLength(delta) {
    return delta.lines.join("\n").length;
}

/**
 * Canonical offset (newline counted as one code unit) of a document point.
 */
function canonicalOffset(lines, point) {
    var offset = 0;
    var row = Math.min(Math.max(point.row, 0), lines.length - 1);
    for (var i = 0; i < row; i++)
        offset += lines[i].length + 1;
    return offset + Math.min(Math.max(point.column, 0), lines[row].length);
}

/**
 * Convert a canonical offset back to a document point.  If the offset points
 * at a newline code unit, the position is the end of that line, matching the
 * point stored in Ace deltas.
 */
function positionFromOffset(lines, offset) {
    var current = 0;
    for (var row = 0; row < lines.length; row++) {
        var length = lines[row].length;
        if (offset <= current + length)
            return {row: row, column: offset - current};
        current += length + 1;
    }
    var last = lines.length - 1;
    return {row: last, column: lines[last].length};
}

function makeIdentityTape(length) {
    var tape = new Array(length);
    for (var i = 0; i < length; i++)
        tape[i] = i;
    return tape;
}

/* ------------------------------------------------------------------------- *
 * Provenance carried by delta objects.  The property is non-enumerable so
 * the regular undo-manager serialization is unaffected.
 * ------------------------------------------------------------------------- */

function provenanceMap(delta) {
    if (hasOwn(delta, "$branchOrigins") && delta.$branchOrigins)
        return delta.$branchOrigins;
    Object.defineProperty(delta, "$branchOrigins", {
        value: {},
        writable: true,
        configurable: true,
        enumerable: false
    });
    return delta.$branchOrigins;
}

/* ------------------------------------------------------------------------- *
 * Per-document view registry.  A view owns a flat origin tape parallel to
 * the document's canonical text.  The document's applyDelta is wrapped while
 * at least one view exists; the wrapper updates all tapes before the delta
 * is applied and records removed origins on the delta so an inverse delta
 * can restore them.
 * ------------------------------------------------------------------------- */

function ensureTracker(doc) {
    if (doc[TRACKER_KEY])
        return doc[TRACKER_KEY];

    // The prototype methods are shadowed by own properties while views are
    // attached.  These fallbacks are correct even when the tracker is later
    // unwrapped and re-created, because they do not capture the tracker.
    var inheritedApplyDelta = doc.applyDelta;
    var inheritedSetValue = doc.setValue;
    var inheritedRevertDelta = doc.revertDelta;

    var state = {
        views: [],
        originalApplyDelta: hasOwn(doc, "applyDelta") ? doc.applyDelta : null,
        originalSetValue: hasOwn(doc, "setValue") ? doc.setValue : null,
        originalRevertDelta: hasOwn(doc, "revertDelta") ? doc.revertDelta : null
    };
    Object.defineProperty(doc, TRACKER_KEY, {
        value: state,
        writable: false,
        configurable: true,
        enumerable: false
    });

    doc.applyDelta = function(delta, doNotValidate) {
        prepareDelta(doc, delta);
        if (state.originalApplyDelta)
            return state.originalApplyDelta.apply(this, arguments);
        return inheritedApplyDelta.apply(this, arguments);
    };
    doc.setValue = function() {
        invalidateParentViews(doc);
        if (state.originalSetValue)
            return state.originalSetValue.apply(this, arguments);
        return inheritedSetValue.apply(this, arguments);
    };
    // Undo of a removal re-inserts the removed lines through a fresh delta
    // object.  Provenance recorded on the removal must follow the text back
    // in, otherwise a later undo would tag restored base characters as new.
    doc.revertDelta = function(delta) {
        var inverse = {
            start: this.clonePos(delta.start),
            end: this.clonePos(delta.end),
            action: (delta.action === "insert" ? "remove" : "insert"),
            lines: delta.lines.slice()
        };
        if (delta.action === "remove" && delta.$branchOrigins) {
            var copied = provenanceMap(inverse);
            Object.keys(delta.$branchOrigins).forEach(function(key) {
                copied[key] = delta.$branchOrigins[key];
            });
        }
        // The applyDelta wrapper prepends the copied origins to the tapes.
        return this.$safeApplyDelta(inverse);
    };
    return state;
}

function unwrapTracker(doc, state) {
    // Remove the wrappers, restoring any pre-existing own methods.
    if (state.originalApplyDelta)
        doc.applyDelta = state.originalApplyDelta;
    else
        delete doc.applyDelta;
    if (state.originalSetValue)
        doc.setValue = state.originalSetValue;
    else
        delete doc.setValue;
    if (state.originalRevertDelta)
        doc.revertDelta = state.originalRevertDelta;
    else
        delete doc.revertDelta;
    delete doc[TRACKER_KEY];
}

function addView(doc, role, tape) {
    var state = ensureTracker(doc);
    var view = {
        id: ++nextViewId,
        role: role,
        record: null,
        tape: tape,
        disabled: false
    };
    state.views.push(view);
    return view;
}

function removeView(doc, view) {
    var state = doc && doc[TRACKER_KEY];
    if (!state || !view)
        return;
    var index = state.views.indexOf(view);
    if (index !== -1)
        state.views.splice(index, 1);
    view.disabled = true;
    if (!state.views.length)
        unwrapTracker(doc, state);
}

function prepareDelta(doc, delta, state) {
    state = state || doc[TRACKER_KEY];
    if (!state || !state.views.length || isNoopDelta(delta))
        return;

    // Large inserts are split by Document into smaller deltas which are
    // themselves wrapped; let those chunks do the tracking.
    if (delta.action === "insert" && delta.lines.length > 20000)
        return;

    var lines = doc.getAllLines();
    var offset = canonicalOffset(lines, delta.start);
    var length = deltaTextLength(delta);
    var map = provenanceMap(delta);

    for (var i = 0; i < state.views.length; i++) {
        var view = state.views[i];
        if (view.disabled)
            continue;

        if (delta.action === "remove") {
            var removed = view.tape.slice(offset, offset + length);
            map[view.id] = removed;
            view.tape.splice(offset, length);
        } else {
            var origins = map[view.id];
            if (!origins || origins.length !== length) {
                origins = new Array(length);
                for (var j = 0; j < length; j++)
                    origins[j] = -1;
                map[view.id] = origins;
            }
            Array.prototype.splice.apply(view.tape, [offset, 0].concat(origins));
        }
    }
}

/**
 * Mark every branch that uses `doc` as its parent document as invalidated.
 * Called from the document's setValue wrapper before the text is replaced.
 */
function invalidateParentViews(doc) {
    var state = doc[TRACKER_KEY];
    if (!state || !state.views.length)
        return;

    var records = [];
    for (var i = 0; i < state.views.length; i++) {
        var view = state.views[i];
        if (view.role === "parent" && view.record)
            records.push(view.record);
    }
    records.forEach(function(record) {
        if (!record.closed)
            record.invalidated = true;
        detachRecord(record);
    });
}

/* ------------------------------------------------------------------------- *
 * Record lifecycle
 * ------------------------------------------------------------------------- */

function removeRecordFromSession(record) {
    var records = record.parentSession && record.parentSession.$branchRecords;
    if (records) {
        var index = records.indexOf(record);
        if (index !== -1)
            records.splice(index, 1);
    }
}

function detachRecord(record) {
    if (record.detached)
        return;
    record.detached = true;
    removeView(record.parentDoc, record.parentView);
    removeView(record.ownDoc, record.ownView);
}

exports.invalidateSessionBranches = function(session) {
    var records = session.$branchRecords || [];
    records.forEach(function(record) {
        if (!record.closed)
            record.invalidated = true;
        detachRecord(record);
    });
    session.$branchRecords = [];
};

/* ------------------------------------------------------------------------- *
 * Side model derived from the current document and its origin tape.
 * ------------------------------------------------------------------------- */

function buildSideModel(doc, view, baseLength) {
    var lines = doc.getAllLines();
    var text = lines.join("\n");
    var tape = view.tape;

    var kept = new Array(baseLength);
    for (var i = 0; i < baseLength; i++)
        kept[i] = false;
    for (var t = 0; t < tape.length && t < text.length; t++) {
        var origin = tape[t];
        if (origin >= 0 && origin < baseLength)
            kept[origin] = true;
    }

    var missingRuns = [];
    var runStart = -1;
    for (var b = 0; b <= baseLength; b++) {
        var missing = b < baseLength && !kept[b];
        if (missing && runStart === -1)
            runStart = b;
        if (!missing && runStart !== -1) {
            missingRuns.push({start: runStart, end: b});
            runStart = -1;
        }
    }

    var insertRuns = [];
    var index = 0;
    while (index < tape.length) {
        if (!(tape[index] >= 0)) {
            var start = index;
            while (index < tape.length && !(tape[index] >= 0))
                index++;
            var end = index;

            var left = -1;
            for (var l = start - 1; l >= 0; l--) {
                if (tape[l] >= 0 && tape[l] < baseLength) {
                    left = tape[l];
                    break;
                }
            }
            var right = baseLength;
            for (var r = end; r < tape.length; r++) {
                if (tape[r] >= 0 && tape[r] < baseLength) {
                    right = tape[r];
                    break;
                }
            }

            var anchor = left + 1;
            insertRuns.push({
                start: start,
                end: end,
                anchor: anchor,
                rangeStart: anchor,
                rangeEnd: right,
                replacement: right > anchor,
                text: text.slice(start, end)
            });
        } else {
            index++;
        }
    }

    return {
        doc: doc,
        view: view,
        lines: lines,
        text: text,
        tape: tape,
        kept: kept,
        missingRuns: missingRuns,
        insertRuns: insertRuns
    };
}

function missingRunContaining(model, position) {
    var runs = model.missingRuns;
    for (var i = 0; i < runs.length; i++) {
        var run = runs[i];
        if (position >= run.start && position <= run.end)
            return run;
    }
    return null;
}

function pairedInsertion(model, run) {
    for (var i = 0; i < model.insertRuns.length; i++) {
        var insertion = model.insertRuns[i];
        if (insertion.replacement
            && insertion.rangeStart === run.start
            && insertion.rangeEnd === run.end)
            return insertion;
    }
    return null;
}

/* ------------------------------------------------------------------------- *
 * Conflicts
 * ------------------------------------------------------------------------- */

function addConflict(conflicts, start, end) {
    conflicts.push({start: start, end: end});
}

function collectConflicts(parentModel, branchModel) {
    var conflicts = [];
    var pRuns = parentModel.missingRuns;
    var bRuns = branchModel.missingRuns;

    // A base range deleted/replaced on both sides.
    for (var i = 0; i < pRuns.length; i++) {
        for (var j = 0; j < bRuns.length; j++) {
            var start = Math.max(pRuns[i].start, bRuns[j].start);
            var end = Math.min(pRuns[i].end, bRuns[j].end);
            if (start < end)
                addConflict(conflicts, start, end);
        }
    }

    var pInserts = parentModel.insertRuns.filter(function(run) {
        return !run.replacement;
    });
    var bInserts = branchModel.insertRuns.filter(function(run) {
        return !run.replacement;
    });

    // Two pure insertions at the same base gap conflict even when the
    // inserted bytes are identical.
    for (var a = 0; a < pInserts.length; a++) {
        for (var c = 0; c < bInserts.length; c++) {
            if (pInserts[a].anchor === bInserts[c].anchor)
                addConflict(conflicts, pInserts[a].anchor, pInserts[a].anchor);
        }
    }

    // A pure insertion strictly inside a deleted range of the other side.
    for (var p = 0; p < pInserts.length; p++) {
        var anchor = pInserts[p].anchor;
        for (var br = 0; br < bRuns.length; br++) {
            if (anchor > bRuns[br].start && anchor < bRuns[br].end)
                addConflict(conflicts, anchor, anchor);
        }
    }
    for (var q = 0; q < bInserts.length; q++) {
        var bAnchor = bInserts[q].anchor;
        for (var pr = 0; pr < pRuns.length; pr++) {
            if (bAnchor > pRuns[pr].start && bAnchor < pRuns[pr].end)
                addConflict(conflicts, bAnchor, bAnchor);
        }
    }

    return mergeConflicts(conflicts);
}

function mergeConflicts(conflicts) {
    if (!conflicts.length)
        return conflicts;

    conflicts.sort(function(a, b) {
        return a.start - b.start || a.end - b.end;
    });

    var merged = [];
    for (var i = 0; i < conflicts.length; i++) {
        var current = conflicts[i];
        var last = merged[merged.length - 1];
        if (last && current.start <= last.end) {
            if (current.end > last.end)
                last.end = current.end;
        } else {
            merged.push({start: current.start, end: current.end});
        }
    }
    return merged;
}

/* ------------------------------------------------------------------------- *
 * Mapping branch operations to the parent document
 * ------------------------------------------------------------------------- */

function buildOffsetMap(model, baseLength) {
    var map = new Array(baseLength);
    for (var i = 0; i < baseLength; i++)
        map[i] = -1;
    for (var t = 0; t < model.tape.length; t++) {
        var origin = model.tape[t];
        if (origin >= 0 && origin < baseLength && map[origin] === -1)
            map[origin] = t;
    }
    return map;
}

function boundaryOffset(model, offsetMap, baseLength, boundary) {
    if (boundary >= baseLength)
        return model.tape.length;

    var missing = missingRunContaining(model, boundary);
    if (!missing) {
        if (offsetMap[boundary] !== -1)
            return offsetMap[boundary];
        // Should not happen for an unmodified base character, but keep a
        // sensible fallback.
        return model.tape.length;
    }

    if (boundary === missing.start) {
        var insertion = pairedInsertion(model, missing);
        if (insertion)
            return insertion.start;
        return missing.start === 0 ? 0 : offsetMap[missing.start - 1] + 1;
    }

    if (boundary === missing.end) {
        var ending = pairedInsertion(model, missing);
        if (ending)
            return ending.end;
        return missing.end >= baseLength ? model.tape.length : offsetMap[missing.end];
    }

    // A pure insertion strictly inside a deleted range; conflicts are
    // detected before this point, but return the start of the range as
    // a safe fallback.
    return missing.start === 0 ? 0 : offsetMap[missing.start - 1] + 1;
}

function buildMergeOperations(parentModel, branchModel, baseLength) {
    var parentOffsets = buildOffsetMap(parentModel, baseLength);
    var operations = [];

    for (var i = 0; i < branchModel.missingRuns.length; i++) {
        var run = branchModel.missingRuns[i];
        var insertion = pairedInsertion(branchModel, run);
        var start = parentOffsets[run.start];
        var end = parentOffsets[run.end - 1] + 1;
        operations.push({
            offset: start,
            end: end,
            text: insertion ? insertion.text : "",
            anchor: run.start,
            kind: "replace"
        });
    }

    for (var j = 0; j < branchModel.insertRuns.length; j++) {
        var insert = branchModel.insertRuns[j];
        if (insert.replacement)
            continue;
        var offset = boundaryOffset(parentModel, parentOffsets, baseLength, insert.anchor);
        operations.push({
            offset: offset,
            end: offset,
            text: insert.text,
            anchor: insert.anchor,
            kind: "insert"
        });
    }

    operations.sort(function(a, b) {
        return a.offset - b.offset || a.anchor - b.anchor || a.end - b.end;
    });
    return operations;
}

/**
 * Flush any parent edit that the undo manager has not picked up yet into its
 * own group, so the merge can start a clean new group.  Calling this early
 * only force-flushes an already recorded delta; the timeout is unrelated to
 * the current operation and must not be left pending across markUndoGroup.
 */
function isolateParentHistory(parentSession) {
    if (parentSession.$informUndoManager)
        parentSession.$informUndoManager.cancel();
    parentSession.mergeUndoDeltas = false;
    if (parentSession.getUndoManager)
        parentSession.getUndoManager().startNewGroup();
}

function applyOperations(parentSession, operations) {
    if (!operations.length)
        return false;

    isolateParentHistory(parentSession);
    if (parentSession.markUndoGroup)
        parentSession.markUndoGroup();
    // Raw Document.replace writes two deltas (remove then insert); keep them
    // in one entry so a single undo reverses the whole replacement.
    parentSession.mergeUndoDeltas = true;

    var doc = parentSession.getDocument();
    var shift = 0;

    for (var i = 0; i < operations.length; i++) {
        var operation = operations[i];
        var lines = doc.getAllLines();
        var start = operation.offset + shift;
        var end = operation.end + shift;
        var startPoint = positionFromOffset(lines, start);
        var text = operation.text;

        if (operation.kind === "insert") {
            if (text)
                doc.insert(startPoint, text);
        } else {
            var endPoint = positionFromOffset(lines, end);
            if (start !== end || text)
                doc.replace(Range.fromPoints(startPoint, endPoint), text);
        }

        shift += text.length - (operation.end - operation.offset);
    }

    if (parentSession.markUndoGroup)
        parentSession.markUndoGroup();
    return true;
}

/* ------------------------------------------------------------------------- *
 * Record / merge
 * ------------------------------------------------------------------------- */

exports.createRecord = function(parentSession, branchSession, baseText) {
    var parentDoc = parentSession.getDocument();
    var ownDoc = branchSession.getDocument();
    var baseLength = baseText.length;
    var parentView = addView(parentDoc, "parent", makeIdentityTape(baseLength));
    var ownView = addView(ownDoc, "own", makeIdentityTape(baseLength));

    var record = {
        parentSession: parentSession,
        parentDoc: parentDoc,
        branchSession: branchSession,
        ownDoc: ownDoc,
        baseText: baseText,
        baseLength: baseLength,
        parentView: parentView,
        ownView: ownView,
        closed: false,
        invalidated: false,
        detached: false,
        merge: function() {
            return mergeRecord(record);
        },
        cancel: function() {
            return cancelRecord(record);
        }
    };
    parentView.record = record;
    ownView.record = record;
    branchSession.$branchOwnerRecord = record;

    if (!parentSession.$branchRecords)
        parentSession.$branchRecords = [];
    parentSession.$branchRecords.push(record);
    return record;
};

function closeRecord(record) {
    if (record.closed)
        return;
    record.closed = true;
    removeRecordFromSession(record);
    detachRecord(record);
}

function mergeRecord(record) {
    if (record.closed)
        return {status: "closed"};
    if (record.invalidated || record.parentSession.destroyed
        || record.parentSession.getDocument() !== record.parentDoc
        || record.branchSession.getDocument() !== record.ownDoc) {
        record.invalidated = true;
        detachRecord(record);
        return {status: "invalidated"};
    }

    var parentModel = buildSideModel(record.parentDoc, record.parentView, record.baseLength);
    var branchModel = buildSideModel(record.ownDoc, record.ownView, record.baseLength);

    // A branch which is identical to its fork point has nothing to merge,
    // regardless of any later parent edits.
    if (branchModel.text === record.baseText) {
        closeRecord(record);
        return {status: "merged", changed: false};
    }

    var conflicts = collectConflicts(parentModel, branchModel);
    if (conflicts.length)
        return {status: "conflict", conflicts: conflicts};

    var operations = buildMergeOperations(parentModel, branchModel, record.baseLength);
    closeRecord(record);
    applyOperations(record.parentSession, operations);
    return {status: "merged", changed: true};
}

function cancelRecord(record) {
    if (record.closed)
        return {status: "closed"};
    closeRecord(record);
    return {status: "closed"};
}

exports._internals = {
    buildSideModel: buildSideModel,
    collectConflicts: collectConflicts,
    buildMergeOperations: buildMergeOperations,
    canonicalOffset: canonicalOffset,
    positionFromOffset: positionFromOffset
};
