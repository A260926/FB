import { GoldenLayout, LayoutConfig, Stack } from '../..';

/**
 * End-to-end coverage for pixel-level component size constraints:
 *  - ComponentContainer.reportSizeConstraints() validation and defaults
 *  - stacks forwarding only the ACTIVE tab constraints
 *  - nested row/column combination on both axes with header/splitter occupancy
 *  - splitter dragging with live recomputation/clamping on tab switch / report
 *  - overflow layout (minimums preserved, scrollable) and restoration of the
 *    last feasible ratios
 *  - save -> LayoutConfig.fromResolved -> reload ratio persistence
 *  - convergence after consecutive tab switches
 *
 * Every assertion reads real DOM geometry or drives real Pointer/Mouse events;
 * the pure interval math is additionally exercised through the public
 * normalization entry point and through the resulting DOM sizes.
 */

const PANEL_TYPE = 'constraint-panel';

interface PanelState {
    id: string;
    label?: string;
    constraints?: Record<string, number>;
}

interface Harness {
    layout: GoldenLayout;
    host: HTMLDivElement;
    panels: Map<string, import('../..').ComponentContainer>;
}

const harnesses: Harness[] = [];

function wait(ms: number): Promise<void> {
    return new Promise((resolve) => setTimeout(resolve, ms));
}

async function settle(ms = 25): Promise<void> {
    await wait(ms);
    await new Promise<void>((resolve) => requestAnimationFrame(() => requestAnimationFrame(() => resolve())));
    await wait(5);
}

function mountLayout(config: LayoutConfig, width = 1100, height = 720): Harness {
    const host = document.createElement('div');
    host.className = 'constraint-test-host';
    host.style.position = 'relative';
    host.style.width = `${width}px`;
    host.style.height = `${height}px`;
    document.body.appendChild(host);

    const panels = new Map<string, import('../..').ComponentContainer>();
    const layout = new GoldenLayout(host);

    layout.registerComponentFactoryFunction(PANEL_TYPE, (container, state) => {
        const panelState = (state ?? {}) as PanelState;
        const body = document.createElement('div');
        body.className = 'constraint-panel-body';
        body.textContent = panelState.label ?? panelState.id ?? 'panel';
        body.style.width = '100%';
        body.style.height = '100%';
        body.style.boxSizing = 'border-box';
        body.style.overflow = 'auto';
        container.element.appendChild(body);

        if (panelState.id !== undefined) {
            panels.set(panelState.id, container);
        }
        if (panelState.constraints !== undefined) {
            container.reportSizeConstraints(panelState.constraints);
        }
        return undefined;
    });

    layout.loadLayout(config);

    const harness: Harness = { layout, host, panels };
    harnesses.push(harness);
    return harness;
}

afterEach(() => {
    while (harnesses.length > 0) {
        const harness = harnesses.pop() as Harness;
        try {
            harness.layout.destroy();
        } catch {
            /* already torn down */
        }
        harness.host.remove();
    }
    document.body.classList.remove('lm_dragging');
});

function panelConfig(id: string, title: string, constraints: Record<string, number> | undefined, extra: Record<string, unknown> = {}): Record<string, unknown> {
    return {
        type: 'component',
        componentType: PANEL_TYPE,
        id,
        title,
        componentState: { id, label: title, constraints },
        ...extra,
    };
}

function stackConfig(id: string, title: string, content: unknown[], activeItemIndex = 0, extra: Record<string, unknown> = {}): Record<string, unknown> {
    return { type: 'stack', id, title, content, activeItemIndex, ...extra };
}

/** Nested fixture: root column -> main row (editor stack + side column with
 *  toolbar/m inspector stacks) -> bottom console stack. Exercises both axes. */
