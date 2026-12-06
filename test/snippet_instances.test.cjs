"use strict";

const {test} = require("node:test");
const assert = require("node:assert/strict");

require("../src/test/mockdom");
const Editor = require("../src/editor").Editor;
const MockRenderer = require("../src/test/mockrenderer").MockRenderer;
const Range = require("../src/range").Range;
const EditSession = require("../src/edit_session").EditSession;
const UndoManager = require("../src/undomanager").UndoManager;
require("../src/multi_select");
const snippetManager = require("../src/snippets").snippetManager;

function createEditor(value) {
    const editor = new Editor(new MockRenderer());
    editor.setValue(value, -1);
    // a real undo manager so document undo/redo groups can be asserted
    editor.session.setUndoManager(new UndoManager());
    return editor;
}

function addRanges(editor, ranges) {
    editor.selection.setRange(ranges[0]);
    for (var i = 1; i < ranges.length; i++)
        editor.multiSelect.addRange(ranges[i]);
}

function selectLineWords(editor) {
    const ranges = editor.session.getLines(0, editor.session.getLength() - 1)
        .map(function(line, row) {
            return new Range(row, 0, row, line.length);
        });
    addRanges(editor, ranges);
}

test("two expansion instances keep their own transform when pasting per line", function() {
    const editor = createEditor("alpha\nbeta");
    selectLineWords(editor);

    snippetManager.insertSnippet(editor, "${1:$TM_SELECTED_TEXT} => ${1/(.*)/\\U$1/} $0");
    assert.equal(editor.getValue(), "alpha => ALPHA \nbeta => BETA ");

    editor.onPaste("x\nyyyy");
    // the second mirror must read the second primary field, not the first one
    assert.equal(editor.getValue(), "x => X \nyyyy => YYYY ");
    assert.equal(editor.selection.getAllRanges().length, 2);

    // the field edit and every mirror update form one undo/redo step
    editor.undo();
    assert.equal(editor.getValue(), "alpha => ALPHA \nbeta => BETA ");
    editor.redo();
    assert.equal(editor.getValue(), "x => X \nyyyy => YYYY ");
});

test("repeated plain $1 fields edit together while mirrors stay per instance", function() {
    const editor = createEditor("alpha\nbeta");
    selectLineWords(editor);

    snippetManager.insertSnippet(editor, "${1:$TM_SELECTED_TEXT}/$1 => ${1/(.*)/\\U$1/} $0");
    assert.equal(editor.getValue(), "alpha/alpha => ALPHA \nbeta/beta => BETA ");

    editor.onPaste("x\nyyyy");
    // four normal fields in total, but each instance only gets its own line
    assert.equal(editor.getValue(), "x/x => X \nyyyy/yyyy => YYYY ");
    assert.equal(editor.selection.getAllRanges().length, 4);

    editor.undo();
    assert.equal(editor.getValue(), "alpha/alpha => ALPHA \nbeta/beta => BETA ");
    editor.redo();
    assert.equal(editor.getValue(), "x/x => X \nyyyy/yyyy => YYYY ");
});

test("three instances distribute the clipboard in document order", function() {
    const editor = createEditor("a\nbb\nccc");
    selectLineWords(editor);

    snippetManager.insertSnippet(editor, "${1:$TM_SELECTED_TEXT}->${1/(.*)/\\U$1/}$0");
    assert.equal(editor.getValue(), "a->A\nbb->BB\nccc->CCC");

    editor.onPaste("one\ntwo\nthree");
    assert.equal(editor.getValue(), "one->ONE\ntwo->TWO\nthree->THREE");
    assert.equal(editor.selection.getAllRanges().length, 3);
});

test("mismatched clipboard is distributed per instance instead of duplicated everywhere", function() {
    const snippet = "${1:$TM_SELECTED_TEXT}->${1/(.*)/\\U$1/}$0";

    let editor = createEditor("a\nbb\nccc");
    selectLineWords(editor);
    snippetManager.insertSnippet(editor, snippet);
    editor.onPaste("z");
    // a single line goes to every instance, never the whole multi-line blob
    assert.equal(editor.getValue(), "z->Z\nz->Z\nz->Z");

    editor = createEditor("a\nbb\nccc");
    selectLineWords(editor);
    snippetManager.insertSnippet(editor, snippet);
    editor.onPaste("one\ntwo\nthree\nfour");
    // extra lines are split across the three instances in document order
    assert.equal(editor.getValue(), "one->ONE\ntwo->TWO\nthree\nfour->THREE\nfour");
    assert.equal(editor.selection.getAllRanges().length, 3);
});

test("empty, growing and multiline transforms keep following fields aligned", function() {
    const editor = createEditor("a\nbb\nccc");
    selectLineWords(editor);

    snippetManager.insertSnippet(editor, "${1:$TM_SELECTED_TEXT}[${1/(.)/[$1]/g}]#${2:end}$0");
    assert.equal(
        editor.getValue(),
        "a[[a]]#end\nbb[[b][b]]#end\nccc[[c][c][c]]#end"
    );

    editor.onPaste("X\n\nab\ncd");
    assert.equal(
        editor.getValue(),
        "X[[X]]#end\n[]#end\nab\ncd[[a][b]\n[c][d]]#end"
    );

    // the field after the variable-length, multiline mirrors is still reachable
    // once per instance and points at the right text
    editor.tabstopManager.tabNext(1);
    assert.equal(editor.getSelectedText(), "end\nend\nend");
    assert.equal(editor.selection.getAllRanges().length, 3);
});

