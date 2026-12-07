// @ts-nocheck
"use strict";

var Range = require("../range").Range;
var FoldLine = require("./fold_line").FoldLine;

var comparePoints = Range.comparePoints;

/**
 * Batch document edits that keep the still-valid folding levels collapsed.
 *
 * This mixin adds `applyEditsPreservingFolds(edits)` to `EditSession`. Every
 * edit is `{range, text}` where `range` addresses the document as it is
 * before the call (zero based rows, UTF-16 columns) and `text` is the
 * replacement for that range (an empty range is a pure insertion).
 *
 * The whole group is validated before anything is touched. The text changes
 * go through the regular `Document` modification path, so existing anchors
 * follow the real deltas. Folds that survive the edits keep their `Fold`
 * objects, placeholders and nesting; folds broken by a deletion are expanded
 * and their surviving sub folds are promoted to the nearest surviving
 * ancestor. The fold transformation is recorded in the same undo group as
 * the text deltas, so one call is exactly one undo step and undo/redo
 * restores text, fold objects and their parent/child structure together.
 *
 * @this {import("../edit_session").EditSession}
 */
function FoldEdits() {
    /**
     * Applies a group of text edits while preserving the folds that are
     * still valid afterwards.
     *
     * @param {{range: Range | {start: Point, end: Point}, text: string}[]} edits
     */
    this.applyEditsPreservingFolds = function(edits) {
        var prepared = $validateFoldEdits(this, edits);

        var active = [];
        for (var i = 0; i < prepared.length; i++) {
            if (!prepared[i].noop)
                active.push(prepared[i]);
        }
        // No edits at all, or every edit reproduces the exact text it
        // covers: do not touch the document, the folds, the undo history or
        // the redo stack.
        if (active.length == 0)
            return;

        var before = this.$captureFoldState();
        var entries = before.lines.length ? collectFoldEntries(this, active) : null;

        // Close any still open undo group, so that this call becomes exactly
        // one step in the undo history.
        this.markUndoGroup();

        this.$suspendFoldUpdates = true;
        try {
            // Apply from the end of the document towards the start, so the
            // pre-call coordinates of the remaining edits stay valid. The
            // changes go through the real Document modification path and
            // anchors (including the temporary fold anchors) follow the
            // emitted deltas.
            for (var i = active.length - 1; i >= 0; i--) {
                var edit = active[i];
                this.doc.replace(edit.range, edit.text);
            }
        } finally {
            this.$suspendFoldUpdates = false;
            if (entries)
                finishFoldEntries(entries);
        }

        if (entries) {
            var after = buildFoldState(entries);
            this.$setFoldState(after);
            if (this.$undoManager) {
                // Recorded after the text deltas of this group: undo reverts
                // the text first and then restores the old fold state, redo
                // re-applies the text first and then the new fold state.
                this.$undoManager.add({
                    action: "foldTransform",
                    before: before,
                    after: after
                }, this.mergeUndoDeltas);
                this.mergeUndoDeltas = true;
            }
            this.$afterFoldStateChange();
        }

        // Close the group, so a following change starts a new undo step.
        this.markUndoGroup();
    };

    /**
     * Captures the complete fold state (fold objects, ranges, nesting and
     * fold line grouping) as plain data referencing the live Fold objects.
     * @returns {{lines: Fold[][], ranges: Map<Fold, {start: Point, end: Point}>, children: Map<Fold, Fold[]>}}
     */
    this.$captureFoldState = function() {
        var state = {lines: [], ranges: new Map(), children: new Map()};
        var foldData = this.$foldData;
        for (var i = 0; i < foldData.length; i++) {
            var folds = foldData[i].folds;
            state.lines.push(folds.slice());
            for (var j = 0; j < folds.length; j++)
                captureFold(folds[j], state);
        }
        return state;
    };

    /**
     * Restores a fold state previously produced by `$captureFoldState` or by
     * the fold mapping of `applyEditsPreservingFolds`.
     * @param {{lines: Fold[][], ranges: Map, children: Map}} state
     */
    this.$setFoldState = function(state) {
        state.ranges.forEach(function(range, fold) {
            fold.start.row = range.start.row;
            fold.start.column = range.start.column;
            fold.end.row = range.end.row;
            fold.end.column = range.end.column;
            fold.sameRow = range.start.row == range.end.row;
        });
        state.children.forEach(function(children, fold) {
            fold.subFolds = fold.ranges = children.slice();
        });
        var foldData = this.$foldData;
        foldData.length = 0;
        for (var i = 0; i < state.lines.length; i++)
            foldData.push(new FoldLine(foldData, state.lines[i].slice()));
    };

    /**
     * Cache maintenance and notification after the fold structure was
     * replaced wholesale (applyEditsPreservingFolds and undo/redo of it).
     */
    this.$afterFoldStateChange = function() {
        this.$modified = true;
        this.$resetRowCache(0);
        if (this.$useWrapMode)
            this.$updateWrapData(0, this.getLength() - 1);
        this._signal("changeFold", {
            data: {start: {row: 0, column: 0}},
            action: "foldTransform"
        });
    };
}

