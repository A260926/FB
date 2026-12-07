const test = require('node:test');
const assert = require('node:assert/strict');
const {EditSession} = require('../src/edit_session');
const {Range} = require('../src/range');
const {UndoManager} = require('../src/undomanager');

function makeSession(text) {
    const s = new EditSession(text);
    s.setUndoManager(new UndoManager());
    return s;
}

function restorePoint(p, anchor) {
    if (p.row == 0) p.column += anchor.column;
    p.row += anchor.row;
}

// serializes the fold tree (absolute ranges + nesting) for comparison
function serializeFolds(s) {
    return s.getAllFolds().map(f => serializeFold(f, null));
}
function serializeFold(fold, parentStart) {
    const abs = fold.range.clone();
    if (parentStart) {
        restorePoint(abs.start, parentStart);
        restorePoint(abs.end, parentStart);
    }
    return {
        ph: fold.placeholder,
        start: [abs.start.row, abs.start.column],
        end: [abs.end.row, abs.end.column],
        subs: fold.subFolds.map(sf => serializeFold(sf, abs.start))
    };
}

test('spec example: nested folds survive an edit strictly inside the child', () => {
    const s = makeSession('head\n{\n abc\n def\n}\ntail');
    const child = s.addFold('child', new Range(2, 1, 3, 1));
    const outer = s.addFold('body', new Range(1, 1, 4, 0));
    const anchor = s.doc.createAnchor(4, 0);
    try {
        s.applyEditsPreservingFolds([{range: new Range(2, 2, 2, 3), text: 'X\nY'}]);
        assert.equal(s.getValue(), 'head\n{\n aX\nYc\n def\n}\ntail');
        // both folds keep their objects and placeholders, ends move down one row
        assert.equal(s.getAllFolds().length, 1);
        assert.equal(s.getAllFolds()[0], outer);
        assert.equal(outer.placeholder, 'body');
        assert.deepEqual(outer.start, {row: 1, column: 1});
        assert.deepEqual(outer.end, {row: 5, column: 0});
        assert.equal(outer.subFolds[0], child);
        assert.equal(child.placeholder, 'child');
        // child range is stored relative to the parent but maps to the
        // correct document position
        assert.deepEqual(child.start, {row: 1, column: 1});
        assert.deepEqual(child.end, {row: 3, column: 1});
        const abs = child.range.clone();
        outer.restoreRange(abs);
        assert.deepEqual(abs.start, {row: 2, column: 1});
        assert.deepEqual(abs.end, {row: 4, column: 1});
        // the real document anchor followed the real deltas
        assert.deepEqual(anchor.getPosition(), {row: 5, column: 0});
        // fold line display text and screen conversions are consistent
        const foldLine = s.getFoldLine(1);
        assert.equal(s.getFoldDisplayLine(foldLine), '{body}');
        assert.deepEqual(s.documentToScreenPosition(5, 0), {row: 1, column: 5});
        assert.deepEqual(s.screenToDocumentPosition(1, 5), {row: 5, column: 0});
        // expanding the parent reveals the child at the right document range
        s.expandFold(outer);
        assert.equal(s.getAllFolds()[0], child);
        assert.deepEqual(child.start, {row: 2, column: 1});
        assert.deepEqual(child.end, {row: 4, column: 1});
        console.log('FOLD_EDITS_NESTED_OK');
    } finally { anchor.detach(); s.destroy(); }
});

