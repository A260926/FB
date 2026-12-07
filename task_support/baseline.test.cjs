const test = require('node:test');
const assert = require('node:assert/strict');
const {EditSession} = require('../src/edit_session');
const {Range} = require('../src/range');
test('fold and real document anchor move after a preceding multiline insertion', () => {
    const s = new EditSession('head\n{\n abc\n def\n}\ntail');
    const fold = s.addFold('body', new Range(1, 1, 4, 0));
    const anchor = s.doc.createAnchor(4, 0);
    try {
        s.insert({row: 0, column: 0}, 'prefix\n');
        assert.equal(s.getAllFolds()[0], fold);
        assert.deepEqual(fold.start, {row: 2, column: 1});
        assert.deepEqual(fold.end, anchor.getPosition());
        assert.equal(s.getFoldDisplayLine(s.getFoldLine(2)), '{body}');
        console.log('FOLD_ANCHOR_SHIFT_OK');
    } finally { anchor.detach(); s.destroy(); }
});
test('nested folds are real objects with parent relative ranges', () => {
    const s = new EditSession('head\n{\n abc\n def\n}\ntail');
    const child = s.addFold('child', new Range(2, 1, 3, 1));
    const outer = s.addFold('outer', new Range(1, 1, 4, 0));
    try {
        assert.equal(outer.subFolds[0], child);
        assert.deepEqual(child.start, {row: 1, column: 1});
        const absolute = child.range.clone();
        outer.restoreRange(absolute);
        assert.deepEqual(absolute.start, {row: 2, column: 1});
        s.expandFold(outer);
        assert.equal(s.getAllFolds()[0], child);
        assert.deepEqual(child.start, {row: 2, column: 1});
        console.log('NESTED_FOLD_IDENTITY_OK');
    } finally { s.destroy(); }
});
test('ordinary replace currently unfolds intersecting hidden content', () => {
    const s = new EditSession('head\n{\n abc\n def\n}\ntail');
    s.addFold('child', new Range(2, 1, 3, 1));
    const outer = s.addFold('outer', new Range(1, 1, 4, 0));
    const anchor = s.doc.createAnchor(4, 0);
    try {
        s.replace(new Range(2, 1, 3, 1), 'Q\nR');
        assert.equal(s.getAllFolds().includes(outer), false);
        assert.deepEqual(anchor.getPosition(), {row: 4, column: 0});
        assert.equal(s.getValue(), 'head\n{\n Q\nRdef\n}\ntail');
        console.log('ORDINARY_REPLACE_UNFOLDS_OBSERVED');
    } finally { anchor.detach(); s.destroy(); }
});
