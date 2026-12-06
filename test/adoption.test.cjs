'use strict';

/*
 * Adoption tests for nested Golden Layout popouts.
 *
 * Scenario (built on support/scenario.cjs + support/platform.cjs):
 *
 *   M (main window, real VirtualLayout + domino window realm)
 *   └─ A (BrowserPopout of M, marker return-A @ index 1)
 *      ├─ A's rebuilt layout: row [101, 202, 303, 404] (tabs/splits)
 *      ├─ B (popout of A, marker return-B @ index 1 -> editor 202)
 *      │  └─ D (deeper descendant opened from B's split -> editor 505)
 *      └─ C (popout of A, marker return-C @ index 1 -> editor 303)
 *   └─ X (M's own unrelated popout -> editor 33), ownership must stay M's
 *
 * A is popped back into M. The tests verify that A's surviving direct child
 * popouts B/C are adopted by M WITHOUT closing/reopening (same native window,
 * same LayoutManager instance, same bound component objects and state), that
 * M.openPopouts / saveLayout describe the whole alive tree exactly once, that
 * the restored markers let B/C dock back into A's rebuilt node and index
 * (with the original fallback when that node was deleted), that A's teardown
 * and deferred close notices cannot touch the adopted windows, and that
 * userBroadcast reaches every alive window exactly once in both directions,
 * including D one level deeper and M's own other popout X.
 *
 * The platform runs each window's production chain in its own vm realm, so all
 * cross-realm array/object comparisons below are normalized to outer-realm
 * primitives first (reference identity checks stay direct).
 */

const test = require('node:test');
const assert = require('node:assert/strict');

const { createDesktop } = require('../support/platform.cjs');
const { setup: setupScenario, component } = require('../support/scenario.cjs');

function drain(desktop, ticks = 4) {
    for (let i = 0; i < ticks; i++) {
        desktop.tick();
    }
}

function descendants(item) {
    return [item, ...item.contentItems.flatMap(descendants)];
}

/** Component state values in pre-order tree traversal (outer-realm array). */
function componentStates(item) {
    return descendants(item)
        .filter((candidate) => candidate.isComponent)
        .map((candidate) => candidate.toConfig().componentState.value);
}

/** Flatten the live popout ownership graph starting at a layout manager. */
function collectPopouts(layout, acc = []) {
    for (const popout of layout.openPopouts) {
        acc.push(popout);
        collectPopouts(popout.getGlInstance(), acc);
    }
    return acc;
}

function popoutParentId(popout) {
    try {
        return popout.toConfig().parentId;
    } catch (e) {
        return popout._config && popout._config.parentId;
    }
}

/** Flatten serialized ResolvedPopoutLayoutConfig nodes (including nested children). */
function flattenPopoutConfigs(configs, acc = []) {
    for (const config of configs) {
        acc.push(config);
        if (Array.isArray(config.openPopouts)) {
            flattenPopoutConfigs(config.openPopouts, acc);
        }
    }
    return acc;
}

/** Collect every componentState.value found inside a serialized popout tree. */
function serializedComponentValues(node, out = []) {
    if (node === null || typeof node !== 'object') {
        return out;
    }
    if (node.type === 'component' && node.componentState && typeof node.componentState === 'object') {
        out.push(node.componentState.value);
    }
    for (const value of Object.values(node)) {
        if (value !== null && typeof value === 'object') {
            serializedComponentValues(value, out);
        }
    }
    return out;
}

function topRowOfMain(main) {
    return main.layout.rootItem.contentItems.find((item) => item.isRow);
}

/**
 * Base M->A->B/C scenario plus D under B and an unrelated M-owned popout X.
 * D is opened after giving B a real row (tab/split) so B keeps its 202
 * component and gains the 505 editor that D is popped from.
 */