test('out-of-order multi-line edits: order of the edits array does not matter', () => {
    const text = 'l0\nl1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9';
    const edits = [
        {range: new Range(0, 1, 0, 1), text: 'pre\n'},
        {range: new Range(2, 0, 2, 2), text: 'M'},
        {range: new Range(7, 0, 7, 2), text: 'Q\nR'}
    ];
    const expectedText = 'lpre\n0\nl1\nM\nl3\nl4\nl5\nl6\nQ\nR\nl8\nl9';
    const results = [];
    for (const order of [[0, 1, 2], [2, 1, 0], [1, 2, 0]]) {
        const s = makeSession(text);
        const f1 = s.addFold('f1', new Range(1, 0, 3, 1));
        const f2 = s.addFold('f2', new Range(6, 0, 8, 1));
        const a1 = s.doc.createAnchor(0, 1);
        const a2 = s.doc.createAnchor(4, 0);
        const a3 = s.doc.createAnchor(9, 2);
        try {
            s.applyEditsPreservingFolds(order.map(i => edits[i]));
            assert.equal(s.getValue(), expectedText);
            assert.equal(s.getAllFolds()[0], f1);
            assert.equal(s.getAllFolds()[1], f2);
            assert.deepEqual(f1.start, {row: 2, column: 0});
            assert.deepEqual(f1.end, {row: 4, column: 1});
            assert.deepEqual(f2.start, {row: 7, column: 0});
            assert.deepEqual(f2.end, {row: 10, column: 1});
            assert.deepEqual(a1.getPosition(), {row: 1, column: 0});
            assert.deepEqual(a2.getPosition(), {row: 5, column: 0});
            assert.deepEqual(a3.getPosition(), {row: 11, column: 2});
            results.push(serializeFolds(s));
        } finally { a1.detach(); a2.detach(); a3.detach(); s.destroy(); }
    }
    assert.deepEqual(results[1], results[0]);
    assert.deepEqual(results[2], results[0]);
    console.log('FOLD_EDITS_UNORDERED_OK');
});

test('insert exactly at fold start shifts the whole fold, at fold end does not expand', () => {
    const s1 = makeSession('head\n{\n abc\n def\n}\ntail');
    const f1 = s1.addFold('body', new Range(1, 1, 4, 0));
    try {
        s1.applyEditsPreservingFolds([{range: new Range(1, 1, 1, 1), text: 'XX'}]);
        assert.equal(s1.getLine(1), '{XX');
        assert.equal(s1.getAllFolds()[0], f1);
        assert.deepEqual(f1.start, {row: 1, column: 3});
        assert.deepEqual(f1.end, {row: 4, column: 0});
    } finally { s1.destroy(); }

    const s2 = makeSession('head\n{\n abc\n def\n}\ntail');
    const f2 = s2.addFold('body', new Range(1, 1, 4, 0));
    try {
        s2.applyEditsPreservingFolds([{range: new Range(4, 0, 4, 0), text: 'YY'}]);
        assert.equal(s2.getLine(4), 'YY}');
        assert.equal(s2.getAllFolds()[0], f2);
        assert.deepEqual(f2.start, {row: 1, column: 1});
        assert.deepEqual(f2.end, {row: 4, column: 0});
        console.log('FOLD_EDITS_BOUNDARY_INSERT_OK');
    } finally { s2.destroy(); }
});

test('insert at replace start goes before, at replace end goes after', () => {
    const results = [];
    for (const edits of [
        [
            {range: new Range(1, 1, 1, 3), text: 'R'},
            {range: new Range(1, 1, 1, 1), text: 'L'},
            {range: new Range(1, 3, 1, 3), text: 'T'}
        ],
        [
            {range: new Range(1, 3, 1, 3), text: 'T'},
            {range: new Range(1, 1, 1, 1), text: 'L'},
            {range: new Range(1, 1, 1, 3), text: 'R'}
        ]
    ]) {
        const s = makeSession('foo\nabcd\nbar');
        try {
            s.applyEditsPreservingFolds(edits);
            results.push(s.getValue());
        } finally { s.destroy(); }
    }
    assert.equal(results[0], 'foo\naLRTd\nbar');
    assert.equal(results[1], results[0]);
    console.log('FOLD_EDITS_INSERT_ORDER_OK');
});