/**
 * @param {Fold} fold
 * @param {{ranges: Map, children: Map}} state
 */
function captureFold(fold, state) {
    state.ranges.set(fold, {
        start: {row: fold.start.row, column: fold.start.column},
        end: {row: fold.end.row, column: fold.end.column}
    });
    state.children.set(fold, fold.subFolds.slice());
    for (var i = 0; i < fold.subFolds.length; i++)
        captureFold(fold.subFolds[i], state);
}

/**
 * Restores a point stored in fold-relative coordinates to absolute document
 * coordinates (mirrors `restorePoint` in fold.js).
 * @param {Point} point
 * @param {Point} anchor
 */
function restorePoint(point, anchor) {
    if (point.row == 0)
        point.column += anchor.column;
    point.row += anchor.row;
}

/**
 * Converts an absolute document point to coordinates relative to `anchor`
 * (mirrors `consumePoint` in fold.js).
 * @param {Point} point
 * @param {Point} anchor
 * @returns {Point}
 */
function consumePoint(point, anchor) {
    var row = point.row - anchor.row;
    var column = point.column;
    if (row == 0)
        column -= anchor.column;
    return {row: row, column: column};
}

/**
 * Collects every fold (top level folds and their sub folds) together with
 * its absolute range and its parent, decides which folds are broken by the
 * deletion ranges of `edits`, and anchors the start/end of every surviving
 * fold so their positions migrate with the real document deltas.
 *
 * Fold starts use the default anchor bias (an insertion exactly at the fold
 * start moves the fold start behind the inserted text, shifting the whole
 * fold), fold ends stick to the left (an insertion exactly at the fold end
 * lands outside the fold, which therefore does not expand).
 *
 * @param {import("../edit_session").EditSession} session
 * @param {Array} edits validated, non no-op edits in document order
 * @returns {Array}
 */