function setupExtended() {
    const scenario = setupScenario();
    const { desktop, main, b, br } = scenario;

    br.layout.loadLayout({
        root: {
            type: 'row',
            content: [component(202), component(505)],
        },
    });
    desktop.tick();

    // B's root row is [stack(202), stack(505)]; pop the 505 component.
    const dSource = br.layout.rootItem.contentItems[1].contentItems[0];
    const d = br.layout.createPopoutFromContentItem(
        dSource,
        { left: 70, top: 80, width: 360, height: 220 },
        'return-D',
        1,
    );
    desktop.tick();
    const dr = desktop.realms.find((realm) => realm.layout === d.getGlInstance());
    assert.ok(dr, 'D realm registered');

    // M still has its 11 and 33 editors after A (22) was popped, i.e. its
    // root row has two stacks. Add a spare editor first so that popping X (33)
    // leaves at least two children: GoldenLayout collapses a single-child row
    // back into its stack (existing removeChild rule), which would destroy the
    // 'return-A' marker node before A's pop-in lookup.
    main.layout.groundItem.addItem(component(77));
    desktop.tick();

    // Pop M's 33 editor as X; it must remain M's own popout throughout.
    // M root row is now [stack(11), stack(33), stack(77)].
    const xSource = main.layout.rootItem.contentItems[1].contentItems[0];
    const x = main.layout.createPopoutFromContentItem(
        xSource,
        { left: 90, top: 100, width: 420, height: 260 },
        'return-X',
        1,
    );
    desktop.tick();
    const xr = desktop.realms.find((realm) => realm.layout === x.getGlInstance());
    assert.ok(xr, 'X realm registered');

    return { ...scenario, d, dr, x, xr };
}

test('A pop-in adopts surviving B/C with the same windows, GL instances and component objects', () => {
    const { desktop, main, a, ar, b, c, br, cr } = setupScenario();

    const bWindow = b.getWindow();
    const cWindow = c.getWindow();
    const bGl = b.getGlInstance();
    const cGl = c.getGlInstance();
    const bActiveComponent = br.bound[0];
    const cActiveComponent = cr.bound[0];
    const realmCountBefore = desktop.realms.length;

    a.popIn();
    drain(desktop, 3);

    // A itself runs the original dock-and-close flow.
    assert.equal(a.getWindow().closed, true, 'A window closes after its pop-in');
    assert.equal(ar.layout.openPopouts.length, 0, 'A no longer owns records');

    // The direct children survive untouched.
    assert.equal(bWindow.closed, false, 'B window survives A pop-in');
    assert.equal(cWindow.closed, false, 'C window survives A pop-in');
    assert.equal(desktop.realms.length, realmCountBefore, 'no replacement native window/realm');

    // Same native window, same Golden Layout instance, same active component.
    assert.equal(b.getWindow(), bWindow);
    assert.equal(c.getWindow(), cWindow);
    assert.equal(b.getGlInstance(), bGl);
    assert.equal(c.getGlInstance(), cGl);
    assert.equal(br.layout, bGl);
    assert.equal(cr.layout, cGl);
    assert.equal(br.bound[0], bActiveComponent, 'B active component object is preserved');
    assert.equal(cr.bound[0], cActiveComponent, 'C active component object is preserved');
    assert.equal(bActiveComponent.state.value, 202, 'B edit state preserved');
    assert.equal(cActiveComponent.state.value, 303, 'C edit state preserved');

    // The receiving owner M now manages the exact same popout objects.
    assert.equal(main.layout.openPopouts.length, 2);
    assert.ok(main.layout.openPopouts.includes(b), 'M.openPopouts contains B record');
    assert.ok(main.layout.openPopouts.includes(c), 'M.openPopouts contains C record');
    assert.equal(b.ownerLayoutManager, main.layout, 'B ownership rebound to M');
    assert.equal(c.ownerLayoutManager, main.layout, 'C ownership rebound to M');
});