test('touching non-empty ranges are allowed, touching deletions keep folds', () => {
    const s = makeSession('abcdef');
    try {
        s.applyEditsPreservingFolds([
            {range: new Range(0, 2, 0, 4), text: 'X'},
            {range: new Range(0, 0, 0, 2), text: 'Y'}
        ]);
        assert.equal(s.getValue(), 'YXef');
    } finally { s.destroy(); }

    // deletion starting exactly at the fold end leaves the fold alone
    const s2 = makeSession('abcdef');
    const f2 = s2.addFold('..', new Range(0, 1, 0, 3));
    try {
        s2.applyEditsPreservingFolds([{range: new Range(0, 3, 0, 5), text: 'X'}]);
        assert.equal(s2.getValue(), 'abcXf');
        assert.equal(s2.getAllFolds()[0], f2);
        assert.deepEqual(f2.start, {row: 0, column: 1});
        assert.deepEqual(f2.end, {row: 0, column: 3});
    } finally { s2.destroy(); }

    // deletion ending exactly at the fold start shifts the fold left
    const s3 = makeSession('abcdef');
    const f3 = s3.addFold('..', new Range(0, 2, 0, 4));
    try {
        s3.applyEditsPreservingFolds([{range: new Range(0, 0, 0, 2), text: ''}]);
        assert.equal(s3.getValue(), 'cdef');
        assert.equal(s3.getAllFolds()[0], f3);
        assert.deepEqual(f3.start, {row: 0, column: 0});
        assert.deepEqual(f3.end, {row: 0, column: 2});
        console.log('FOLD_EDITS_TOUCHING_OK');
    } finally { s3.destroy(); }
});

test('columns splitting a surrogate pair are rejected', () => {
    const s = makeSession('a😀b\nx');
    try {
        assert.throws(() => s.applyEditsPreservingFolds([
            {range: new Range(0, 2, 0, 2), text: 'i'}
        ]), /surrogate pair/);
        assert.throws(() => s.applyEditsPreservingFolds([
            {range: new Range(0, 0, 0, 2), text: ''}
        ]), /surrogate pair/);
        assert.equal(s.getValue(), 'a😀b\nx');
        // columns around the pair are fine
        s.applyEditsPreservingFolds([{range: new Range(0, 1, 0, 3), text: 'Z'}]);
        assert.equal(s.getValue(), 'aZb\nx');
        console.log('FOLD_EDITS_SURROGATE_OK');
    } finally { s.destroy(); }
});

test('invalid groups are rejected as a whole without touching anything', () => {
    const text = 'head\n{\n abc\n def\n}\ntail';
    const cases = [
        {name: 'row out of bounds', edits: [{range: new Range(99, 0, 99, 1), text: 'x'}]},
        {name: 'column out of bounds', edits: [{range: new Range(0, 0, 0, 99), text: 'x'}]},
        {name: 'negative row', edits: [{range: new Range(-1, 0, 0, 1), text: 'x'}]},
        {name: 'inverted range', edits: [{range: new Range(2, 2, 1, 1), text: 'x'}]},
        {name: 'overlapping deletions', edits: [
            {range: new Range(1, 0, 3, 0), text: ''},
            {range: new Range(2, 0, 4, 0), text: ''}
        ]},
        {name: 'two inserts at the same point', edits: [
            {range: new Range(1, 1, 1, 1), text: 'a'},
            {range: new Range(1, 1, 1, 1), text: 'b'}
        ]},
        {name: 'insert inside a deletion', edits: [
            {range: new Range(1, 0, 3, 0), text: ''},
            {range: new Range(2, 1, 2, 1), text: 'a'}
        ]}
    ];
    for (const c of cases) {
        const s = makeSession(text);
        const child = s.addFold('child', new Range(2, 1, 3, 1));
        const outer = s.addFold('body', new Range(1, 1, 4, 0));
        const anchor = s.doc.createAnchor(4, 0);
        const um = s.getUndoManager();
        // create a redoable step to prove the redo stack survives the throw
        s.insert({row: 0, column: 0}, 'q');
        um.undo();
        const undoDepth = um.$undoStack.length;
        try {
            assert.throws(() => s.applyEditsPreservingFolds(c.edits), Error, c.name);
            assert.equal(s.getValue(), text, c.name);
            assert.equal(s.getAllFolds()[0], outer, c.name);
            assert.equal(outer.subFolds[0], child, c.name);
            assert.deepEqual(outer.start, {row: 1, column: 1}, c.name);
            assert.deepEqual(outer.end, {row: 4, column: 0}, c.name);
            assert.deepEqual(anchor.getPosition(), {row: 4, column: 0}, c.name);
            assert.equal(um.$undoStack.length, undoDepth, c.name);
            assert.equal(um.canRedo(), true, c.name);
        } finally { anchor.detach(); s.destroy(); }
    }
    console.log('FOLD_EDITS_REJECTION_OK');
});