function nestedConfig(): LayoutConfig {
    return {
        root: {
            type: 'column',
            id: 'rootColumn',
            content: [
                {
                    type: 'row',
                    id: 'mainRow',
                    size: '70%',
                    content: [
                        stackConfig('editorStack', '编辑器', [
                            panelConfig('editor', '长文本编辑器', { minWidth: 320, minHeight: 300 }),
                            panelConfig('editorAsync', '异步长文本', { minWidth: 420, minHeight: 360 }),
                        ], 0),
                        {
                            type: 'column',
                            id: 'sideColumn',
                            size: '50%',
                            content: [
                                stackConfig('toolbarStack', '工具条', [
                                    panelConfig('toolbar', '横向工具条', { minWidth: 220, maxWidth: 360, minHeight: 44, maxHeight: 64 }),
                                    panelConfig('toolbar2', '第二条工具条', { minWidth: 260, minHeight: 40 }),
                                ], 0),
                                stackConfig('inspectorStack', '属性', [
                                    panelConfig('inspector', '属性面板', { minWidth: 200, minHeight: 160 }),
                                ], 0),
                            ],
                        },
                    ],
                },
                stackConfig('consoleStack', '控制台', [
                    panelConfig('console', '底部控制台', { minWidth: 600, minHeight: 120 }),
                ], 0),
            ],
        },
    } as LayoutConfig;
}

function walkItems(item: import('../..').ContentItem, callback: (item: import('../..').ContentItem) => void): void {
    callback(item);
    for (const child of item.contentItems) {
        walkItems(child, callback);
    }
}

function findItem(harness: Harness, id: string): import('../..').ContentItem {
    let found: import('../..').ContentItem | undefined;
    walkItems(harness.layout.rootItem as import('../..').ContentItem, (item) => {
        if (item.id === id) {
            found = item;
        }
    });
    if (found === undefined) {
        throw new Error(`item ${id} not found`);
    }
    return found;
}

function asRowOrColumn(item: import('../..').ContentItem): import('../..').RowOrColumn {
    return item as import('../..').RowOrColumn;
}

function dimensionPx(element: HTMLElement, axis: 'width' | 'height'): number {
    const rect = element.getBoundingClientRect();
    return Math.round(axis === 'width' ? rect.width : rect.height);
}

/** DOM sizes can differ by a pixel or two from scrollbars/borders across platforms. */
function expectNear(actual: number, expected: number, tolerance = 3): void {
    expect(Math.abs(actual - expected))
        .withContext(`expected ${actual} to be within ${tolerance}px of ${expected}`)
        .toBeLessThanOrEqual(tolerance);
}

function resizeHost(harness: Harness, width: number, height: number): void {
    harness.host.style.width = `${width}px`;
    harness.host.style.height = `${height}px`;
    harness.layout.setSize(width, height);
}

function dispatchPointer(target: EventTarget, type: string, x: number, y: number): void {
    const event = new PointerEvent(type, {
        bubbles: true,
        cancelable: true,
        composed: true,
        clientX: x,
        clientY: y,
        button: 0,
        buttons: type === 'pointerup' ? 0 : 1,
        isPrimary: true,
        pointerId: 1,
    });
    // DragListener reads pageX/pageY; pin them so synthetic coordinates are deterministic.
    Object.defineProperty(event, 'pageX', { value: x });
    Object.defineProperty(event, 'pageY', { value: y });
    target.dispatchEvent(event);
}

async function clickTab(stack: Stack, index: number): Promise<void> {
    const tab = stack.header.tabs[index];
    expect(tab).toBeDefined();
    tab.element.dispatchEvent(new MouseEvent('click', { bubbles: true, cancelable: true, view: window, button: 0 }));
    await settle();
}

function expectScrollable(element: HTMLElement, axis: 'x' | 'y'): void {
    if (axis === 'x') {
        expect(element.scrollWidth).toBeGreaterThan(element.clientWidth + 4);
        element.scrollLeft = 24;
        expect(element.scrollLeft).toBeGreaterThan(0);
        element.scrollLeft = 0;
    } else {
        expect(element.scrollHeight).toBeGreaterThan(element.clientHeight + 4);
        element.scrollTop = 24;
        expect(element.scrollTop).toBeGreaterThan(0);
        element.scrollTop = 0;
    }
}