test('M.openPopouts and saveLayout reflect the alive tree with each descendant once (D nested under B, X kept by M)', () => {
    const { desktop, main, a, b, c, d, x } = setupExtended();

    a.popIn();
    drain(desktop, 3);

    assert.equal(a.getWindow().closed, true);

    // Live ownership graph from M: M -> [X, B -> D, C].
    const allPopouts = collectPopouts(main.layout);
    assert.equal(allPopouts.length, 4, 'live graph has X, B, D, C');
    assert.equal(new Set(allPopouts).size, 4, 'no duplicate popout records');
    assert.equal(new Set(allPopouts.map((popout) => popout.getWindow())).size, 4, 'no duplicate native windows');
    assert.ok(allPopouts.includes(b));
    assert.ok(allPopouts.includes(c));
    assert.ok(allPopouts.includes(d));
    assert.ok(allPopouts.includes(x));

    // M's direct records are exactly B, C and its original X.
    const directIds = [...main.layout.openPopouts.map(popoutParentId)].sort();
    assert.deepEqual(directIds, ['return-B', 'return-C', 'return-X']);

    // D remains B's direct child, not promoted to M.
    assert.equal(b.getGlInstance().openPopouts.length, 1);
    assert.equal(b.getGlInstance().openPopouts[0], d);
    assert.equal(c.getGlInstance().openPopouts.length, 0);
    assert.equal(x.getGlInstance().openPopouts.length, 0);

    // Serialized layout: every popout config (including nested D) appears once.
    const saved = main.layout.saveLayout();
    assert.equal(saved.openPopouts.length, 3);
    const configIds = flattenPopoutConfigs(saved.openPopouts).map((config) => config.parentId).sort();
    assert.deepEqual(configIds, ['return-B', 'return-C', 'return-D', 'return-X']);

    const windowStates = serializedComponentValues(saved.openPopouts).sort((x, y) => x - y);
    assert.deepEqual(windowStates, [33, 202, 303, 505]);

    // The duplicateWindows evidence the example reports is zero.
    const windows = collectPopouts(main.layout).map((popout) => popout.getWindow());
    const duplicateWindows = windows.length - new Set(windows).size;
    assert.equal(duplicateWindows, 0);
});

test('userBroadcast from any descendant or from M reaches every alive window exactly once, including D', () => {
    const { desktop, main, a, b, c, d, x, br, cr, dr, xr } = setupExtended();

    a.popIn();
    drain(desktop, 3);

    const hubs = [
        ['M', main.layout.eventHub],
        ['X', xr.layout.eventHub],
        ['B', br.layout.eventHub],
        ['C', cr.layout.eventHub],
        ['D', dr.layout.eventHub],
    ];
    const counts = {};
    for (const [name, hub] of hubs) {
        counts[name] = 0;
        hub.on('userBroadcast', () => {
            counts[name] += 1;
        });
    }

    // Broadcast initiated by B (middle adopted window).
    br.layout.eventHub.emitUserBroadcast('from-B');
    assert.deepEqual(counts, { M: 1, X: 1, B: 1, C: 1, D: 1 });

    // Broadcast initiated by the main window M.
    main.layout.eventHub.emitUserBroadcast('from-M');
    assert.deepEqual(counts, { M: 2, X: 2, B: 2, C: 2, D: 2 });

    // Broadcast initiated one level deeper at D: D -> B -> M -> whole subtree.
    dr.layout.eventHub.emitUserBroadcast('from-D');
    assert.deepEqual(counts, { M: 3, X: 3, B: 3, C: 3, D: 3 });

    // The overridden EventHub.emit entry point routes userBroadcast too.
    cr.layout.eventHub.emit('userBroadcast', 'from-C');
    assert.deepEqual(counts, { M: 4, X: 4, B: 4, C: 4, D: 4 });

    // A is closed and its EventHub child listener was destroyed. A stale child
    // event dispatched on A's native window must not reach or duplicate anyone.
    a.getWindow().dispatchEvent({
        type: 'gl_child_event',
        detail: { eventName: 'userBroadcast', args: ['stale-from-A'] },
    });
    assert.deepEqual(counts, { M: 4, X: 4, B: 4, C: 4, D: 4 });

    // The adopted windows' upward EventHub link has been moved off closed A:
    // the opener they now dispatch child events onto is not A's window. The
    // platform runs each realm's chain in a vm context whose global view is a
    // distinct reference from the outer sandbox window, so verify the wiring
    // behaviorally: a child event posted on B's current opener is received by
    // M's EventHub and fans out to the whole tree exactly once per window.
    assert.notEqual(b.getWindow().opener, a.getWindow(), 'B no longer parents to A');
    assert.notEqual(c.getWindow().opener, a.getWindow(), 'C no longer parents to A');
    assert.equal(d.getWindow().opener, b.getWindow(), 'D still parents to B');

    b.getWindow().opener.dispatchEvent({
        type: 'gl_child_event',
        detail: { eventName: 'userBroadcast', args: ['via-retargeted-opener'] },
    });
    assert.deepEqual(counts, { M: 5, X: 5, B: 5, C: 5, D: 5 });
});