test('broken parent expands, surviving children are promoted', () => {
    // parent dies, child becomes top level
    const s = makeSession('head\n{\n abc\n def\n}\ntail');
    const child = s.addFold('child', new Range(2, 1, 3, 1));
    const outer = s.addFold('body', new Range(1, 1, 4, 0));
    try {
        s.applyEditsPreservingFolds([{range: new Range(1, 0, 2, 0), text: ''}]);
        assert.equal(s.getValue(), 'head\n abc\n def\n}\ntail');
        assert.equal(s.getAllFolds().length, 1);
        assert.equal(s.getAllFolds()[0], child);
        assert.equal(child.placeholder, 'child');
        assert.deepEqual(child.start, {row: 1, column: 1});
        assert.deepEqual(child.end, {row: 2, column: 1});
        assert.equal(s.getFoldDisplayLine(s.getFoldLine(1)), ' childdef');
    } finally { s.destroy(); }

    // middle fold dies, grandchild is promoted to the surviving grandparent
    const s2 = makeSession('0\n1\n2\n3\n4\n5');
    const c = s2.addFold('c', new Range(2, 0, 3, 1));
    s2.addFold('mid', new Range(1, 0, 4, 1));
    const top = s2.addFold('top', new Range(0, 0, 5, 1));
    try {
        s2.applyEditsPreservingFolds([{range: new Range(1, 0, 2, 0), text: ''}]);
        assert.equal(s2.getValue(), '0\n2\n3\n4\n5');
        assert.equal(s2.getAllFolds().length, 1);
        assert.equal(s2.getAllFolds()[0], top);
        assert.deepEqual(top.start, {row: 0, column: 0});
        assert.deepEqual(top.end, {row: 4, column: 1});
        assert.equal(top.subFolds.length, 1);
        assert.equal(top.subFolds[0], c);
        // c moved from (2,0)-(3,1) to (1,0)-(2,1), stored relative to top
        assert.deepEqual(c.start, {row: 1, column: 0});
        assert.deepEqual(c.end, {row: 2, column: 1});
        const abs = c.range.clone();
        top.restoreRange(abs);
        assert.deepEqual(abs.start, {row: 1, column: 0});
        assert.deepEqual(abs.end, {row: 2, column: 1});
        console.log('FOLD_EDITS_PROMOTION_OK');
    } finally { s2.destroy(); }
});

test('one undo step restores text, fold objects and nesting; redo reapplies', () => {
    const s = makeSession('head\n{\n abc\n def\n}\ntail');
    const child = s.addFold('child', new Range(2, 1, 3, 1));
    const outer = s.addFold('body', new Range(1, 1, 4, 0));
    const um = s.getUndoManager();
    const depthBefore = um.$undoStack.length;
    try {
        s.applyEditsPreservingFolds([
            {range: new Range(2, 2, 2, 3), text: 'X\nY'},
            {range: new Range(0, 0, 0, 0), text: '//'}
        ]);
        const newText = s.getValue();
        assert.equal(newText, '//head\n{\n aX\nYc\n def\n}\ntail');
        assert.equal(um.$undoStack.length, depthBefore + 1);
        assert.deepEqual(outer.end, {row: 5, column: 0});

        um.undo();
        assert.equal(s.getValue(), 'head\n{\n abc\n def\n}\ntail');
        assert.equal(s.getAllFolds().length, 1);
        assert.equal(s.getAllFolds()[0], outer);
        assert.deepEqual(outer.start, {row: 1, column: 1});
        assert.deepEqual(outer.end, {row: 4, column: 0});
        assert.equal(outer.subFolds[0], child);
        assert.deepEqual(child.start, {row: 1, column: 1});
        assert.deepEqual(child.end, {row: 2, column: 1});
        assert.equal(s.getFoldDisplayLine(s.getFoldLine(1)), '{body}');

        um.redo();
        assert.equal(s.getValue(), newText);
        assert.equal(s.getAllFolds()[0], outer);
        assert.deepEqual(outer.end, {row: 5, column: 0});
        assert.equal(outer.subFolds[0], child);
        const abs = child.range.clone();
        outer.restoreRange(abs);
        assert.deepEqual(abs.start, {row: 2, column: 1});
        assert.deepEqual(abs.end, {row: 4, column: 1});
        console.log('FOLD_EDITS_UNDO_REDO_OK');
    } finally { s.destroy(); }
});