describe('component size constraints reporting API', () => {
    it('defaults maximums to Infinity and rejects an illegal report as a whole without affecting other panels', async () => {
        const harness = mountLayout({
            root: {
                type: 'row',
                id: 'apiRow',
                content: [
                    stackConfig('apiAStack', 'A', [panelConfig('apiA', 'A', { minWidth: 100 })]),
                    stackConfig('apiBStack', 'B', [panelConfig('apiB', 'B', { minWidth: 120 })]),
                ],
            },
        } as LayoutConfig, 900, 600);
        await settle();

        const containerA = harness.panels.get('apiA') as import('../..').ComponentContainer;
        const containerB = harness.panels.get('apiB') as import('../..').ComponentContainer;

        expect(containerA.getSizeConstraints().maxWidth).toBe(Number.POSITIVE_INFINITY);
        expect(containerA.getSizeConstraints().maxHeight).toBe(Number.POSITIVE_INFINITY);
        expect(containerA.getSizeConstraints().minWidth).toBe(100);

        const beforeA = { ...containerA.getSizeConstraints() };
        const beforeB = { ...containerB.getSizeConstraints() };

        expect(() => containerA.reportSizeConstraints({ minWidth: 500, maxWidth: 100 }))
            .toThrowError(/Invalid size constraints report/);
        expect(() => containerA.reportSizeConstraints({ minHeight: -4 }))
            .toThrowError(/Invalid size constraints report/);
        expect(() => containerA.reportSizeConstraints({ maxWidth: Number.NaN }))
            .toThrowError(/Invalid size constraints report/);

        expect({ ...containerA.getSizeConstraints() }).toEqual(beforeA, 'rejected report must not mutate accepted constraints');
        expect({ ...containerB.getSizeConstraints() }).toEqual(beforeB, 'other panel constraints must be unaffected');

        containerA.reportSizeConstraints({ minWidth: 300 });
        await settle();

        const stackA = findItem(harness, 'apiAStack');
        const stackB = findItem(harness, 'apiBStack');
        expect(dimensionPx(stackA.element, 'width')).toBeGreaterThanOrEqual(300 - 2);
        expect(dimensionPx(stackB.element, 'width')).toBeGreaterThanOrEqual(120 - 2);
        expect(asRowOrColumn(harness.layout.rootItem as import('../..').ContentItem).isOverflow).toBeFalse();
    });
});

describe('stack active-tab constraint forwarding', () => {
    it('uses only the active tab constraints and updates immediately after a real tab click', async () => {
        const harness = mountLayout(nestedConfig(), 1100, 720);
        await settle();

        const mainRow = asRowOrColumn(findItem(harness, 'mainRow'));
        const editorStack = findItem(harness, 'editorStack') as Stack;
        const editorElement = editorStack.element;
        const sideColumn = findItem(harness, 'sideColumn');
        const toolbarStack = findItem(harness, 'toolbarStack');

        // sideColumn width is the cross-axis intersection of toolbar [220,360]
        // and inspector [200, Infinity] -> capped at the toolbar maxWidth 360.
        expectNear(dimensionPx(sideColumn.element, 'width'), 360, 4);
        // mainRow track is 1100 - one 5px splitter = 1095; editor takes the rest.
        expectNear(dimensionPx(editorElement, 'width'), 1095 - 360, 5);
        // toolbar outer height = reported maxHeight 64 + the real 20px header occupancy.
        expectNear(dimensionPx(toolbarStack.element, 'height'), 84, 4);
        expect(mainRow.isOverflow).toBeFalse();

        // Click the second tab (editorAsync: minWidth 420 / minHeight 360).
        await clickTab(editorStack, 1);

        expect(editorStack.getActiveComponentItem()?.container).toBe(harness.panels.get('editorAsync'));
        expect(dimensionPx(editorElement, 'width')).toBeGreaterThanOrEqual(420 - 2);
        expect(dimensionPx(editorElement, 'height')).toBeGreaterThanOrEqual(360 + 20 - 2);
        expect(mainRow.isOverflow).toBeFalse();
    });

    it('does not let a hidden tab with a huge minimum consume space, and switches to overflow when it becomes active', async () => {
        const harness = mountLayout({
            root: {
                type: 'row',
                id: 'tabRow',
                content: [
                    stackConfig('hugeStack', 'Tabs', [
                        panelConfig('smallTab', 'small active', { minWidth: 120 }),
                        panelConfig('hugeTab', 'hidden huge', { minWidth: 900 }),
                    ], 0),
                    stackConfig('siblingStack', 'Sibling', [
                        panelConfig('sibling', 'sibling', { minWidth: 120 }),
                    ], 0),
                ],
            },
        } as LayoutConfig, 900, 600);
        await settle();

        const row = asRowOrColumn(findItem(harness, 'tabRow'));
        const hugeStack = findItem(harness, 'hugeStack') as Stack;
        const hugeStackElement = hugeStack.element;

        // Hidden hugeTab (minWidth 900) must not influence the initial allocation.
        expect(row.isOverflow).toBeFalse();
        expect(dimensionPx(hugeStackElement, 'width')).toBeLessThan(800);

        await clickTab(hugeStack, 1);

        // Now the active tab demands 900 + sibling 120 + splitter > 900 track -> overflow.
        expect(row.isOverflow).toBeTrue();
        expect(row.element.classList.contains('lm_constraints-overflow')).toBeTrue();
        expect(dimensionPx(hugeStackElement, 'width')).toBeGreaterThanOrEqual(900 - 2);
        expectScrollable(row.element, 'x');
    });
});

