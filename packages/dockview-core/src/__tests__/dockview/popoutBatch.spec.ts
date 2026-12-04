import { DockviewComponent } from '../../dockview/dockviewComponent';
import { DockviewApi } from '../../api/component.api';
import { DockviewGroupPanel } from '../../dockview/dockviewGroupPanel';
import {
    IContentRenderer,
    GroupPanelPartInitParameters,
} from '../../dockview/types';
import { Emitter } from '../../events';
import {
    setupMockWindow,
    setupControllableMockWindow,
    ControllableMockWindow,
} from '../__mocks__/mockWindow';

/**
 * Minimal content renderer that keeps track of its instance so tests can
 * assert that panel content instances survive the atomic batch migration.
 */
class TestContent implements IContentRenderer {
    readonly element: HTMLElement = document.createElement('div');

    readonly _onDidDispose = new Emitter<void>();
    readonly onDidDispose = this._onDidDispose.event;

    isDisposed = false;

    constructor(
        public readonly id: string,
        public readonly component: string
    ) {
        this.element.classList.add(`testpanel-${id}`);
        this.element.textContent = id;
    }

    init(_parameters: GroupPanelPartInitParameters): void {
        // noop
    }

    layout(_width: number, _height: number): void {
        // noop
    }

    update(): void {
        // noop
    }

    focus(): void {
        // noop
    }

    dispose(): void {
        this.isDisposed = true;
        this._onDidDispose.fire();
        this._onDidDispose.dispose();
    }
}

interface Harness {
    container: HTMLElement;
    dockview: DockviewComponent;
    api: DockviewApi;
    contents: Map<string, TestContent>;
    windows: ControllableMockWindow[];
}

const harnesses: Harness[] = [];
const originalWindowOpen = window.open;

function createHarness(): Harness {
    const container = document.createElement('div');
    document.body.appendChild(container);

    const contents = new Map<string, TestContent>();

    const dockview = new DockviewComponent(container, {
        createComponent(options) {
            if (options.name !== 'default') {
                throw new Error(`unsupported component ${options.name}`);
            }
            const content = new TestContent(options.id, options.name);
            contents.set(options.id, content);
            return content;
        },
    });

    dockview.layout(1200, 800);

    const harness: Harness = {
        container,
        dockview,
        api: dockview.api,
        contents,
        windows: [],
    };
    harnesses.push(harness);
    return harness;
}

/**
 * Replaces `window.open` with the controllable mock factory. Every call opens
 * a fresh mock window whose `load` is fired manually; call order matches the
 * order in which `addPopoutGroups` initiates the windows.
 */
function installControllableWindows(
    harness: Harness,
    options: {
        blockedIndices?: number[];
        badDocumentIndices?: number[];
    } = {}
): ControllableMockWindow[] {
    const windows: ControllableMockWindow[] = [];
    let callIndex = 0;

    window.open = jest.fn(() => {
        const index = callIndex++;

        if (options.blockedIndices?.includes(index)) {
            // Pop-up blocked: window.open returns null.
            return null;
        }

        const mock = setupControllableMockWindow();

        if (options.badDocumentIndices?.includes(index)) {
            Object.defineProperty(mock.window, 'document', {
                configurable: true,
                get() {
                    throw new Error('simulated page load failure');
                },
            });
        }

        windows.push(mock);
        harness.windows = windows;
        return mock.window;
    }) as unknown as typeof window.open;

    return windows;
}

/** Flush queued microtasks (promise reactions) without advancing timers. */
async function flushMicrotasks(count = 10): Promise<void> {
    for (let i = 0; i < count; i += 1) {
        await Promise.resolve();
    }
}

interface TwoGroups {
    a1: ReturnType<DockviewComponent['addPanel']>;
    a2: ReturnType<DockviewComponent['addPanel']>;
    b1: ReturnType<DockviewComponent['addPanel']>;
    b2: ReturnType<DockviewComponent['addPanel']>;
    groupA: DockviewGroupPanel;
    groupB: DockviewGroupPanel;
}

/** Builds two grid groups, each with two tabs; a1 and b2 are the active tabs. */
function setupTwoGridGroups(dockview: DockviewComponent): TwoGroups {
    const a1 = dockview.addPanel({ id: 'a1', component: 'default' });
    const a2 = dockview.addPanel({
        id: 'a2',
        component: 'default',
        position: { referencePanel: 'a1', direction: 'within' },
    });

    const b1 = dockview.addPanel({
        id: 'b1',
        component: 'default',
        position: { direction: 'right' },
    });
    const b2 = dockview.addPanel({
        id: 'b2',
        component: 'default',
        position: { referencePanel: 'b1', direction: 'within' },
    });

    dockview.setActivePanel(a1);
    dockview.setActivePanel(b2);

    return {
        a1,
        a2,
        b1,
        b2,
        groupA: a1.api.group,
        groupB: b1.api.group,
    };
}