test('adopted B/C later dock into A rebuilt layout at the marked parent and insertion index', () => {
    const { desktop, main, a, b, c } = setupScenario();

    a.popIn();
    drain(desktop, 3);

    const returnedARow = topRowOfMain(main);
    assert.ok(returnedARow, 'A was rebuilt as a row inside M');
    assert.deepEqual([...returnedARow.popInParentIds].sort(), ['return-B', 'return-C']);

    // Dock C first (its stored index 1 restores the 303 slot), then B (index 1).
    c.popIn();
    desktop.tick();
    desktop.tick();

    b.popIn();
    desktop.tick();
    desktop.tick();
    desktop.tick();

    assert.equal(b.getWindow().closed, true, 'B closes after docking');
    assert.equal(c.getWindow().closed, true, 'C closes after docking');
    assert.equal(main.layout.openPopouts.length, 0, 'M reconciled both docked records');

    // The rebuilt A row now holds the original order [101, 202, 303, 404]
    // with B's 202 and C's 303 inserted at their marked index (1).
    assert.deepEqual(componentStates(returnedARow), [101, 202, 303, 404]);

    // Each descendant component appears exactly once in A's rebuilt tree.
    const states = componentStates(returnedARow);
    assert.equal(states.length, new Set(states).size);
    assert.equal(descendants(returnedARow)
        .filter((item) => item.isComponent && item.toConfig().componentState.value === 202).length, 1);
    assert.equal(descendants(returnedARow)
        .filter((item) => item.isComponent && item.toConfig().componentState.value === 303).length, 1);

    // The docked components are actually children of the marked A row's stacks.
    const component202 = descendants(returnedARow)
        .find((item) => item.isComponent && item.toConfig().componentState.value === 202);
    assert.ok(component202);
    assert.equal(component202.parent.parent, returnedARow);
});

test('if the marked A parent was deleted by the user, adopted pop-in uses the original fallback', () => {
    const { desktop, main, a, b, c } = setupScenario();

    a.popIn();
    drain(desktop, 3);

    const returnedARow = topRowOfMain(main);
    assert.ok(returnedARow);
    assert.equal(main.layout.groundItem.getItemsByPopInParentId('return-C').length, 1);

    // User deletes the rebuilt A node (and its rebuilt subtree).
    returnedARow.remove();
    assert.equal(main.layout.groundItem.getItemsByPopInParentId('return-C').length, 0);

    // C's pop-in must not throw and must fall back to the topmost item at index 0.
    c.popIn();
    drain(desktop, 3);

    assert.equal(c.getWindow().closed, true);
    const mainRow = main.layout.rootItem;
    const firstStack = mainRow.contentItems[0];
    assert.ok(firstStack.isStack);
    const dockedComponent = firstStack.contentItems[0];
    assert.equal(dockedComponent.isComponent, true);
    assert.equal(dockedComponent.toConfig().componentState.value, 303, 'fallback inserts C at index 0 of topmost row');
    // C's record is reconciled away; B (untouched by this test) remains M's.
    assert.equal(main.layout.openPopouts.length, 1);
    assert.equal(main.layout.openPopouts[0], b);
    assert.ok(!main.layout.openPopouts.includes(c));
});

