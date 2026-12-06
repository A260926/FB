import {Schema} from 'prosemirror-model';
import {EditorState, TextSelection, Plugin} from 'prosemirror-state';
import * as hist from 'prosemirror-history';

// Test entry for the branching undo history. Runs against real
// EditorState/Transaction objects; every expectation goes through the
// provided `check(condition, message)` assertion callback.
export async function run(check) {
  const schema = new Schema({nodes: {
    doc: {content: 'block+'},
    paragraph: {group: 'block', content: 'text*'},
    text: {},
    table: {group: 'block', content: 'table_row+'},
    table_row: {content: 'table_cell+'},
    table_cell: {content: 'paragraph+'}
  }});

  const para = (text) => schema.node('paragraph', null, text ? [schema.text(text)] : []);
  const cell = (text) => schema.node('table_cell', null, [para(text)]);
  const table = (...texts) =>
    schema.node('table', null, [schema.node('table_row', null, texts.map(cell))]);
  const doc = (...nodes) => schema.node('doc', null, nodes);

  const mkState = (d, plugins) => EditorState.create({schema, doc: d, plugins});
  const apply = (s, tr) => s.apply(tr);
  const runCmd = (s, cmd) => { let out = s; cmd(s, tr => { out = s.apply(tr); }); return out; };
  // A history event of its own: close the current group and insert text.
  const type = (s, text, pos, time = undefined) => {
    let tr = hist.closeHistory(s.tr).insertText(text, pos);
    if (time != null) tr.setTime(time);
    return apply(s, tr);
  };
  const posOf = (d, needle) => {
    let found = -1;
    d.descendants((node, pos) => {
      if (found < 0 && node.isText && node.text.includes(needle)) found = pos;
      return found < 0;
    });
    return found;
  };
  // Position of the actual character `needle`, accounting for any text
  // that precedes it inside the same text node.
  const charPosOf = (d, needle) => {
    let found = -1;
    d.descendants((node, pos) => {
      if (found < 0 && node.isText && node.text.includes(needle))
        found = pos + node.text.indexOf(needle);
      return found < 0;
    });
    return found;
  };

  // --- 1. Basic double branch ----------------------------------------------
  {
    let s = mkState(doc(para('')), [hist.history({branching: true})]);
    check(hist.redoBranches(s).length === 0, 'no branches at fresh root');
    check(hist.undoDepth(s) === 0 && hist.redoDepth(s) === 0, 'empty depths at start');

    s = type(s, 'A', 1, 1000);
    s = type(s, 'B', 2, 2000);
    check(s.doc.textContent === 'AB', 'typed AB');
    check(hist.undoDepth(s) === 2, 'two undoable events');

    s = runCmd(s, hist.undo);
    check(s.doc.textContent === 'A', 'undo back to A');
    s = type(s, 'X', 2, 3000);
    check(s.doc.textContent === 'AX', 'divergent edit gives AX');
    check(hist.redoDepth(s) === 0, 'no default redo at a fresh leaf');

    s = runCmd(s, hist.undo);
    check(s.doc.textContent === 'A', 'undo the divergent edit back to A');
    let branches = hist.redoBranches(s);
    check(branches.length === 2, 'two redoable alternatives at A');
    check(branches.every(b => typeof b.id === 'number' && b.depth >= 1), 'branch descriptions have id and depth');
    let byContent = new Map();
    for (let b of branches) {
      let t = runCmd(s, hist.redoBranch(b.id));
      byContent.set(t.doc.textContent, b.id);
      check(hist.redoBranch(b.id)(t) === false, 'branch id is not valid after leaving the node');
      s = runCmd(t, hist.undo);
      check(s.doc.textContent === 'A', 'back at A after undo from branch');
    }
    check(byContent.has('AB') && byContent.has('AX'), 'alternatives lead to AB and AX');
    check(byContent.get('AB') !== byContent.get('AX'), 'the two branches have distinct ids');
  }

  // --- 2. Multi-level divergence and default path --------------------------
  {
    let s = mkState(doc(para('')), [hist.history({branching: true})]);
    s = type(s, 'A', 1, 1000);
    s = type(s, 'B', 2, 2000);            // root -A-> nA -B-> nAB
    s = runCmd(s, hist.undo);             // nA
    s = type(s, 'X', 2, 3000);            // nA -X-> nAX
    s = runCmd(s, hist.undo);             // nA
    let branches = hist.redoBranches(s);
    check(branches.length === 2, 'AB and AX alternatives present');

    // Default redo follows the most recently used branch (X was written last).
    s = runCmd(s, hist.redo);
    check(s.doc.textContent === 'AX', 'default redo takes the newest branch AX');
    check(hist.redoDepth(s) === 0, 'leaf has no redo depth');
    s = runCmd(s, hist.undo);             // nA

    // Walk AB, extend it with C, then return and inspect branch depths.
    let idB = hist.redoBranches(s).find(b => runCmd(s, hist.redoBranch(b.id)).doc.textContent === 'AB').id;
    s = runCmd(s, hist.redoBranch(idB));
    check(s.doc.textContent === 'AB', 'selected branch B');
    s = type(s, 'C', 3, 4000);            // nAB -C-> nABC
    check(s.doc.textContent === 'ABC', 'extended AB with C');
    s = runCmd(s, hist.undo);
    s = runCmd(s, hist.undo);             // back at nA
    let info = hist.redoBranches(s);
    check(info.length === 2, 'still two alternatives after deeper divergence');
    let bBranch = info.find(b => b.id === idB);
    check(bBranch.depth === 2, 'AB branch depth counts AB then ABC along default path');
    check(info.find(b => b.id !== idB).depth === 1, 'AX branch remains depth 1');
    check(hist.redoDepth(s) === 2, 'redoDepth follows the default AB->ABC path');

    // Choosing B makes it the default; redo continues to ABC.
    s = runCmd(s, hist.redoBranch(idB));
    check(s.doc.textContent === 'AB', 're-entered AB');
    s = runCmd(s, hist.redo);
    check(s.doc.textContent === 'ABC', 'default redo continues to ABC');
    s = runCmd(s, hist.undo);
    s = runCmd(s, hist.undo);             // nA
    let idX = hist.redoBranches(s).find(b => b.id !== idB).id;
    s = runCmd(s, hist.redoBranch(idX));
    check(s.doc.textContent === 'AX', 'the other branch still reaches AX');
  }

  // --- 3. Stable ids across queries, round trips and no-doc transactions ---
  {
    let s = mkState(doc(para('')), [hist.history({branching: true})]);
    s = type(s, 'A', 1, 1000);
    s = type(s, 'B', 2, 2000);
    s = runCmd(s, hist.undo);
    s = type(s, 'X', 2, 3000);
    s = runCmd(s, hist.undo);
    let before = hist.redoBranches(s).map(b => b.id).sort((a, b) => a - b);

    // Transactions without document changes must not disturb ids.
    s = apply(s, s.tr.setSelection(TextSelection.create(s.doc, 2)));
    s = apply(s, s.tr.setMeta('someMarker', true));
    let after = hist.redoBranches(s).map(b => b.id).sort((a, b) => a - b);
    check(JSON.stringify(before) === JSON.stringify(after), 'ids survive no-document transactions');

    // Undo/redo round trips keep the same ids.
    let id = before[0];
    let t = runCmd(s, hist.redoBranch(id));
    t = runCmd(t, hist.undo);
    check(hist.redoBranches(t).some(b => b.id === id), 'ids survive a redo/undo round trip');
    s = t;

    // Unknown and structurally invalid ids fail without dispatching.
    check(hist.redoBranch(99999)(s) === false, 'unknown branch id returns false');
    let deep = runCmd(s, hist.redoBranch(id));
    check(hist.redoBranch(id)(deep) === false, 'an id that is not a direct alternative returns false');
  }

  // --- 4. Commands without dispatch only query -----------------------------
  {
    let s = mkState(doc(para('')), [hist.history({branching: true})]);
    s = type(s, 'A', 1, 1000);
    s = type(s, 'B', 2, 2000);
    s = runCmd(s, hist.undo);
    s = type(s, 'X', 2, 3000);
    s = runCmd(s, hist.undo);
    let branches = hist.redoBranches(s);
    let preferredBefore = hist.redoDepth(s);
    let snapshot = s.doc.textContent;

    for (let b of branches) check(hist.redoBranch(b.id)(s) === true, 'no-dispatch branch query reports availability');
    check(hist.redo(s) === true && hist.undo(s) === true, 'no-dispatch undo/redo report availability');
    check(s.doc.textContent === snapshot, 'no-dispatch calls changed nothing');
    check(hist.redoDepth(s) === preferredBefore, 'no-dispatch calls did not change the default branch');
    check(hist.redoBranch(99999)(s) === false, 'no-dispatch invalid id is false');

    // The default branch still goes to the same content after the queries.
    let t = runCmd(s, hist.redo);
    check(t.doc.textContent === 'AX', 'default branch untouched by queries');
  }

  // --- 5. Grouping boundaries and composition ------------------------------
  {
    let s = mkState(doc(para('')), [hist.history({branching: true, newGroupDelay: 500})]);
    // Quick, adjacent, same-composition edits form one event.
    let tr1 = s.tr.insertText('A', 1).setTime(1000).setMeta('composition', 7);
    s = apply(s, tr1);
    let tr2 = s.tr.insertText('B', 2).setTime(1100).setMeta('composition', 7);
    s = apply(s, tr2);
    check(hist.undoDepth(s) === 1, 'adjacent same-composition edits group into one event');
    s = runCmd(s, hist.undo);
    check(s.doc.textContent === '', 'one undo removes the whole group');

    // closeHistory forces an event boundary.
    s = apply(s, hist.closeHistory(s.tr).insertText('A', 1).setTime(2000));
    s = apply(s, hist.closeHistory(s.tr).insertText('B', 2).setTime(2100));
    check(hist.undoDepth(s) === 2, 'closeHistory produces separate events');

    // A time gap starts a new event even when the edits stay adjacent.
    s = runCmd(s, hist.undo); s = runCmd(s, hist.undo);
    s = apply(s, s.tr.insertText('A', 1).setTime(3000).setMeta('composition', 1));
    s = apply(s, s.tr.insertText('B', 2).setTime(4000).setMeta('composition', 2));
    check(hist.undoDepth(s) === 2, 'a delayed edit starts a new event');

    // After undo, an edit with the SAME composition and nearby time must
    // still create a new branch rather than rejoin the undone event.
    s = runCmd(s, hist.undo);                 // back at A (composition 1 event)
    check(s.doc.textContent === 'A', 'undone to A');
    s = apply(s, s.tr.insertText('X', 2).setTime(4050).setMeta('composition', 2));
    s = runCmd(s, hist.undo);                 // back at A again
    let branches = hist.redoBranches(s);
    check(branches.length === 2, 'post-undo same-composition edit made a new branch');
    let contents = branches.map(b => runCmd(s, hist.redoBranch(b.id)).doc.textContent).sort();
    check(JSON.stringify(contents) === JSON.stringify(['AB', 'AX']), 'undone event kept its own steps');
    for (let b of branches) s = runCmd(runCmd(s, hist.redoBranch(b.id)), hist.undo);
  }

  // --- 6. Appended transactions stay inside one event ----------------------
  {
    let appended = 0;
    const plugin = new Plugin({appendTransaction(trs, _old, next) {
      if (trs.some(tr => tr.getMeta('appendMe'))) {
        appended++;
        return next.tr.insertText('!', next.doc.content.size - 1);
      }
    }});
    let s = mkState(doc(para('')), [hist.history({branching: true}), plugin]);
    s = apply(s, s.tr.insertText('A', 1).setMeta('appendMe', true));
    check(appended === 1 && s.doc.textContent === 'A!', 'appended transaction ran');
    check(hist.undoDepth(s) === 1, 'root edit plus appended transaction is one event');
    s = runCmd(s, hist.undo);
    check(s.doc.textContent === '', 'undo removes appended content too');
    s = apply(s, s.tr.insertText('X', 1).setMeta('appendMe', true));
    s = runCmd(s, hist.undo);
    let branches = hist.redoBranches(s);
    check(branches.length === 2, 'appended edits participate in branching');
    let seen = branches.map(b => runCmd(s, hist.redoBranch(b.id)).doc.textContent).sort();
    check(JSON.stringify(seen) === JSON.stringify(['A!', 'X!']), 'branches carry their appended text');
    for (let b of branches) s = runCmd(runCmd(s, hist.redoBranch(b.id)), hist.undo);
  }

  // --- 7. External edits map hidden branches along -------------------------
  {
    // Paragraph inserted (outside history) before a table must remain on
    // every branch, and branch steps must follow the shifted positions.
    let s = mkState(doc(table('Z')), [hist.history({branching: true})]);
    let z = posOf(s.doc, 'Z') + 1;           // cursor right after Z
    s = type(s, 'A', z, 1000);               // cell text ZA
    s = runCmd(s, hist.undo);
    s = type(s, 'X', z, 2000);               // cell text ZX
    s = runCmd(s, hist.undo);                // table with Z, two branches at the cell
    check(hist.redoBranches(s).length === 2, 'two branches inside the table');

    // Non-history structural edit: insert a paragraph before the table.
    s = apply(s, s.tr.insert(0, para('P')).setMeta('addToHistory', false));
    check(s.doc.firstChild.type.name === 'paragraph', 'paragraph inserted before table');
    check(s.doc.child(s.doc.childCount - 1).type.name === 'table', 'table still present');
    for (let b of hist.redoBranches(s)) {
      let t = runCmd(s, hist.redoBranch(b.id));
      check(t.doc.firstChild.textContent === 'P', 'external paragraph kept on branch ' + b.id);
      let cellText = '';
      t.doc.descendants(n => { if (n.isText) cellText += n.text; });
      check(cellText === 'PZ' + (b.id === hist.redoBranches(s)[0].id ? 'A' : 'X'),
            'branch edit landed inside the shifted table cell');
      s = runCmd(t, hist.undo);
    }

    // Non-history prefix insertion inside the shared cell paragraph.
    let cellStart = posOf(s.doc, 'Z');
    s = apply(s, s.tr.insertText('Q', cellStart).setMeta('addToHistory', false));
    for (let b of hist.redoBranches(s)) {
      let t = runCmd(s, hist.redoBranch(b.id));
      let txt = '';
      t.doc.descendants(n => { if (n.isText) txt += n.text; });
      check(txt === 'PQZ' + (b.id === hist.redoBranches(s)[0].id ? 'A' : 'X'),
            'prefix insertion preserved while switching branches');
      s = runCmd(t, hist.undo);
    }

    // Non-history deletion of text shared by every branch.
    let m = charPosOf(s.doc, 'Z');
    s = apply(s, s.tr.deleteRange(m, m + 1).setMeta('addToHistory', false));
    for (let b of hist.redoBranches(s)) {
      let t = runCmd(s, hist.redoBranch(b.id));
      let txt = '';
      t.doc.descendants(n => { if (n.isText) txt += n.text; });
      check(!txt.includes('Z'), 'shared original text stays deleted on branch ' + b.id);
      check(txt.endsWith(b.id === hist.redoBranches(s)[0].id ? 'A' : 'X'),
            'branch-only content survives the shared deletion');
      s = runCmd(t, hist.undo);
    }
  }

  // --- 8. Directional selection bookmarks do not leak across branches ------
  {
    let s = mkState(doc(para('ab')), [hist.history({branching: true})]);
    // A single event recorded while a backward selection is active.
    s = apply(s, s.tr.setSelection(TextSelection.create(s.doc, 3, 1)));
    s = apply(s, hist.closeHistory(s.tr).insertText('X', 3).setTime(1000));
    check(hist.undoDepth(s) === 1, 'one event with a directional start selection');
    s = runCmd(s, hist.undo);
    check(s.selection.anchor > s.selection.head, 'undo restores the backward selection direction');
    check(s.selection.anchor === 3 && s.selection.head === 1, 'undo restores the exact bookmark positions');

    // Two events each restore their own bookmark when walked back.
    s = apply(s, hist.closeHistory(s.tr).insertText('X', 3).setTime(2000));
    s = apply(s, hist.closeHistory(s.tr).insertText('Y', 1).setTime(3000));
    check(hist.undoDepth(s) === 2, 'two events with directional selection');
    s = runCmd(s, hist.undo);                 // removes Y, restores cursor after X
    check(s.selection.anchor === s.selection.head, 'second event restores its own cursor selection');
    s = runCmd(s, hist.undo);                 // removes X, restores the backward selection
    check(s.selection.anchor > s.selection.head, 'first event bookmark keeps direction');

    // Each branch restores its own end selection, never the other branch's.
    s = mkState(doc(para('')), [hist.history({branching: true})]);
    s = type(s, 'A', 1, 1000);
    s = type(s, 'B', 2, 2000);            // AB, cursor ends at position 3
    s = runCmd(s, hist.undo);             // back at A
    // The X event ends with a distinctive cursor at the start of the
    // paragraph, so a leaked bookmark from the AB branch would be obvious.
    let xTr = hist.closeHistory(s.tr).insertText('X', 2).setTime(3000);
    xTr.setSelection(TextSelection.create(xTr.doc, 1));
    s = apply(s, xTr);                      // AX, bookmarked cursor at position 1
    check(s.selection.head === 1, 'AX event records a distinctive end selection');
    s = runCmd(s, hist.undo);
    let branches = hist.redoBranches(s);
    check(branches.length === 2, 'two branches for selection test');
    for (let b of branches) {
      let t = runCmd(s, hist.redoBranch(b.id));
      let expected = t.doc.textContent === 'AB' ? 3 : 1;
      check(t.selection.head === expected, 'branch ' + b.id + ' restores its own selection head');
      check(t.selection.anchor === expected, 'branch ' + b.id + ' restores its own selection anchor');
      s = runCmd(t, hist.undo);
    }
  }

  // --- 9. Depth pruning -----------------------------------------------------
  {
    let s = mkState(doc(para('')), [hist.history({branching: true, depth: 3})]);
    let earlyId = null;
    for (let i = 0; i < 22; i++) {
      s = type(s, String.fromCharCode(65 + (i % 26)), 1 + i, 1000 + i);
      if (i === 1) earlyId = hist.redoBranches(runCmd(s, hist.undo))[0]?.id;
      if (i === 1) s = runCmd(s, hist.redo);
    }
    check(hist.undoDepth(s) === 22, 'within overflow tolerance nothing is pruned yet');
    s = type(s, 'Z', 23, 5000);           // 23 events -> overflow 20, still tolerated
    check(hist.undoDepth(s) === 23, 'overflow tolerance matches the linear history');
    s = type(s, 'Q', 24, 6000);           // 24 events -> prune back to depth 3
    check(hist.undoDepth(s) === 3, 'active path pruned to configured depth');

    // New branches keep fresh ids; surviving ids are never renumbered.
    s = runCmd(s, hist.undo);
    let branches = hist.redoBranches(s);
    check(branches.every(b => b.id > (earlyId || 0)), 'pruned edges do not get renumbered onto survivors');
    let fresh = type(s, 'K', s.doc.content.size - 1, 7000);
    let freshUndone = runCmd(fresh, hist.undo);
    let existingIds = new Set(branches.map(b => b.id));
    let created = hist.redoBranches(freshUndone).find(b => !existingIds.has(b.id));
    check(!!created && created.id > Math.max(...branches.map(b => b.id)),
          'new branches receive fresh ids after pruning');
    let replayed = runCmd(freshUndone, hist.redoBranch(created.id));
    check(replayed.doc.textContent.includes('K'), 'history still usable after pruning');
  }

  // --- 10. Independent editors ----------------------------------------------
  {
    let p1 = [hist.history({branching: true})];
    let p2 = [hist.history({branching: true})];
    let s1 = mkState(doc(para('')), p1);
    let s2 = mkState(doc(para('')), p2);
    s1 = type(s1, 'A', 1, 1000);
    s1 = type(s1, 'B', 2, 2000);
    check(hist.redoBranches(s2).length === 0, 'second editor has its own empty tree');
    s1 = runCmd(s1, hist.undo);
    let idInS1 = hist.redoBranches(s1)[0].id;
    check(hist.redoBranch(idInS1)(s2) === false, 'a branch id from one editor is invalid in another');
    s2 = type(s2, 'X', 1, 1000);
    check(s2.doc.textContent === 'X' && s1.doc.textContent === 'A', 'editors do not share history state');
    let t1 = runCmd(s1, hist.redoBranch(idInS1));
    check(t1.doc.textContent === 'AB', 'editor one still navigates its own branch');
  }

  // --- 11. historyPreserveItems ---------------------------------------------
  {
    const preserving = new Plugin({historyPreserveItems: true});
    let s = mkState(doc(para('')), [hist.history({branching: true}), preserving]);
    s = apply(s, s.tr.insertText('A', 1).setTime(1000).setMeta('composition', 3));
    s = apply(s, s.tr.insertText('B', 2).setTime(1100).setMeta('composition', 3));
    check(hist.undoDepth(s) === 1, 'grouping still applies with historyPreserveItems');
    s = runCmd(s, hist.undo);
    check(s.doc.textContent === '', 'preserve-items event undoes');
    s = apply(s, s.tr.insertText('X', 1).setTime(2000));
    s = runCmd(s, hist.undo);
    check(hist.redoBranches(s).length === 2, 'preserve-items history keeps branches');
    let txt = hist.redoBranches(s).map(b => runCmd(s, hist.redoBranch(b.id)).doc.textContent).sort();
    check(JSON.stringify(txt) === JSON.stringify(['AB', 'X']), 'preserve-items branches replay correctly');
  }

  // --- 12. Many non-history mappings ----------------------------------------
  {
    let s = mkState(doc(para('')), [hist.history({branching: true})]);
    s = type(s, 'A', 1, 1000);
    s = type(s, 'B', 2, 2000);
    s = runCmd(s, hist.undo);
    s = type(s, 'X', 2, 3000);
    s = runCmd(s, hist.undo);
    for (let i = 0; i < 501; i++) {
      // Map-only history items: each edit is immediately effective but
      // never undoable itself.
      s = apply(s, s.tr.insertText('.', 1).setMeta('addToHistory', false).setTime(4000 + i));
    }
    check(s.doc.textContent.startsWith('...'), '501 external edits are visible');
    check(hist.redoBranches(s).length === 2, 'branches survive over 500 external mappings');
    for (let b of hist.redoBranches(s)) {
      let t = runCmd(s, hist.redoBranch(b.id));
      let dots = (t.doc.textContent.match(/\./g) || []).length;
      check(dots === 501, 'all external mappings carried onto branch ' + b.id);
      check(t.doc.textContent.endsWith(t.doc.textContent.includes('B') ? 'AB' : 'AX'),
            'branch event still applies after heavy external mapping');
      s = runCmd(t, hist.undo);
    }
    check(runCmd(s, hist.undo).doc.textContent === '.'.repeat(501), 'undo still works after external mappings');
  }

  // --- 13. Linear mode keeps the classic behavior ---------------------------
  {
    let s = mkState(doc(para('')), [hist.history()]);
    check(hist.redoBranches(s).length === 0, 'linear history exposes no branches');
    check(hist.redoBranch(1)(s) === false, 'branch command unavailable in linear mode');
    s = type(s, 'A', 1, 1000);
    s = type(s, 'B', 2, 2000);
    s = runCmd(s, hist.undo);
    check(s.doc.textContent === 'A' && hist.redoDepth(s) === 1, 'linear undo works');
    s = type(s, 'X', 2, 3000);
    check(hist.redoDepth(s) === 0, 'divergent edit clears the linear redo stack');
    check(hist.redoBranches(s).length === 0, 'no branches appear in linear mode');
  }

  // --- 14. History transaction metadata -------------------------------------
  {
    let s = mkState(doc(para('')), [hist.history({branching: true})]);
    s = type(s, 'A', 1, 1000);
    let generated = null;
    hist.undo(s, tr => { generated = tr; });
    check(generated && hist.isHistoryTransaction(generated), 'undo dispatch carries history metadata');
    check(!hist.isHistoryTransaction(s.tr), 'plain transaction is not a history transaction');
  }
}
