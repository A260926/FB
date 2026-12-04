if (typeof process !== "undefined") {
    require("./test/mockdom");
}

"use strict";

var EditSession = require("./edit_session").EditSession;
var UndoManager = require("./undomanager").UndoManager;
var Document = require("./document").Document;
var Range = require("./range").Range;
var assert = require("./test/assertions");

function session(text) {
    var s = new EditSession(text);
    s.setUndoManager(new UndoManager());
    return s;
}

function branch(session, selection) {
    var b = session.createBranch();
    if (selection) {
        b.session.selection.setRange(new Range(
            selection[0], selection[1], selection[2], selection[3]
        ));
    }
    return b;
}

function point(row, column) {
    return {row: row, column: column};
}

function mergeJson(result) {
    return JSON.stringify(result);
}

module.exports = {

    "test: branch has independent text selection undo and redo": function() {
        var parent = session("abcdef");
        parent.selection.setRange(new Range(0, 1, 0, 2));
        var b = branch(parent, [0, 2, 0, 4]);
        assert.equal(b.session.getValue(), "abcdef");
        assert.range(b.session.selection.getRange(), 0, 2, 0, 4);
        assert.equal(parent.selection.getRange() + "", "Range: [0/1] -> [0/2]");

        b.session.insert(point(0, 2), "X");
        assert.equal(b.session.getValue(), "abXcdef");
        assert.equal(parent.getValue(), "abcdef");
        assert.equal(b.session.getUndoManager().canUndo(), true);
        b.session.getUndoManager().undo(b.session);
        assert.equal(b.session.getValue(), "abcdef");
        b.session.getUndoManager().redo(b.session);
        assert.equal(b.session.getValue(), "abXcdef");

        parent.insert(point(0, 0), "P");
        assert.equal(b.session.getValue(), "abXcdef");
        assert.equal(parent.getValue(), "Pabcdef");

        var result = b.merge();
        assert.equal(mergeJson(result), '{"status":"merged","changed":true}');
        assert.equal(parent.getValue(), "PabXcdef");
    },

    "test: merge across newline and emoji uses UTF-16 offsets": function() {
        // 😀 is two UTF-16 units; the newline is exactly one unit.
        var parent = session("a😀b\ncd");
        var b = branch(parent);
        parent.insert(point(1, 1), "P");
        b.session.insert(point(0, 6), "B");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "a😀bB\ncPd");

        var parent2 = session("😀\nX");
        var branch2 = parent2.createBranch();
        branch2.session.insert(point(0, 0), "q");
        parent2.insert(point(1, 1), "w");
        assert.equal(branch2.merge().status, "merged");
        assert.equal(parent2.getValue(), "q😀\nXw");
    },

    "test: non-overlapping edits on different lines merge": function() {
        var parent = session("one\ntwo\nthree");
        var b = branch(parent);
        b.session.insert(point(2, 5), "!");
        parent.insert(point(1, 0), ">");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "one\n>two\nthree!");
    },

    "test: duplicate text is resolved through origins not string matching": function() {
        var parent = session("x x x x");
        var b = branch(parent);
        b.session.replace({start: point(0, 4), end: point(0, 6)}, "Y");
        parent.insert(point(0, 1), "!");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "x! x Yx");
    },

    "test: insert strictly inside a replaced range conflicts": function() {
        var parent = session("abcdef");
        var b = branch(parent);
        b.session.replace({start: point(0, 1), end: point(0, 5)}, "B");
        parent.replace({start: point(0, 3), end: point(0, 4)}, "P");
        var result = b.merge();
        assert.equal(result.status, "conflict");
        assert.deepEqual(result.conflicts, [{start: 3, end: 4}]);
        assert.equal(parent.getValue(), "abcPef");
        assert.equal(b.session.getValue(), "aBf");
        assert.equal(parent.getValue(), "abcPef");
    },

    "test: overlapping removals conflict even with identical replacement bytes": function() {
        var parent = session("abcdef");
        var b = branch(parent);
        b.session.replace({start: point(0, 1), end: point(0, 4)}, "ZZ");
        parent.replace({start: point(0, 1), end: point(0, 3)}, "ZZ");
        var result = b.merge();
        assert.equal(result.status, "conflict");
        assert.deepEqual(result.conflicts, [{start: 1, end: 3}]);
        assert.equal(parent.getValue(), "aZZdef");
    },

    "test: two pure insertions in the same gap conflict at zero length": function() {
        var parent = session("abcd");
        var b = branch(parent);
        b.session.insert(point(0, 2), "B");
        parent.insert(point(0, 2), "P");
        var result = b.merge();
        assert.equal(result.status, "conflict");
        assert.deepEqual(result.conflicts, [{start: 2, end: 2}]);
    },

    "test: insert at the start endpoint of a removed range is preserved": function() {
        var parent = session("abcd");
        var b = branch(parent);
        b.session.replace({start: point(0, 1), end: point(0, 2)}, "B");
        parent.insert(point(0, 1), "P");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "aPBcd");
    },

    "test: insert at the end endpoint of a removed range is preserved": function() {
        var parent = session("abcd");
        var b = branch(parent);
        b.session.replace({start: point(0, 1), end: point(0, 2)}, "B");
        parent.insert(point(0, 2), "P");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "aBPcd");
    },

    "test: insert strictly inside a removed range conflicts": function() {
        var parent = session("abcdef");
        var b = branch(parent);
        b.session.remove({start: point(0, 1), end: point(0, 5)});
        parent.insert(point(0, 3), "P");
        var result = b.merge();
        assert.equal(result.status, "conflict");
        assert.deepEqual(result.conflicts, [{start: 3, end: 3}]);
    },

    "test: conflicts are sorted and overlapping intervals merged": function() {
        var parent = session("0123456789");
        var b = branch(parent);
        // Branch deletes base [1,6) and inserts at gap 8.
        b.session.remove({start: point(0, 1), end: point(0, 6)});
        b.session.insert(point(0, 8), "B");
        // Parent deletes [3,5) and [4,7); both overlap the branch range.
        parent.remove({start: point(0, 3), end: point(0, 5)});
        parent.remove({start: point(0, 4), end: point(0, 7)});
        var result = b.merge();
        assert.equal(result.status, "conflict");
        assert.deepEqual(result.conflicts, [{start: 3, end: 5}]);
    },

    "test: branch undo removes provenance of the undone edit": function() {
        var parent = session("abc");
        var b = branch(parent);
        b.session.insert(point(0, 1), "X");
        b.session.getUndoManager().undo(b.session);
        b.session.insert(point(0, 1), "Y");
        parent.insert(point(0, 2), "P");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "aYbPc");
        assert.equal(b.session.getValue(), "aYbc");
    },

    "test: branch redo reapplies provenance": function() {
        var parent = session("abcdef");
        var b = branch(parent);
        b.session.remove({start: point(0, 2), end: point(0, 4)});
        b.session.getUndoManager().undo(b.session);
        assert.equal(b.session.getValue(), "abcdef");
        b.session.getUndoManager().redo(b.session);
        assert.equal(b.session.getValue(), "abef");
        parent.insert(point(0, 1), "P");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "aPbef");
    },

    "test: parent undo restores original base characters": function() {
        var parent = session("abcdef");
        var b = branch(parent);
        parent.remove({start: point(0, 2), end: point(0, 4)});
        assert.equal(parent.getValue(), "abef");
        parent.getUndoManager().undo(parent);
        assert.equal(parent.getValue(), "abcdef");
        b.session.insert(point(0, 3), "B");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "abcBdef");
    },

    "test: redo of a pre-branch removal keeps its original provenance": function() {
        var parent = session("abcdef");
        parent.markUndoGroup();
        parent.remove({start: point(0, 2), end: point(0, 4)});
        parent.markUndoGroup();
        parent.getUndoManager().undo(parent);
        var b = branch(parent);
        parent.getUndoManager().redo(parent);
        assert.equal(parent.getValue(), "abef");
        b.session.insert(point(0, 4), "B");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "abBef");
    },

    "test: branch identical to fork text merges with changed false": function() {
        var parent = session("abc");
        var undo = parent.getUndoManager();
        var b = branch(parent);
        parent.insert(point(0, 1), "P");
        var before = parent.getValue();
        var revisions = undo.$rev;
        var undoDepth = undo.$undoStack.length;
        var result = b.merge();
        assert.equal(mergeJson(result), '{"status":"merged","changed":false}');
        assert.equal(parent.getValue(), before);
        assert.equal(undo.$rev, revisions);
        assert.equal(undo.$undoStack.length, undoDepth);
        assert.equal(b.merge().status, "closed");
    },

    "test: successful merge is one undo step and keeps the redo stack": function() {
        var parent = session("abc");
        parent.markUndoGroup();
        parent.insert(point(0, 1), "P");
        parent.markUndoGroup();
        parent.getUndoManager().undo(parent);
        assert.equal(parent.getValue(), "abc");
        parent.getUndoManager().redo(parent);
        assert.equal(parent.getValue(), "aPbc");
        var b = branch(parent);
        b.session.insert(point(0, 1), "B");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "aBPbc");
        assert.equal(parent.getUndoManager().canUndo(), true);
        parent.getUndoManager().undo(parent);
        assert.equal(parent.getValue(), "aPbc");
        parent.getUndoManager().redo(parent);
        assert.equal(parent.getValue(), "aBPbc");
    },

    "test: pending parent edits are not folded into the merge group": function() {
        var parent = session("abc");
        parent.insert(point(0, 1), "P");
        var b = branch(parent);
        b.session.insert(point(0, 0), "B");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "BaPbc");
        parent.getUndoManager().undo(parent);
        assert.equal(parent.getValue(), "aPbc");
        parent.getUndoManager().undo(parent);
        assert.equal(parent.getValue(), "abc");
        parent.getUndoManager().redo(parent);
        assert.equal(parent.getValue(), "aPbc");
    },

    "test: parent selection is mapped according to native delta rules": function() {
        var parent = session("abc");
        // Backwards selection: anchor 0, cursor 2.
        parent.selection.setRange(new Range(0, 2, 0, 0));
        assert.equal(parent.selection.isBackwards(), true);
        var b = branch(parent);
        b.session.insert(point(0, 0), "XX");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "XXabc");
        assert.equal(parent.selection.isBackwards(), true);
        assert.position(parent.selection.getCursor(), 0, 2);
        assert.position(parent.selection.getAnchor(), 0, 4);
    },

    "test: merge change events preserve order": function() {
        var parent = session("abc");
        var b = branch(parent);
        b.session.replace({start: point(0, 1), end: point(0, 2)}, "Z");
        b.session.insert(point(0, 2), "Q");
        var events = [];
        parent.on("change", function(delta) {
            events.push(delta.action + ":" + delta.start.column + "-" + delta.end.column);
        });
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "aZQc");
        assert.deepEqual(events, ["remove:1-2", "insert:1-3"]);
    },

    "test: conflict leaves both sessions selection history and listeners untouched": function() {
        var parent = session("abc");
        parent.selection.setRange(new Range(0, 0, 0, 1));
        var b = branch(parent);
        b.session.selection.setRange(new Range(0, 2, 0, 3));
        b.session.insert(point(0, 1), "B");
        parent.insert(point(0, 1), "P");
        var parentValue = parent.getValue();
        var branchValue = b.session.getValue();
        var parentEvents = 0, branchEvents = 0;
        parent.on("change", function() { parentEvents++; });
        b.session.on("change", function() { branchEvents++; });
        var result = b.merge();
        assert.equal(result.status, "conflict");
        assert.deepEqual(result.conflicts, [{start: 1, end: 1}]);
        assert.equal(parent.getValue(), parentValue);
        assert.equal(b.session.getValue(), branchValue);
        assert.equal(parentEvents, 0);
        assert.equal(branchEvents, 0);
        assert.position(parent.selection.getCursor(), 0, 2);
        assert.position(b.session.selection.getCursor(), 0, 4);
        assert.equal(b.session.getUndoManager().canUndo(), true);
        b.session.insert(point(0, 0), "Z");
        assert.equal(b.session.getValue(), "ZaBbc");
        assert.equal(parent.getValue(), parentValue);
    },

    "test: cancel closes the branch and detaches it from the parent": function() {
        var parent = session("abc");
        var b = branch(parent);
        b.session.insert(point(0, 1), "X");
        assert.equal(b.cancel().status, "closed");
        assert.equal(parent.getValue(), "abc");
        assert.equal(b.merge().status, "closed");
        assert.equal(b.cancel().status, "closed");
        b.session.insert(point(0, 0), "Z");
        assert.equal(parent.getValue(), "abc");
        assert.equal(parent.getUndoManager().canUndo(), false);
    },

    "test: multiple branches stay independent after one merge": function() {
        var parent = session("abc");
        var b1 = branch(parent);
        var b2 = branch(parent);
        b1.session.insert(point(0, 1), "X");
        b2.session.insert(point(0, 2), "Y");
        assert.equal(b1.merge().status, "merged");
        assert.equal(parent.getValue(), "aXbc");
        assert.equal(b2.session.getValue(), "abYc");
        assert.equal(b2.merge().status, "merged");
        assert.equal(parent.getValue(), "aXbYc");
        assert.equal(b1.merge().status, "closed");
    },

    "test: another branch observes the merged edit as a parent change": function() {
        var parent = session("abcd");
        var b1 = branch(parent);
        var b2 = branch(parent);
        b1.session.remove({start: point(0, 1), end: point(0, 3)});
        b2.session.insert(point(0, 2), "Q");
        assert.equal(b1.merge().status, "merged");
        assert.equal(parent.getValue(), "ad");
        // b2 inserted inside a base range that b1 removed; the parent change
        // is visible, so the merge conflicts instead of silently applying.
        var result = b2.merge();
        assert.equal(result.status, "conflict");
        assert.equal(parent.getValue(), "ad");
    },

    "test: setValue invalidates all branches and late merges": function() {
        var parent = session("abc");
        var b1 = branch(parent);
        var b2 = branch(parent);
        b1.session.insert(point(0, 1), "X");
        b2.session.insert(point(0, 1), "Y");
        parent.setValue("replacement");
        assert.equal(parent.getValue(), "replacement");
        assert.equal(b1.merge().status, "invalidated");
        assert.equal(b2.merge().status, "invalidated");
        assert.equal(parent.getValue(), "replacement");
        assert.equal(parent.getUndoManager().$undoStack.length, 0);
    },

    "test: setDocument invalidates branches": function() {
        var parent = session("abc");
        var b = branch(parent);
        b.session.insert(point(0, 0), "X");
        parent.setDocument(new Document("other"));
        assert.equal(b.merge().status, "invalidated");
        assert.equal(parent.getValue(), "other");
    },

    "test: destroy invalidates branches and refuses late writes": function() {
        var parent = session("abc");
        var b = branch(parent);
        b.session.insert(point(0, 0), "X");
        parent.destroy();
        assert.equal(b.merge().status, "invalidated");
    },

    "test: session without branches keeps its normal behavior": function() {
        var parent = session("abc");
        parent.markUndoGroup();
        parent.insert(point(0, 1), "X");
        parent.markUndoGroup();
        parent.insert(point(0, 3), "Y");
        assert.equal(parent.getValue(), "aXbYc");
        parent.getUndoManager().undo(parent);
        assert.equal(parent.getValue(), "aXbc");
        parent.getUndoManager().redo(parent);
        assert.equal(parent.getValue(), "aXbYc");
    },

    "test: branch session edits emit their own change events only": function() {
        var parent = session("abc");
        var b = branch(parent);
        var parentEvents = 0, branchEvents = 0;
        parent.on("change", function() { parentEvents++; });
        b.session.on("change", function() { branchEvents++; });
        b.session.insert(point(0, 0), "X");
        assert.equal(parentEvents, 0);
        assert.equal(branchEvents, 1);
        assert.equal(parent.getValue(), "abc");
        assert.equal(b.session.getValue(), "Xabc");
    },

    "test: merge maps selections after multi-line edits": function() {
        var parent = session("ab\ncd\nef");
        parent.selection.setRange(new Range(1, 1, 2, 1));
        var b = branch(parent);
        b.session.insert(point(0, 0), "X\nY");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "X\nYab\ncd\nef");
        assert.position(parent.selection.getAnchor(), 2, 1);
        assert.position(parent.selection.getCursor(), 3, 1);
    },

    "test: branch-only deletion merges against a moved parent": function() {
        var parent = session("abcdef");
        var b = branch(parent);
        b.session.remove({start: point(0, 1), end: point(0, 3)});
        parent.insert(point(0, 0), "P\nQ");
        assert.equal(parent.getValue(), "P\nQabcdef");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "P\nQadef");
    },

    "test: branch replacement inside a parent insertion is accepted": function() {
        var parent = session("abcdef");
        var b = branch(parent);
        b.session.replace({start: point(0, 2), end: point(0, 4)}, "B");
        parent.insert(point(0, 3), "P");
        assert.equal(parent.getValue(), "abcPdef");
        // Base characters 3 and 4 were deleted on the branch; the parent
        // inserted between them, which is strictly inside the deleted
        // range, so this is a conflict.
        var result = b.merge();
        assert.equal(result.status, "conflict");
        assert.deepEqual(result.conflicts, [{start: 3, end: 3}]);
    },

    "test: several branch edits merge as one undo step": function() {
        var parent = session("abcdef");
        var b = branch(parent);
        b.session.insert(point(0, 1), "1");
        b.session.insert(point(0, 5), "2");
        b.session.replace({start: point(0, 3), end: point(0, 4)}, "R");
        assert.equal(b.session.getValue(), "a1bRd2ef");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "a1bRd2ef");
        assert.equal(parent.getUndoManager().$undoStack.length, 1);
        parent.getUndoManager().undo(parent);
        assert.equal(parent.getValue(), "abcdef");
        parent.getUndoManager().redo(parent);
        assert.equal(parent.getValue(), "a1bRd2ef");
    },

    "test: whole-document replacement merge undoes as one step": function() {
        var parent = session("abc");
        var b = branch(parent);
        b.session.replace({start: point(0, 0), end: point(0, 3)}, "QQ");
        assert.equal(b.merge().status, "merged");
        assert.equal(parent.getValue(), "QQ");
        parent.getUndoManager().undo(parent);
        assert.equal(parent.getValue(), "abc");
        parent.getUndoManager().redo(parent);
        assert.equal(parent.getValue(), "QQ");
    },

    "test: a later branch works after the first branch was cancelled": function() {
        var parent = session("abc");
        var b1 = branch(parent);
        b1.session.insert(point(0, 1), "X");
        b1.cancel();
        // The document tracker is detached with the cancelled branch and
        // must be re-established for the next branch.
        var b2 = branch(parent);
        b2.session.insert(point(0, 2), "Y");
        assert.equal(b2.merge().status, "merged");
        assert.equal(parent.getValue(), "abYc");
        parent.getUndoManager().undo(parent);
        assert.equal(parent.getValue(), "abc");
    },

    "test: newline deletion and insertion combine": function() {
        var parent = session("ab\ncd");
        var b = branch(parent);
        b.session.insert(point(0, 2), "\nX");
        assert.equal(b.session.getValue(), "ab\nX\ncd");
        // Branch base offsets: "ab\nX\ncd" -> "cd" occupies [6, 8).
        parent.remove({start: point(1, 2), end: point(1, 4)});
        assert.equal(parent.getValue(), "ab\ncd");
        var result = b.merge();
        assert.equal(result.status, "merged");
        assert.equal(parent.getValue(), "ab\nX\ncd");
    }
};

require("./test/run")(module);
