'use strict';

/*
 * Adoption example for nested multi-window editors.
 *
 * Starts from the real M -> A -> B/C layout built by support/scenario.cjs
 * (the same independent domino window realms + real Golden Layout chain that
 * test/adoption.test.cjs uses):
 *
 *   M  main window        row [11, 22, 33]
 *   └─ A  edit panel      popped from M's 22 at marker "return-A" (index 1)
 *      A's own rebuilt row: [101, 202, 303, 404] (tabs / splits)
 *      ├─ B  popped from A's 202 at marker "return-B" (index 1)
 *      └─ C  popped from A's 303 at marker "return-C" (index 1)
 *
 * Then A is docked back into M (a.popIn()). The existing rebuild recreates
 * A's layout inside M at the marked node/index, while A's still-alive direct
 * child popouts B and C are adopted by M: the same native windows, Golden
 * Layout instances and component state are kept. This script prints the
 * window tree before/after the takeover and writes out/adoption.json with
 * survivingWindows: 2 and duplicateWindows: 0.
 *
 * Run: node examples/adoption.cjs   (or via: node support/target.cjs)
 */

const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');

const { setup } = require('../support/scenario.cjs');

const rootDir = path.resolve(__dirname, '..');

function firstComponentState(layout) {
    let value;
    (function walk(item) {
        if (value !== undefined) {
            return;
        }
        if (item.isComponent) {
            value = item.toConfig().componentState && item.toConfig().componentState.value;
            return;
        }
        for (const child of item.contentItems) {
            walk(child);
        }
    })(layout.rootItem);
    return value;
}

/** Print the live popout window ownership tree rooted at a layout manager. */
function printWindowTree(title, layout) {
    console.log(title);
    const lines = [];
    (function walk(ownerLayout, depth) {
        for (const popout of ownerLayout.openPopouts) {
            const window = popout.getWindow();
            const childLayout = popout.getGlInstance();
            const marker = popout._config && popout._config.parentId;
            const state = firstComponentState(childLayout);
            lines.push(`${'  '.repeat(depth)}- window ${marker || '?'} `
                + `(editor state=${JSON.stringify(state)}, closed=${window.closed}, `
                + `opener=${window.opener && window.opener.document && window.opener.document.URL || '?'})`);
            walk(childLayout, depth + 1);
        }
    })(layout, 0);
    if (lines.length === 0) {
        console.log('  (no open popout windows)');
    } else {
        console.log(lines.join('\n'));
    }
}

/** Flatten the live popout ownership graph. */
function collectPopouts(layout, acc = []) {
    for (const popout of layout.openPopouts) {
        acc.push(popout);
        collectPopouts(popout.getGlInstance(), acc);
    }
    return acc;
}

/** Component states currently docked in a layout's main tree. */
function dockedStates(layout) {
    const states = [];
    (function walk(item) {
        if (item.isComponent) {
            states.push(item.toConfig().componentState.value);
        }
        for (const child of item.contentItems) {
            walk(child);
        }
    })(layout.rootItem);
    return states;
}

function main() {
    const { desktop, main, a, b, c } = setup();
    const bl = b.getGlInstance();
    const cl = c.getGlInstance();

    console.log('=== Adoption demo: M -> A -> B/C ===');
    console.log('Desktop realms (native window environments):', desktop.realms.length);
    printWindowTree('Window tree BEFORE A pop-in (ownership records):', main.layout);
    console.log('M docked component states before:', JSON.stringify(dockedStates(main.layout)));

    // Bidirectional broadcast sanity on the pre-takeover chain is not needed;
    // perform the takeover exactly as the user docking panel A.
    a.popIn();
    // Controlled clock: closeWindow()/beforeunload and the deferred 'closed'
    // reconciliation notification are all flushed by repeated ticks.
    desktop.tick();
    desktop.tick();
    desktop.tick();

    console.log('');
    printWindowTree('Window tree AFTER A pop-in + adoption (M owns B/C):', main.layout);
    console.log('M docked component states after (A rebuilt into M):',
        JSON.stringify(dockedStates(main.layout)));
    console.log('A window closed:', a.getWindow().closed,
        '| B alive:', b.getWindow().closed === false,
        '| C alive:', c.getWindow().closed === false);

    // --- Evidence ---
    const adoptedDirect = [b, c].filter((popout) =>
        main.layout.openPopouts.includes(popout) && popout.getWindow().closed === false);
    const survivingWindows = adoptedDirect.length;

    const managed = collectPopouts(main.layout);
    const managedWindows = managed.map((popout) => popout.getWindow());
    const duplicateWindows = managedWindows.length - new Set(managedWindows).size;

    // Each descendant appears exactly once in saveLayout's window tree.
    const saved = main.layout.saveLayout();
    const savedParentIds = [];
    (function collectIds(configs) {
        for (const config of configs) {
            savedParentIds.push(config.parentId);
            if (Array.isArray(config.openPopouts)) {
                collectIds(config.openPopouts);
            }
        }
    })(saved.openPopouts);
    const duplicateRecords = savedParentIds.length - new Set(savedParentIds).size;

    // Broadcast check after takeover: emit from B and from M; every alive hub
    // (M, B, C) receives each broadcast exactly once.
    const receipts = [0, 0, 0];
    [main.layout, bl, cl].forEach((layout, index) => {
        layout.eventHub.on('userBroadcast', () => {
            receipts[index] += 1;
        });
    });
    bl.eventHub.emitUserBroadcast('from-B');
    main.layout.eventHub.emitUserBroadcast('from-M');
    const broadcastReceipts = receipts.reduce((sum, n) => sum + n, 0);

    assert.equal(survivingWindows, 2, 'exactly B and C were adopted as direct survivors');
    assert.equal(duplicateWindows, 0, 'no native window is managed twice');
    assert.equal(duplicateRecords, 0, 'saveLayout lists every popout once');
    assert.deepEqual(receipts, [2, 2, 2], 'each alive window gets both broadcasts once');
    assert.equal(a.getWindow().closed, true, 'A closed via its original pop-in flow');
    assert.equal(b.getGlInstance(), bl, 'B keeps its Golden Layout instance');
    assert.equal(c.getGlInstance(), cl, 'C keeps its Golden Layout instance');

    const evidence = {
        scenario: 'M -> A -> B/C; A docked back to M with descendant adoption',
        survivingWindows,
        duplicateWindows,
        duplicateRecords,
        broadcastReceipts,
        broadcastPerWindow: receipts,
        adoptedMarkers: ['return-B', 'return-C'],
        newOwnerOpenPopouts: main.layout.openPopouts.map((popout) => popout._config.parentId),
        savedPopoutParentIds: savedParentIds,
        mDockedStatesAfter: dockedStates(main.layout),
        aClosed: a.getWindow().closed,
    };

    const outDir = path.join(rootDir, 'out');
    fs.mkdirSync(outDir, { recursive: true });
    const outFile = path.join(outDir, 'adoption.json');
    fs.writeFileSync(outFile, `${JSON.stringify(evidence, null, 2)}\n`, 'utf8');

    console.log('');
    console.log('Evidence:', JSON.stringify({
        survivingWindows,
        duplicateWindows,
        duplicateRecords,
        broadcastReceipts,
    }));
    console.log('Wrote', path.relative(rootDir, outFile));
}

if (require.main === module) {
    try {
        main();
    } catch (error) {
        console.error('adoption example failed:', error);
        process.exitCode = 1;
    }
}

module.exports = { main };