function popoutGroups(dockview: DockviewComponent): DockviewGroupPanel[] {
    return dockview.groups.filter((group) => group.api.location.type === 'popout');
}

describe('popoutGroups batch', () => {
    afterEach(() => {
        window.open = originalWindowOpen;

        while (harnesses.length > 0) {
            const harness = harnesses.pop()!;
            try {
                harness.dockview.dispose();
            } catch {
                // disposal must not fail the test teardown
            }
            harness.container.remove();
        }

        jest.useRealTimers();
    });

    test('empty array resolves true without opening any window', async () => {
        const harness = createHarness();
        const openSpy = jest.spyOn(window, 'open');

        await expect(harness.api.addPopoutGroups([])).resolves.toBe(true);
        expect(openSpy).not.toHaveBeenCalled();

        openSpy.mockRestore();
    });

    test('rejects duplicate groups, foreign-instance groups and already-popped groups without opening windows', async () => {
        const harness = createHarness();
        const { groupA } = setupTwoGridGroups(harness.dockview);
        const openSpy = jest.spyOn(window, 'open').mockImplementation(() => null);

        // duplicate within the batch
        await expect(
            harness.api.addPopoutGroups([groupA, groupA])
        ).resolves.toBe(false);
        expect(openSpy).not.toHaveBeenCalled();

        // group belonging to a different Dockview instance
        const other = createHarness();
        const otherPanel = other.dockview.addPanel({
            id: 'other-1',
            component: 'default',
        });
        await expect(
            harness.api.addPopoutGroups([groupA, otherPanel.api.group])
        ).resolves.toBe(false);
        expect(openSpy).not.toHaveBeenCalled();

        // already popped out group (single-group flow with the auto-load mock)
        openSpy.mockRestore();
        window.open = () => setupMockWindow();

        const popped = harness.dockview.addPanel({
            id: 'pop-1',
            component: 'default',
        });
        expect(await harness.dockview.addPopoutGroup(popped)).toBe(true);
        const popoutGroup = popped.api.group;
        expect(popoutGroup.api.location.type).toBe('popout');

        const batchOpen = jest.spyOn(window, 'open');
        await expect(
            harness.api.addPopoutGroups([popoutGroup])
        ).resolves.toBe(false);
        expect(batchOpen).not.toHaveBeenCalled();
        batchOpen.mockRestore();
    });

    test('second concurrent batch call resolves false while the first is pending', async () => {
        const harness = createHarness();
        const { groupA, groupB } = setupTwoGridGroups(harness.dockview);
        const windows = installControllableWindows(harness);

        const first = harness.api.addPopoutGroups([groupA]);
        const second = harness.api.addPopoutGroups([groupB]);

        await expect(second).resolves.toBe(false);
        // Only the first batch opened a window; the rejected call opened none.
        expect(windows).toHaveLength(1);

        windows[0].load();
        await expect(first).resolves.toBe(true);
    });

    test('migrates two groups after all windows load, regardless of load order', async () => {
        const harness = createHarness();
        const { a1, a2, b1, b2, groupA, groupB } = setupTwoGridGroups(
            harness.dockview
        );
        const windows = installControllableWindows(harness);

        const layoutSpy = jest.fn();
        harness.dockview.onDidLayoutChange(layoutSpy);

        const batch = harness.api.addPopoutGroups([groupA, groupB]);

        // Every window was initiated synchronously before any load completed.
        expect(windows).toHaveLength(2);
        expect(windows[0].window).not.toBeNull();
        expect(windows[1].window).not.toBeNull();

        // Panels remain in their original groups while loading.
        expect(a1.api.group).toBe(groupA);
        expect(b1.api.group).toBe(groupB);
        expect(groupA.api.location.type).toBe('grid');
        expect(groupB.api.location.type).toBe('grid');
        expect(popoutGroups(harness.dockview)).toHaveLength(0);

        // Load the second window first (reverse order).
        windows[1].load();
        await flushMicrotasks();

        // Still waiting for the first window: no migration yet.
        expect(a1.api.group).toBe(groupA);
        expect(b1.api.group).toBe(groupB);
        expect(popoutGroups(harness.dockview)).toHaveLength(0);

        // Load the first window last -> atomic migration of both groups.
        windows[0].load();

        await expect(batch).resolves.toBe(true);

        // Layout subscribers observe the single complete new layout.
        expect(layoutSpy).toHaveBeenCalledTimes(1);
        expect(layoutSpy).toHaveBeenCalledWith();

        const popouts = popoutGroups(harness.dockview);
        expect(popouts).toHaveLength(2);

        // Each group keeps its tab order, active selection and panel instances.
        const popA = a1.api.group;
        const popB = b1.api.group;

        expect(popA).not.toBe(groupA);
        expect(popA.api.location.type).toBe('popout');
        expect(popA.panels.map((panel) => panel.id)).toEqual(['a1', 'a2']);
        expect(popA.activePanel?.id).toBe('a1');
        expect(a2.api.group).toBe(popA);

        expect(popB).not.toBe(groupB);
        expect(popB.api.location.type).toBe('popout');
        expect(popB.panels.map((panel) => panel.id)).toEqual(['b1', 'b2']);
        expect(popB.activePanel?.id).toBe('b2');
        expect(b2.api.group).toBe(popB);

        // Content renderer instances were not recreated.
        expect(harness.contents.get('a1')).toBeDefined();
        expect(harness.contents.get('a1')?.isDisposed).toBe(false);
        expect(harness.contents.get('a2')?.isDisposed).toBe(false);
        expect(harness.contents.get('b1')?.isDisposed).toBe(false);
        expect(harness.contents.get('b2')?.isDisposed).toBe(false);
        expect(harness.contents.get('a1')?.element.isConnected).toBe(true);

        // The panel content elements now live inside the popout window containers.
        const popoutContainers = Array.from(
            document.querySelectorAll('.dv-popout-window')
        );
        expect(popoutContainers.length).toBeGreaterThanOrEqual(2);
    });

    test('batch success works with the original auto-loading window mock', async () => {
        const harness = createHarness();
        const { a1, a2, groupA, groupB } = setupTwoGridGroups(harness.dockview);

        // The shared mock fires its `load` listener immediately, so this also
        // exercises the all-loaded migration path with the original window mock.
        window.open = () => setupMockWindow();

        await expect(
            harness.api.addPopoutGroups([groupA, groupB])
        ).resolves.toBe(true);

        expect(popoutGroups(harness.dockview)).toHaveLength(2);
        expect(a1.api.group.api.location.type).toBe('popout');
        expect(a2.api.group.api.location.type).toBe('popout');
        expect(a1.api.group.panels.map((panel) => panel.id)).toEqual([
            'a1',
            'a2',
        ]);
    });

    test('a grid group and a floating group can be batched together', async () => {
        const harness = createHarness();
        const { groupA } = setupTwoGridGroups(harness.dockview);

        const floating = harness.dockview.addPanel({
            id: 'f1',
            component: 'default',
            floating: true,
        });
        const floatingGroup = floating.api.group;
        expect(floatingGroup.api.location.type).toBe('floating');

        const windows = installControllableWindows(harness);

        const batch = harness.api.addPopoutGroups([groupA, floatingGroup]);
        expect(windows).toHaveLength(2);

        windows[0].load();
        windows[1].load();

        await expect(batch).resolves.toBe(true);

        expect(popoutGroups(harness.dockview)).toHaveLength(2);
        expect(floating.api.group.api.location.type).toBe('popout');
        expect(floating.api.group.panels.map((p) => p.id)).toEqual(['f1']);
    });

    test('fails when one window loads and another is blocked, closing all opened windows', async () => {
        const harness = createHarness();
        const { a1, groupA, b1, groupB } = setupTwoGridGroups(harness.dockview);

        const failSpy = jest.fn();
        harness.dockview.onDidOpenPopoutWindowFail(failSpy);

        // Second window (groupB) is blocked by the popup blocker.
        const windows = installControllableWindows(harness, {
            blockedIndices: [1],
        });

        const batch = harness.api.addPopoutGroups([groupA, groupB]);
        expect(windows).toHaveLength(1); // only the non-blocked call produced a mock

        // The first window loads successfully.
        windows[0].load();
        await flushMicrotasks();

        await expect(batch).resolves.toBe(false);

        // The successfully opened window is closed by the rollback.
        expect(windows[0].closed).toBe(true);
        expect(failSpy).toHaveBeenCalledTimes(1);

        // Nothing migrated; panels and active state stay in place.
        expect(popoutGroups(harness.dockview)).toHaveLength(0);
        expect(a1.api.group).toBe(groupA);
        expect(b1.api.group).toBe(groupB);
        expect(groupA.api.location.type).toBe('grid');
        expect(groupB.api.location.type).toBe('grid');
    });

    test('fails when a window load throws and closes the other windows', async () => {
        const harness = createHarness();
        const { groupA, groupB } = setupTwoGridGroups(harness.dockview);

        const windows = installControllableWindows(harness, {
            badDocumentIndices: [1],
        });

        const batch = harness.api.addPopoutGroups([groupA, groupB]);

        windows[0].load();
        windows[1].load();

        await expect(batch).resolves.toBe(false);
        expect(windows.every((window) => window.closed)).toBe(true);
        expect(popoutGroups(harness.dockview)).toHaveLength(0);
    });

    test('fails when a popup closes before it finishes loading', async () => {
        const harness = createHarness();
        const { groupA, groupB } = setupTwoGridGroups(harness.dockview);
        const windows = installControllableWindows(harness);

        const batch = harness.api.addPopoutGroups([groupA, groupB]);

        // First window closed early by the user/browser.
        windows[0].close();

        await expect(batch).resolves.toBe(false);
        // The second window opened by the batch is closed as well.
        expect(windows[1].closed).toBe(true);
        expect(popoutGroups(harness.dockview)).toHaveLength(0);
    });

    test('abort signal cancels the batch and a late load cannot migrate', async () => {
        const harness = createHarness();
        const { a1, a2, groupA, groupB } = setupTwoGridGroups(harness.dockview);
        const windows = installControllableWindows(harness);

        const layoutSpy = jest.fn();
        harness.dockview.onDidLayoutChange(layoutSpy);

        const controller = new AbortController();
        const batch = harness.api.addPopoutGroups([groupA, groupB], {
            signal: controller.signal,
        });

        expect(windows).toHaveLength(2);

        controller.abort();

        await expect(batch).resolves.toBe(false);
        expect(windows.every((window) => window.closed)).toBe(true);

        // Late loads arriving after cancellation must not move panels or notify.
        windows[0].load();
        windows[1].load();
        await flushMicrotasks(20);

        expect(popoutGroups(harness.dockview)).toHaveLength(0);
        expect(a1.api.group).toBe(groupA);
        expect(a2.api.group).toBe(groupA);
        expect(groupA.api.location.type).toBe('grid');
        expect(groupB.api.location.type).toBe('grid');
        expect(layoutSpy).not.toHaveBeenCalled();
    });

    test('an already aborted signal fails without opening windows', async () => {
        const harness = createHarness();
        const { groupA } = setupTwoGridGroups(harness.dockview);
        const openSpy = jest.spyOn(window, 'open');

        const controller = new AbortController();
        controller.abort();

        await expect(
            harness.api.addPopoutGroups([groupA], { signal: controller.signal })
        ).resolves.toBe(false);
        expect(openSpy).not.toHaveBeenCalled();

        openSpy.mockRestore();
    });

    test('moving a tab of a selected group while waiting cancels the batch and keeps the user change', async () => {
        const harness = createHarness();
        const { a2, groupA, groupB } = setupTwoGridGroups(harness.dockview);
        const windows = installControllableWindows(harness);

        const layoutSpy = jest.fn();
        harness.dockview.onDidLayoutChange(layoutSpy);

        const batch = harness.api.addPopoutGroups([groupA, groupB], {
            timeoutMs: 5000,
        });
        expect(windows).toHaveLength(2);

        // User drags/moves tab a2 from group A into group B while windows load.
        a2.api.moveTo({ group: groupB, position: 'center' });

        await expect(batch).resolves.toBe(false);

        // The user's edit is preserved: a2 now lives in group B.
        expect(a2.api.group).toBe(groupB);
        expect(groupB.panels.map((panel) => panel.id)).toEqual([
            'b1',
            'b2',
            'a2',
        ]);

        // Selected groups were not migrated.
        expect(popoutGroups(harness.dockview)).toHaveLength(0);
        expect(groupA.panels.map((panel) => panel.id)).toEqual(['a1']);
        expect(groupA.api.location.type).toBe('grid');
        expect(groupB.api.location.type).toBe('grid');

        // All batch windows were closed.
        expect(windows.every((window) => window.closed)).toBe(true);

        // Let the layout notification caused by the user's own tab move flush.
        await flushMicrotasks(20);
        const layoutCallsAfterCancel = layoutSpy.mock.calls.length;
        expect(layoutCallsAfterCancel).toBeGreaterThan(0); // the user's move is observed

        // Late loads do not migrate after the cancellation and must not emit
        // any additional layout notifications.
        windows[0].load();
        windows[1].load();
        await flushMicrotasks(20);

        expect(popoutGroups(harness.dockview)).toHaveLength(0);
        expect(layoutSpy.mock.calls.length).toBe(layoutCallsAfterCancel);
    });

    test('changes to an unselected group do not cancel the batch and are preserved', async () => {
        const harness = createHarness();
        const { groupA, groupB } = setupTwoGridGroups(harness.dockview);

        const c1 = harness.dockview.addPanel({
            id: 'c1',
            component: 'default',
            position: { direction: 'right' },
        });
        const groupC = c1.api.group;
        const c2 = harness.dockview.addPanel({
            id: 'c2',
            component: 'default',
            position: { referencePanel: 'c1', direction: 'within' },
        });

        const windows = installControllableWindows(harness);

        const batch = harness.api.addPopoutGroups([groupA, groupB]);
        expect(windows).toHaveLength(2);

        // Edit the unselected group C while waiting: add another tab to it.
        const c3 = harness.dockview.addPanel({
            id: 'c3',
            component: 'default',
            position: { referencePanel: 'c1', direction: 'within' },
        });
        expect(c3.api.group).toBe(groupC);

        windows[0].load();
        windows[1].load();

        await expect(batch).resolves.toBe(true);

        // Batch succeeded for A and B...
        expect(popoutGroups(harness.dockview)).toHaveLength(2);
        expect(groupA.api.location.type).toBe('grid'); // original ghost stays grid
        expect(groupB.api.location.type).toBe('grid');
        expect(groupA.panels).toHaveLength(0); // panels moved to popout groups

        // ...and the unselected group's edit was left untouched.
        expect(groupC.api.location.type).toBe('grid');
        expect(groupC.panels.map((panel) => panel.id)).toEqual([
            'c1',
            'c2',
            'c3',
        ]);
    });

    test('timeoutMs cancels the batch and closes windows when loads are late', async () => {
        jest.useFakeTimers();

        try {
            const harness = createHarness();
            const { groupA, groupB } = setupTwoGridGroups(harness.dockview);
            const windows = installControllableWindows(harness);

            const batch = harness.api.addPopoutGroups([groupA, groupB], {
                timeoutMs: 100,
            });
            expect(windows).toHaveLength(2);

            let settled = false;
            batch.then(() => {
                settled = true;
            });

            jest.advanceTimersByTime(99);
            await Promise.resolve();
            expect(settled).toBe(false);
            expect(windows.every((window) => !window.closed)).toBe(true);

            jest.advanceTimersByTime(1);

            await expect(batch).resolves.toBe(false);
            expect(settled).toBe(true);
            expect(windows.every((window) => window.closed)).toBe(true);
            expect(popoutGroups(harness.dockview)).toHaveLength(0);
        } finally {
            jest.useRealTimers();
        }
    });

    test('destroying the Dockview instance ends the wait, releases listeners and resolves false', async () => {
        const harness = createHarness();
        const { groupA, groupB } = setupTwoGridGroups(harness.dockview);
        const windows = installControllableWindows(harness);

        const batch = harness.api.addPopoutGroups([groupA, groupB]);
        expect(windows).toHaveLength(2);

        // Destroy the instance while the batch is still waiting.
        harness.dockview.dispose();
        harnesses.splice(harnesses.indexOf(harness), 1);

        await expect(batch).resolves.toBe(false);
        expect(windows.every((window) => window.closed)).toBe(true);

        // A late load after destruction must not migrate or throw.
        windows[0].load();
        windows[1].load();
        await flushMicrotasks(20);
    });

    test('after a successful batch, closing one popup re-docks its group while the other stays open', async () => {
        const harness = createHarness();
        const { a1, a2, b1, b2, groupA, groupB } = setupTwoGridGroups(
            harness.dockview
        );
        const windows = installControllableWindows(harness);

        const batch = harness.api.addPopoutGroups([groupA, groupB]);

        windows[0].load();
        windows[1].load();

        await expect(batch).resolves.toBe(true);

        const popA = a1.api.group;
        const popB = b1.api.group;
        expect(popA.api.location.type).toBe('popout');
        expect(popB.api.location.type).toBe('popout');

        // Close the first popup window: the existing re-dock logic returns
        // group A's tabs to its reference grid group.
        windows[0].close();

        expect(windows[0].closed).toBe(true);
        expect(a1.api.group).toBe(groupA);
        expect(a2.api.group).toBe(groupA);
        expect(groupA.api.location.type).toBe('grid');
        expect(groupA.panels.map((panel) => panel.id)).toEqual(['a1', 'a2']);
        expect(groupA.activePanel?.id).toBe('a1');

        // The other popup remains usable and open.
        expect(b1.api.group).toBe(popB);
        expect(b2.api.group).toBe(popB);
        expect(popB.api.location.type).toBe('popout');
        expect(windows[1].closed).toBe(false);

        // Closing the second popup re-docks group B as well.
        windows[1].close();

        expect(b1.api.group).toBe(groupB);
        expect(b2.api.group).toBe(groupB);
        expect(groupB.api.location.type).toBe('grid');
        expect(groupB.panels.map((panel) => panel.id)).toEqual(['b1', 'b2']);
        expect(groupB.activePanel?.id).toBe('b2');
    });

    describe('existing single-group popout, floating and re-dock behavior', () => {
        test('single addPopoutGroup still pops a grid group and preserves tabs', async () => {
            const container = document.createElement('div');
            document.body.appendChild(container);

            try {
                window.open = () => setupMockWindow();

                const dockview = new DockviewComponent(container, {
                    createComponent(options) {
                        if (options.name === 'default') {
                            return new TestContent(options.id, options.name);
                        }
                        throw new Error(`unsupported ${options.name}`);
                    },
                });
                dockview.layout(1000, 500);

                const panel1 = dockview.addPanel({
                    id: 'panel1',
                    component: 'default',
                });
                const panel2 = dockview.addPanel({
                    id: 'panel2',
                    component: 'default',
                    position: { referencePanel: panel1, direction: 'within' },
                });
                const panel3 = dockview.addPanel({
                    id: 'panel3',
                    component: 'default',
                    position: { direction: 'right' },
                });

                expect(await dockview.addPopoutGroup(panel2.group)).toBe(true);

                // panel1 and panel2 shared the popped group, so both move into
                // the popout window; panel3 belongs to an untouched grid group.
                expect(panel1.group.api.location.type).toBe('popout');
                expect(panel2.group.api.location.type).toBe('popout');
                expect(panel3.group.api.location.type).toBe('grid');
                expect(panel2.group.panels.map((p) => p.id)).toEqual([
                    'panel1',
                    'panel2',
                ]);

                dockview.dispose();
            } finally {
                container.remove();
            }
        });

        test('grid -> floating -> popout -> close returns to floating', async () => {
            const container = document.createElement('div');
            document.body.appendChild(container);

            try {
                const mockWindow = setupMockWindow();
                window.open = () => mockWindow;

                const dockview = new DockviewComponent(container, {
                    createComponent(options) {
                        if (options.name === 'default') {
                            return new TestContent(options.id, options.name);
                        }
                        throw new Error(`unsupported ${options.name}`);
                    },
                });
                dockview.layout(1000, 500);

                const panel1 = dockview.addPanel({
                    id: 'panel_1',
                    component: 'default',
                });
                const panel2 = dockview.addPanel({
                    id: 'panel_2',
                    component: 'default',
                    position: { referencePanel: panel1, direction: 'within' },
                });
                dockview.addPanel({
                    id: 'panel_3',
                    component: 'default',
                });

                dockview.addFloatingGroup(panel2);
                expect(panel2.group.api.location.type).toBe('floating');

                expect(await dockview.addPopoutGroup(panel2)).toBe(true);
                expect(panel2.group.api.location.type).toBe('popout');

                // Closing the popout window follows the existing re-dock path
                // and restores the floating arrangement.
                mockWindow.close();

                expect(panel2.group.api.location.type).toBe('floating');

                dockview.dispose();
            } finally {
                container.remove();
            }
        });

        test('DockviewApi.addPopoutGroup remains available', async () => {
            const harness = createHarness();
            window.open = () => setupMockWindow();

            const panel = harness.dockview.addPanel({
                id: 'api-pop',
                component: 'default',
            });

            expect(await harness.api.addPopoutGroup(panel)).toBe(true);
            expect(panel.api.group.api.location.type).toBe('popout');
        });
    });
});