function collectFoldEntries(session, edits) {
    var entries = [];
    var foldData = session.$foldData;
    for (var i = 0; i < foldData.length; i++) {
        var folds = foldData[i].folds;
        for (var j = 0; j < folds.length; j++)
            addEntry(folds[j], null, null);
    }
    function addEntry(fold, parent, parentStart) {
        var start = {row: fold.start.row, column: fold.start.column};
        var end = {row: fold.end.row, column: fold.end.column};
        if (parentStart) {
            restorePoint(start, parentStart);
            restorePoint(end, parentStart);
        }
        var entry = {fold: fold, parent: parent, absStart: start, absEnd: end, dead: false};
        entries.push(entry);
        for (var i = 0; i < fold.subFolds.length; i++)
            addEntry(fold.subFolds[i], entry, start);
        return entry;
    }

    // A non-empty deletion range [a, b) expands a fold when it consumes the
    // fold start (a <= fold.start < b) or the fold end (a < fold.end <= b).
    for (var i = 0; i < entries.length; i++) {
        var entry = entries[i];
        for (var j = 0; j < edits.length; j++) {
            var edit = edits[j];
            if (edit.isEmpty)
                continue;
            var a = edit.start, b = edit.end;
            if (comparePoints(a, entry.absStart) <= 0 && comparePoints(entry.absStart, b) < 0)
                entry.dead = true;
            if (comparePoints(a, entry.absEnd) < 0 && comparePoints(entry.absEnd, b) <= 0)
                entry.dead = true;
        }
    }

    var doc = session.doc;
    for (var i = 0; i < entries.length; i++) {
        var entry = entries[i];
        if (entry.dead)
            continue;
        entry.startAnchor = doc.createAnchor(entry.absStart.row, entry.absStart.column);
        entry.endAnchor = doc.createAnchor(entry.absEnd.row, entry.absEnd.column);
        entry.endAnchor.$insertRight = true;
    }
    return entries;
}

/**
 * Reads the migrated positions of the surviving folds back from their
 * anchors and detaches the anchors. Folds whose mapped start is not before
 * their mapped end are expanded as well.
 * @param {Array} entries
 */
function finishFoldEntries(entries) {
    for (var i = 0; i < entries.length; i++) {
        var entry = entries[i];
        if (entry.dead)
            continue;
        entry.newStart = entry.startAnchor.getPosition();
        entry.newEnd = entry.endAnchor.getPosition();
        entry.startAnchor.detach();
        entry.endAnchor.detach();
        entry.startAnchor = entry.endAnchor = null;
        if (comparePoints(entry.newStart, entry.newEnd) >= 0)
            entry.dead = true;
    }
}

/**
 * Builds the post-edit fold state: surviving folds keep their objects,
 * surviving sub folds of expanded folds are promoted to the nearest
 * surviving ancestor (or become top level folds), sub fold ranges are
 * stored relative to their new parent and top level folds are grouped into
 * fold lines the same way `addFold` chains them.
 * @param {Array} entries
 * @returns {{lines: Fold[][], ranges: Map, children: Map}}
 */
function buildFoldState(entries) {
    var state = {lines: [], ranges: new Map(), children: new Map()};
    var survivors = [];
    var byParent = new Map();
    for (var i = 0; i < entries.length; i++) {
        var entry = entries[i];
        if (entry.dead)
            continue;
        survivors.push(entry);
        var parent = entry.parent;
        while (parent && parent.dead)
            parent = parent.parent;
        var list = byParent.get(parent);
        if (!list)
            byParent.set(parent, list = []);
        list.push(entry);
    }

    var byPosition = function(a, b) {
        return comparePoints(a.newStart, b.newStart) || comparePoints(a.newEnd, b.newEnd);
    };

    var topLevel = (byParent.get(null) || []).sort(byPosition);
    var line = null;
    var lineEndRow = -1;
    for (var i = 0; i < topLevel.length; i++) {
        var entry = topLevel[i];
        if (line && entry.newStart.row == lineEndRow) {
            line.push(entry.fold);
        } else {
            line = [entry.fold];
            state.lines.push(line);
        }
        lineEndRow = entry.newEnd.row;
        state.ranges.set(entry.fold, {start: entry.newStart, end: entry.newEnd});
    }

    for (var i = 0; i < survivors.length; i++) {
        var entry = survivors[i];
        var children = (byParent.get(entry) || []).sort(byPosition);
        var subFolds = [];
        for (var j = 0; j < children.length; j++) {
            var child = children[j];
            subFolds.push(child.fold);
            state.ranges.set(child.fold, {
                start: consumePoint(child.newStart, entry.newStart),
                end: consumePoint(child.newEnd, entry.newStart)
            });
        }
        state.children.set(entry.fold, subFolds);
    }
    return state;
}