test('old A unload/destroy and deferred close notices cannot close adopted windows or lose M records', () => {
    const { desktop, main, a, ar, b, c, d, x } = setupExtended();

    a.popIn();
    // Run the controlled clock through A's close -> beforeunload -> destroy and
    // through the deferred 'closed' reconciliation notification.
    drain(desktop, 5);

    assert.equal(a.getWindow().closed, true);
    for (const popout of [b, c, d, x]) {
        assert.equal(popout.getWindow().closed, false, 'adopted/descendant window still alive');
    }
    assert.equal(ar.layout.openPopouts.length, 0, 'A released its records');

    // A late explicit teardown of the old owner (e.g. a delayed unload hook)
    // runs closeAllOpenPopouts on an already-empty list.
    ar.layout.closeAllOpenPopouts();
    for (const popout of [b, c, d, x]) {
        assert.equal(popout.getWindow().closed, false, 'late A teardown closes nothing');
    }

    // The new owner still holds exactly B, C and its original X and can save.
    assert.equal(main.layout.openPopouts.length, 3);
    const saved = main.layout.saveLayout();
    assert.equal(saved.openPopouts.length, 3);
    const configIds = flattenPopoutConfigs(saved.openPopouts).map((config) => config.parentId);
    for (const id of ['return-B', 'return-C', 'return-X']) {
        assert.ok(configIds.includes(id), `M saveLayout keeps ${id}`);
    }
    assert.ok(configIds.includes('return-D'), 'D still serialized under B');

    // Draining more clock ticks changes nothing.
    drain(desktop, 5);
    for (const popout of [b, c, d, x]) {
        assert.equal(popout.getWindow().closed, false);
    }
    assert.equal(main.layout.openPopouts.length, 3);
});

test('ordinary single-layer popout, pop-in, direct close and closeAllOpenPopouts remain available', () => {
    // Plain popout + pop-in restores the component to its original row.
    // Three siblings keep the marked row alive after the middle item is popped
    // (a two-item row would collapse via the existing single-child rule).
    {
        const desktop = createDesktop();
        const main = desktop.realm();
        main.layout.loadLayout({
            root: { type: 'row', content: [component(17), component(23), component(99)] },
        });
        const popout = main.layout.createPopoutFromContentItem(
            main.layout.rootItem.contentItems[1].contentItems[0],
            { left: 10, top: 20, width: 500, height: 300 },
            'return-A',
            1,
        );
        desktop.tick();
        assert.equal(main.layout.openPopouts.length, 1);
        assert.equal(popout.getGlInstance().saveLayout().root.componentState.value, 23);

        popout.popIn();
        desktop.tick();
        desktop.tick();
        assert.equal(main.layout.openPopouts.length, 0);
        assert.equal(popout.getWindow().closed, true);
        assert.deepEqual(componentStates(main.layout.rootItem), [17, 23, 99]);
    }

    // Direct close of a popout prunes the owner's record after the deferred notice.
    {
        const desktop = createDesktop();
        const main = desktop.realm();
        main.layout.loadLayout({
            root: { type: 'row', content: [component(11), component(22), component(33)] },
        });
        const popout = main.layout.createPopoutFromContentItem(
            main.layout.rootItem.contentItems[1].contentItems[0],
            { left: 10, top: 20, width: 500, height: 300 },
            'return-Q',
            1,
        );
        desktop.tick();
        popout.close();
        desktop.tick();
        desktop.tick();
        assert.equal(popout.getWindow().closed, true);
        assert.equal(main.layout.openPopouts.length, 0);
    }

    // The receiving/main window closing all popouts closes every open window.
    {
        const desktop = createDesktop();
        const main = desktop.realm();
        main.layout.loadLayout({
            root: { type: 'row', content: [component(11), component(22), component(33)] },
        });
        const first = main.layout.createPopoutFromContentItem(
            main.layout.rootItem.contentItems[1].contentItems[0],
            { left: 10, top: 20, width: 400, height: 250 },
            'p1',
            1,
        );
        desktop.tick();
        const second = main.layout.createPopoutFromContentItem(
            main.layout.rootItem.contentItems[0].contentItems[0],
            { left: 40, top: 40, width: 400, height: 250 },
            'p2',
            0,
        );
        desktop.tick();
        assert.equal(main.layout.openPopouts.length, 2);
        const firstWindow = first.getWindow();
        const secondWindow = second.getWindow();

        main.layout.closeAllOpenPopouts();
        desktop.tick();
        desktop.tick();

        assert.equal(firstWindow.closed, true);
        assert.equal(secondWindow.closed, true);
        assert.equal(main.layout.openPopouts.length, 0);
    }
});