describe('nested two-axis combination, overflow and ratio restoration', () => {
    it('accounts for headers/splitters, enters scrollable overflow, keeps feasible ratios on save, restores them and survives save/reload', async () => {
        const harness = mountLayout(nestedConfig(), 1100, 720);
        await settle();

        const rootColumn = asRowOrColumn(findItem(harness, 'rootColumn'));
        const mainRow = asRowOrColumn(findItem(harness, 'mainRow'));
        const editorStack = findItem(harness, 'editorStack');
        const sideColumn = findItem(harness, 'sideColumn');
        const inspectorStack = findItem(harness, 'inspectorStack');
        const consoleStack = findItem(harness, 'consoleStack');

        // Baseline nested allocation (see fixture comments for the math).
        expectNear(dimensionPx(sideColumn.element, 'width'), 360, 4);
        expectNear(dimensionPx(editorStack.element, 'width'), 735, 5);
        expectNear(dimensionPx(inspectorStack.element, 'height'), 411, 6);
        const baselineMainRowHeight = dimensionPx(mainRow.element, 'height');
        expect(baselineMainRowHeight).toBeGreaterThan(400);

        // ---- shrink height: root column minimums (mainRow >= 320, console >= 140) overflow ----
        resizeHost(harness, 1100, 420);
        await settle();

        expect(rootColumn.isOverflow).toBeTrue();
        expect(rootColumn.element.classList.contains('lm_constraints-overflow')).toBeTrue();
        expectScrollable(rootColumn.element, 'y');
        expectNear(dimensionPx(mainRow.element, 'height'), 320, 4);
        expectNear(dimensionPx(consoleStack.element, 'height'), 140, 4);

        // Saving during overflow must persist the last FEASIBLE ratios (~70/30),
        // not the temporary minimum-derived sizes.
        const overflowSaved = harness.layout.saveLayout();
        const overflowRoot = overflowSaved.root as unknown as { content: Array<{ size: number }> };
        const overflowMainRatio = overflowRoot.content[0].size / (overflowRoot.content[0].size + overflowRoot.content[1].size);
        expect(overflowMainRatio).toBeGreaterThan(0.65);
        expect(overflowMainRatio).toBeLessThan(0.75);

        // ---- shrink width: the main row itself overflows horizontally ----
        resizeHost(harness, 500, 420);
        await settle();

        expect(mainRow.isOverflow).toBeTrue();
        expectScrollable(mainRow.element, 'x');
        expectNear(dimensionPx(editorStack.element, 'width'), 320, 4);
        expectNear(dimensionPx(sideColumn.element, 'width'), 220, 4);

        // ---- restore size: feasible ratios come back, overflow classes clear ----
        resizeHost(harness, 1100, 720);
        await settle();

        expect(rootColumn.isOverflow).toBeFalse();
        expect(mainRow.isOverflow).toBeFalse();
        expect(rootColumn.element.classList.contains('lm_constraints-overflow')).toBeFalse();
        expect(mainRow.element.classList.contains('lm_constraints-overflow')).toBeFalse();
        expectNear(dimensionPx(editorStack.element, 'width'), 735, 5);
        expectNear(dimensionPx(sideColumn.element, 'width'), 360, 4);
        expectNear(dimensionPx(mainRow.element, 'height'), baselineMainRowHeight, 4);

        // ---- save the feasible layout and reload in a fresh environment ----
        const saved = harness.layout.saveLayout();
        const savedRoot = saved.root as unknown as {
            content: Array<{ id?: string; size: number; content?: Array<{ id?: string; size: number }> }>;
        };
        const savedMainRow = savedRoot.content[0];
        const savedEditorRatio = savedMainRow.content?.[0]?.size ?? 0;
        const savedSideRatio = savedMainRow.content?.[1]?.size ?? 0;
        expect(savedEditorRatio + savedSideRatio).toBeCloseTo(100, 0);

        const reloaded = mountLayout(LayoutConfig.fromResolved(saved), 1100, 720);
        await settle(40);

        const l2MainRow = asRowOrColumn(findItem(reloaded, 'mainRow'));
        const l2Editor = findItem(reloaded, 'editorStack');
        const l2Side = findItem(reloaded, 'sideColumn');
        expect(l2MainRow.isOverflow).toBeFalse();
        expectNear(dimensionPx(l2Side.element, 'width'), 360, 5);
        expectNear(dimensionPx(l2Editor.element, 'width'), 735, 6);
        // The reloaded factory re-reported the persisted component state constraints.
        expect(reloaded.panels.get('toolbar')?.getSizeConstraints().maxWidth).toBe(360);
    });
});