test('undo restores expanded folds; a new call after undo starts a new branch', () => {
    const s = makeSession('head\n{\n abc\n def\n}\ntail');
    const outer = s.addFold('body', new Range(1, 1, 4, 0));
    const um = s.getUndoManager();
    try {
        // this deletion consumes the fold start, so the fold is expanded
        s.applyEditsPreservingFolds([{range: new Range(1, 1, 2, 0), text: ''}]);
        assert.equal(s.getValue(), 'head\n{ abc\n def\n}\ntail');
        assert.equal(s.getAllFolds().length, 0);

        um.undo();
        assert.equal(s.getValue(), 'head\n{\n abc\n def\n}\ntail');
        assert.equal(s.getAllFolds()[0], outer);
        assert.deepEqual(outer.start, {row: 1, column: 1});
        assert.equal(um.canRedo(), true);

        // a new call after the undo must not resurrect the old branch
        s.applyEditsPreservingFolds([{range: new Range(0, 0, 0, 0), text: '//'}]);
        assert.equal(um.canRedo(), false);
        assert.equal(s.getAllFolds()[0], outer);
        assert.deepEqual(outer.start, {row: 1, column: 1});
        assert.deepEqual(outer.end, {row: 4, column: 0});

        um.undo();
        assert.equal(s.getValue(), 'head\n{\n abc\n def\n}\ntail');
        assert.equal(s.getAllFolds()[0], outer);
        assert.equal(um.canUndo(), false);
        console.log('FOLD_EDITS_UNDO_BRANCH_OK');
    } finally { s.destroy(); }
});

test('empty array and identical-text edits leave history and redo untouched', () => {    const s = makeSession('abc\ndef');
    const um = s.getUndoManager();
    try {
        s.insert({row: 0, column: 0}, 'x');
        um.undo();
        assert.equal(um.canRedo(), true);
        const depth = um.$undoStack.length;

        s.applyEditsPreservingFolds([]);
        assert.equal(um.$undoStack.length, depth);
        assert.equal(um.canRedo(), true);

        // replacement text identical to the covered text
        s.applyEditsPreservingFolds([{range: new Range(0, 0, 0, 1), text: 'a'}]);
        assert.equal(um.$undoStack.length, depth);
        assert.equal(um.canRedo(), true);

        // empty insertion of empty text
        s.applyEditsPreservingFolds([{range: new Range(1, 1, 1, 1), text: ''}]);
        assert.equal(um.$undoStack.length, depth);
        assert.equal(um.canRedo(), true);

        // identical edits mixed with a real one: only the real one applies
        s.applyEditsPreservingFolds([
            {range: new Range(0, 0, 0, 1), text: 'a'},
            {range: new Range(1, 0, 1, 1), text: 'D'}
        ]);
        assert.equal(s.getValue(), 'abc\nDef');
        assert.equal(um.$undoStack.length, depth + 1);

        um.undo();
        assert.equal(s.getValue(), 'abc\ndef');
        um.redo();
        assert.equal(s.getValue(), 'abc\nDef');
        console.log('FOLD_EDITS_NOOP_OK');
    } finally { s.destroy(); }
});