/**
 * Validates the whole edit group against the current document and returns
 * the edits normalized and sorted in application order (by start position;
 * an insertion sorts before a replacement starting at the same point, so
 * applying the group backwards places inserted text before the replacement
 * at a range start and after it at a range end). Throws - without touching
 * anything - on out of bounds positions, inverted ranges, columns splitting
 * a surrogate pair, overlapping deletion ranges, multiple inserts at the
 * same point and inserts inside a deletion range.
 *
 * @param {import("../edit_session").EditSession} session
 * @param {Array} edits
 * @returns {Array}
 */
function $validateFoldEdits(session, edits) {
    if (!Array.isArray(edits))
        throw new TypeError("applyEditsPreservingFolds expects an array of edits");
    var doc = session.doc;
    var lineCount = doc.getLength();
    var prepared = [];
    for (var i = 0; i < edits.length; i++) {
        var edit = edits[i];
        if (!edit || typeof edit != "object")
            throw new TypeError("edit at index " + i + " must be an object with range and text");
        var range = edit.range;
        if (!range || !range.start || !range.end)
            throw new TypeError("edit at index " + i + " must have a range with start and end");
        if (typeof edit.text != "string")
            throw new TypeError("edit at index " + i + " must have a string text");
        var start = checkPosition(doc, range.start, lineCount, i);
        var end = checkPosition(doc, range.end, lineCount, i);
        if (comparePoints(start, end) > 0)
            throw new Error("edit at index " + i + " has an inverted range");
        var isEmpty = comparePoints(start, end) == 0;
        var noop = isEmpty
            ? edit.text.length == 0
            : edit.text == doc.getTextRange({start: start, end: end});
        prepared.push({
            range: new Range(start.row, start.column, end.row, end.column),
            start: start,
            end: end,
            text: edit.text,
            isEmpty: isEmpty,
            noop: noop
        });
    }

    var sorted = prepared.slice().sort(function(a, b) {
        return comparePoints(a.start, b.start) || comparePoints(a.end, b.end);
    });
    for (var i = 1; i < sorted.length; i++) {
        var prev = sorted[i - 1], curr = sorted[i];
        if (prev.isEmpty && curr.isEmpty && comparePoints(prev.start, curr.start) == 0) {
            throw new Error("multiple edits insert at the same point (row "
                + curr.start.row + ", column " + curr.start.column + ")");
        }
        if (!prev.isEmpty && comparePoints(prev.end, curr.start) > 0) {
            if (curr.isEmpty) {
                throw new Error("insert at (row " + curr.start.row + ", column "
                    + curr.start.column + ") lies inside a deletion range");
            }
            throw new Error("deletion ranges overlap");
        }
    }

    prepared.sort(function(a, b) {
        return comparePoints(a.start, b.start) || ((a.isEmpty ? 0 : 1) - (b.isEmpty ? 0 : 1));
    });
    return prepared;
}

/**
 * @param {import("../document").Document} doc
 * @param {Point} pos
 * @param {number} lineCount
 * @param {number} index
 * @returns {Point}
 */
function checkPosition(doc, pos, lineCount, index) {
    var row = pos.row, column = pos.column;
    if (!Number.isInteger(row) || !Number.isInteger(column))
        throw new Error("edit at index " + index + " has a non-integer position");
    if (row < 0 || row >= lineCount)
        throw new Error("edit at index " + index + " row " + row + " is out of bounds");
    var line = doc.getLine(row);
    if (column < 0 || column > line.length)
        throw new Error("edit at index " + index + " column " + column
            + " is out of bounds for row " + row);
    if (column > 0 && column < line.length) {
        var lead = line.charCodeAt(column - 1);
        var trail = line.charCodeAt(column);
        if (lead >= 0xD800 && lead <= 0xDBFF && trail >= 0xDC00 && trail <= 0xDFFF) {
            throw new Error("edit at index " + index + " column " + column
                + " splits a surrogate pair on row " + row);
        }
    }
    return {row: row, column: column};
}

exports.FoldEdits = FoldEdits;