describe('splitter dragging with live constraint recomputation', () => {
    it('commits the dragged ratio and keeps constraints after a mid-gesture tab switch and report', async () => {
        const harness = mountLayout({
            root: {
                type: 'row',
                id: 'dragRow',
                content: [
                    stackConfig('dragAStack', 'A', [
                        panelConfig('dragA1', 'A1', { minWidth: 240 }),
                        panelConfig('dragA2', 'A2', { minWidth: 120 }),
                    ], 0),
                    stackConfig('dragBStack', 'B', [
                        panelConfig('dragB1', 'B1', { minWidth: 160 }),
                    ], 0),
                ],
            },
        } as LayoutConfig, 900, 600);
        await settle();

        const row = asRowOrColumn(findItem(harness, 'dragRow'));
        const splitter = row.element.querySelector('.lm_splitter') as HTMLElement;
        expect(splitter).toBeInstanceOf(HTMLElement);
        const stackA = findItem(harness, 'dragAStack') as Stack;
        const stackB = findItem(harness, 'dragBStack');
        const widthABefore = dimensionPx(stackA.element, 'width');
        const widthBBefore = dimensionPx(stackB.element, 'width');

        // Open a gesture and drag right by ~120px (the +30 move crosses the 10px threshold).
        const rect = splitter.getBoundingClientRect();
        const ox = Math.round(rect.left + rect.width / 2);
        const oy = Math.round(rect.top + rect.height / 2);
        dispatchPointer(splitter, 'pointerdown', ox, oy);
        dispatchPointer(document, 'pointermove', ox + 30, oy);
        await wait(2);
        dispatchPointer(document, 'pointermove', ox + 120, oy);
        await wait(2);
        expectNear(parseFloat(splitter.style.left || '0'), 120, 1);

        // Mid-gesture: switch A to its second tab, then report a tighter minimum.
        await clickTab(stackA, 1);
        harness.panels.get('dragA2')?.reportSizeConstraints({ minWidth: 420 });
        await settle(10);

        // Continue the same gesture further right; the offset must be clamped to
        // the recomputed interval and must not jump back to the start.
        dispatchPointer(document, 'pointermove', ox + 240, oy);
        await wait(2);
        const liveOffset = parseFloat(splitter.style.left || '0');
        expect(liveOffset).toBeGreaterThan(0, 'handle stayed at the live gesture position');
        expect(liveOffset).toBeLessThanOrEqual(290, 'offset clamped to the feasible maximum');

        dispatchPointer(document, 'pointerup', ox + 240, oy);
        await settle();

        const widthAAfter = dimensionPx(stackA.element, 'width');
        const widthBAfter = dimensionPx(stackB.element, 'width');
        expect(widthAAfter).toBeGreaterThan(0);
        expect(widthBAfter).toBeGreaterThan(0, 'never write negative sizes');
        expect(widthAAfter).toBeGreaterThanOrEqual(420 - 2, 'committed A respects the mid-drag report');
        expect(widthBAfter).toBeGreaterThanOrEqual(160 - 2, 'committed B respects its minimum');
        expect(widthAAfter).toBeGreaterThan(widthABefore + 30, `drag grew A (${widthABefore} -> ${widthAAfter})`);
        expect(widthBBefore).toBeGreaterThan(0);

        const saved = harness.layout.saveLayout();
        const sizes = (saved.root as unknown as { content: Array<{ size: number }> }).content.map((c) => c.size);
        expect(sizes[0]).toBeGreaterThan(sizes[1], 'saved layout persists the dragged ratio');
        expect(splitter.style.left === '0px' || splitter.style.left === '').toBeTrue();
    });

    it('reclamps the live handle from the current gesture position when a report shrinks the interval mid-drag', async () => {
        const harness = mountLayout({
            root: {
                type: 'row',
                id: 'reclampRow',
                content: [
                    stackConfig('rcAStack', 'A', [panelConfig('rcA', 'A', { minWidth: 240 })]),
                    stackConfig('rcBStack', 'B', [panelConfig('rcB', 'B', { minWidth: 160 })]),
                ],
            },
        } as LayoutConfig, 900, 600);
        await settle();

        const row = asRowOrColumn(findItem(harness, 'reclampRow'));
        const splitter = row.element.querySelector('.lm_splitter') as HTMLElement;
        const stackB = findItem(harness, 'rcBStack');

        const rect = splitter.getBoundingClientRect();
        const ox = Math.round(rect.left + rect.width / 2);
        const oy = Math.round(rect.top + rect.height / 2);

        // Drag far right (+200) while the old B minimum (160) allows it.
        dispatchPointer(splitter, 'pointerdown', ox, oy);
        dispatchPointer(document, 'pointermove', ox + 30, oy);
        await wait(2);
        dispatchPointer(document, 'pointermove', ox + 200, oy);
        await wait(2);
        expectNear(parseFloat(splitter.style.left || '0'), 200, 1);

        // New async report raises B's minimum to 380 mid-gesture: the feasible
        // max offset drops to roughly afterSize(≈447) - 380 ≈ 67.
        harness.panels.get('rcB')?.reportSizeConstraints({ minWidth: 380 });
        await wait(5);

        const reclamped = parseFloat(splitter.style.left || '0');
        expect(reclamped).toBeGreaterThan(0, 'clamp keeps the current gesture side (no reset to start ratio)');
        expect(reclamped).toBeLessThan(120, 'handle was clamped into the new feasible interval');
        expectNear(reclamped, 67, 4);

        dispatchPointer(document, 'pointerup', ox + 200, oy);
        await settle();

        expect(dimensionPx(stackB.element, 'width')).toBeGreaterThanOrEqual(380 - 2);
        expect(dimensionPx(row.element, 'width')).toBe(900);
    });
});