test("inner and outer snippets resolve same-numbered fields to their own source", function() {
    const editor = createEditor("aa\nbb");
    editor.selection.setRange(new Range(0, 0, 0, 2));
    editor.multiSelect.addRange(new Range(1, 0, 1, 2));

    snippetManager.insertSnippet(editor, "O${1:one} ${1/(.*)/\\U$1/} T${2:two}$0");
    assert.equal(editor.getValue(), "Oone ONE Ttwo\nOone ONE Ttwo");

    // expand an inner snippet while the outer $1 is active
    snippetManager.insertSnippet(editor, "[${1:i}|${1/(.*)/\\U$1/}]$0");
    assert.equal(editor.getValue(), "O[i|I] ONE Ttwo\nO[i|I] ONE Ttwo");
    assert.equal(editor.getSelectedText(), "i\ni");

    editor.execCommand("insertstring", "p");
    // the inner mirrors follow the inner field; the outer mirrors are untouched
    assert.equal(editor.getValue(), "O[p|P] ONE Ttwo\nO[p|P] ONE Ttwo");

    // inner edits undo/redo as one step, including their mirrors
    editor.undo();
    assert.equal(editor.getValue(), "O[i|I] ONE Ttwo\nO[i|I] ONE Ttwo");
    editor.redo();
    assert.equal(editor.getValue(), "O[p|P] ONE Ttwo\nO[p|P] ONE Ttwo");

    // leave the inner session ($0) and continue navigating the outer one
    editor.tabstopManager.tabNext(1);
    assert.equal(editor.getSelectedText(), "");
    assert.equal(editor.selection.getAllRanges().length, 2);
    editor.tabstopManager.tabNext(1);
    assert.equal(editor.getSelectedText(), "two\ntwo");
    assert.equal(editor.selection.getAllRanges().length, 2);

    editor.execCommand("insertstring", "Q");
    assert.equal(editor.getValue(), "O[p|P] ONE TQ\nO[p|P] ONE TQ");

    editor.tabstopManager.tabNext(1);
    assert.equal(editor.tabstopManager, null);
});

test("one typed character and all of its mirror updates undo and redo together", function() {
    const editor = createEditor("alpha\nbeta");
    selectLineWords(editor);

    snippetManager.insertSnippet(editor, "${1:$TM_SELECTED_TEXT} => ${1/(.*)/\\U$1/} $0");
    const expanded = editor.getValue();

    // one input plus the mirror updates it triggers is a single document change
    editor.execCommand("insertstring", "q");
    assert.equal(editor.getValue(), "q => Q \nq => Q ");
    editor.undo();
    assert.equal(editor.getValue(), expanded);
    editor.redo();
    assert.equal(editor.getValue(), "q => Q \nq => Q ");

    // a different editing command is its own undo step, so two undos restore
    // the expansion rather than leaving any half-updated mirror behind
    editor.execCommand("backspace");
    assert.equal(editor.getValue(), " =>  \n =>  ");
    editor.undo();
    assert.equal(editor.getValue(), "q => Q \nq => Q ");
    editor.undo();
    assert.equal(editor.getValue(), expanded);
});

test("same-numbered placeholders move, go forward and go back together across instances", function() {
    const editor = createEditor("aa\nbb");
    editor.selection.setRange(new Range(0, 0, 0, 2));
    editor.multiSelect.addRange(new Range(1, 0, 1, 2));

    snippetManager.insertSnippet(editor, "${1:x}${1/(.*)/\\U$1/}|${2:y}$0");
    assert.equal(editor.getValue(), "xX|y\nxX|y");
    assert.equal(editor.getSelectedText(), "x\nx");

    editor.tabstopManager.tabNext(1);
    assert.equal(editor.getSelectedText(), "y\ny");
    assert.equal(editor.selection.getAllRanges().length, 2);

    editor.tabstopManager.tabNext(-1);
    assert.equal(editor.getSelectedText(), "x\nx");
    assert.equal(editor.selection.getAllRanges().length, 2);

    editor.execCommand("insertstring", "k");
    assert.equal(editor.getValue(), "K|y\nK|y");

    editor.tabstopManager.tabNext(1);
    editor.tabstopManager.tabNext(1);
    assert.equal(editor.tabstopManager, null);
});

test("single cursor snippets, escape and session switching keep their original behavior", function() {
    const editor = createEditor("alpha");
    editor.selection.setRange(new Range(0, 0, 0, 5));
    snippetManager.insertSnippet(editor, "${1:$TM_SELECTED_TEXT} => ${1/(.*)/\\U$1/} $0");
    editor.execCommand("insertstring", "ok");
    assert.equal(editor.getValue(), "ok => OK ");

    // Esc ends the snippet session
    assert.ok(editor.tabstopManager);
    editor.onCommandKey(null, 0, 27);
    assert.equal(editor.tabstopManager, null);

    // switching sessions ends the snippet session as well
    const other = createEditor("foo");
    snippetManager.insertSnippet(other, "$1$0");
    assert.ok(other.tabstopManager);
    other.setSession(new EditSession("other"));
    assert.equal(other.tabstopManager, null);
    assert.equal(other.getValue(), "other");
});