test('three nesting levels: relative sub ranges stay consistent', () => {
    const s = makeSession('0a\n1b\n2c\n3d\n4e\n5f');
    const c = s.addFold('c', new Range(2, 0, 3, 1));
    const mid = s.addFold('mid', new Range(1, 0, 4, 1));
    const top = s.addFold('top', new Range(0, 0, 5, 1));
    try {
        s.applyEditsPreservingFolds([{range: new Range(2, 1, 2, 2), text: 'X\nY'}]);
        assert.equal(s.getValue(), '0a\n1b\n2X\nY\n3d\n4e\n5f');
        assert.equal(s.getAllFolds()[0], top);
        assert.equal(top.subFolds[0], mid);
        assert.equal(mid.subFolds[0], c);
        // absolute: top (0,0)-(6,1), mid (1,0)-(5,1), c (2,0)-(4,1)
        assert.deepEqual(top.end, {row: 6, column: 1});
        assert.deepEqual(mid.start, {row: 1, column: 0});
        assert.deepEqual(mid.end, {row: 5, column: 1});
        assert.deepEqual(c.start, {row: 1, column: 0});
        assert.deepEqual(c.end, {row: 3, column: 1});
        // the relative chain restores the correct document positions
        const abs = c.range.clone();
        mid.restoreRange(abs);
        top.restoreRange(abs);
        assert.deepEqual(abs.start, {row: 2, column: 0});
        assert.deepEqual(abs.end, {row: 4, column: 1});
        // expanding the top level keeps the inner folds correctly positioned
        s.expandFold(top);
        assert.equal(s.getAllFolds()[0], mid);
        assert.deepEqual(mid.start, {row: 1, column: 0});
        assert.deepEqual(mid.end, {row: 5, column: 1});
        assert.equal(mid.subFolds[0], c);
        console.log('FOLD_EDITS_DEEP_NESTING_OK');
    } finally { s.destroy(); }
});

test('each call is one undo step among ordinary edits', () => {
    const s = makeSession('abc');
    const um = s.getUndoManager();
    try {
        s.insert({row: 0, column: 3}, '1');
        s.applyEditsPreservingFolds([{range: new Range(0, 0, 0, 0), text: 'X'}]);
        s.applyEditsPreservingFolds([{range: new Range(0, 5, 0, 5), text: 'Y'}]);
        s.insert({row: 0, column: 6}, '2');
        assert.equal(s.getValue(), 'Xabc1Y2');
        assert.equal(um.$undoStack.length, 4);
        um.undo(); assert.equal(s.getValue(), 'Xabc1Y');
        um.undo(); assert.equal(s.getValue(), 'Xabc1');
        um.undo(); assert.equal(s.getValue(), 'abc1');
        um.undo(); assert.equal(s.getValue(), 'abc');
        um.redo(); assert.equal(s.getValue(), 'abc1');
        um.redo(); assert.equal(s.getValue(), 'Xabc1');
        um.redo(); assert.equal(s.getValue(), 'Xabc1Y');
        um.redo(); assert.equal(s.getValue(), 'Xabc1Y2');
        console.log('FOLD_EDITS_UNDO_GROUPING_OK');
    } finally { s.destroy(); }
});

test('batch edits also work in wrap mode', () => {
    const s = makeSession('head\n{\n abc\n def\n}\ntail');
    s.setUseWrapMode(true);
    s.setWrapLimit(10);
    const outer = s.addFold('body', new Range(1, 1, 4, 0));
    const um = s.getUndoManager();
    try {
        s.applyEditsPreservingFolds([{range: new Range(2, 2, 2, 3), text: 'X\nY'}]);
        assert.equal(s.getAllFolds()[0], outer);
        assert.deepEqual(outer.end, {row: 5, column: 0});
        assert.equal(s.getFoldDisplayLine(s.getFoldLine(1)), '{body}');
        assert.equal(s.$wrapData.length, s.getLength());
        um.undo();
        assert.equal(s.getAllFolds()[0], outer);
        assert.deepEqual(outer.end, {row: 4, column: 0});
        um.redo();
        assert.equal(s.getAllFolds()[0], outer);
        assert.deepEqual(outer.end, {row: 5, column: 0});
        assert.equal(s.$wrapData.length, s.getLength());
        console.log('FOLD_EDITS_WRAP_MODE_OK');
    } finally { s.destroy(); }
});