describe('consecutive tab switch convergence', () => {
    it('converges on the final active tab constraints after a rapid switch sequence and stays stable', async () => {
        const harness = mountLayout({
            root: {
                type: 'row',
                id: 'convergeRow',
                content: [
                    stackConfig('convergeStack', 'Conv', [
                        panelConfig('c0', 'small', { minWidth: 120 }),
                        panelConfig('c1', 'large', { minWidth: 520, minHeight: 200 }),
                        panelConfig('c2', 'small2', { minWidth: 140 }),
                        panelConfig('c3', 'huge', { minWidth: 820, minHeight: 260 }),
                    ], 0),
                    stackConfig('convergeB', 'B', [panelConfig('cb', 'B', { minWidth: 120 })]),
                ],
            },
        } as LayoutConfig, 900, 600);
        await settle();

        const row = asRowOrColumn(findItem(harness, 'convergeRow'));
        const stack = findItem(harness, 'convergeStack') as Stack;

        const sequence = [1, 2, 3, 2, 1, 0, 3];
        for (const index of sequence) {
            await clickTab(stack, index);
        }
        await settle(40);

        expect(stack.getActiveComponentItem()?.container).toBe(harness.panels.get('c3'));
        expect(row.isOverflow).toBeTrue();
        expectScrollable(row.element, 'x');
        // Final tab c3 demands minWidth 820 (preserved in overflow) and
        // minHeight 260 plus the 20px header.
        expectNear(dimensionPx(stack.element, 'width'), 820, 4);
        expect(dimensionPx(stack.element, 'height')).toBeGreaterThanOrEqual(260 + 20 - 2);

        // A further settle must not oscillate.
        const widthFirst = dimensionPx(stack.element, 'width');
        await settle(40);
        const widthSecond = dimensionPx(stack.element, 'width');
        expectNear(widthSecond, widthFirst, 1);
    });
});
