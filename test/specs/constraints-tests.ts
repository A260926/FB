import {
    ComponentContainer,
    ComponentItem,
    ComponentItemConfig,
    ContentItem,
    ConstraintReportError,
    GoldenLayout,
    LayoutConfig,
    RowOrColumn,
    SizeConstraints,
    Stack,
} from '../..';

/**
 * End-to-end tests for pixel-level component size constraints:
 *  - ComponentContainer.reportSizeConstraints() API and atomic rejection
 *  - stack forwarding only the active tab's constraints
 *  - two-axis composition through nested row/column, including header and
 *    splitter occupancy
 *  - real DOM (getBoundingClientRect) sizes, controlled resizing and the
 *    scrollable overflow layout with ratio restoration
 *  - real PointerEvent splitter dragging, save -> fromResolved -> reload ratios
 *  - re-clamping from the current gesture when a tab is switched mid-drag
 *  - convergence after consecutive tab switches
 *
 * These run under Karma + ChromeHeadless (see karma.conf.js). A parallel
 * Node/jsdom scenario harness lives in constraints-lab/run-jsdom-tests.js.
 */

interface PanelConstraintSpec {
    minWidth?: number;
    maxWidth?: number;
    minHeight?: number;
    maxHeight?: number;
}

interface PanelState {
    panelId?: string;
    constraints?: PanelConstraintSpec;
    lines?: number;
}

interface PanelController {
    container: ComponentContainer;
    report: (report: PanelConstraintSpec) => SizeConstraints;
}

interface ConstraintBearer {
    getSizeConstraints(): SizeConstraints;
}

interface SizeBearer {
    size: number;
}

interface SavedConfigNode {
    size?: number;
    content?: SavedConfigNode[];
}

interface SavedLayoutLike {
    root?: SavedConfigNode;
}

interface Lab {
    layout: GoldenLayout;
    host: HTMLElement;
    panels: Map<string, PanelController>;
}

function panelConfig(panelId: string, title: string, constraints: PanelConstraintSpec): ComponentItemConfig {
    return {
        type: 'component',
        componentType: 'constraintsPanel',
        title,
        componentState: { panelId, constraints },
    };
}

function nestedConfig(): LayoutConfig {
    return {
        root: {
            type: 'column',
            id: 'root-col',
            size: '100%',
            content: [
                {
                    type: 'row',
                    id: 'top-row',
                    size: '18%',
                    content: [
                        {
                            type: 'stack',
                            id: 'tools-a',
                            size: '58%',
                            content: [panelConfig('tools-a', 'Tool Bar A', { minWidth: 420, minHeight: 44, maxHeight: 56 })],
                        },
                        {
                            type: 'stack',
                            id: 'tools-b',
                            size: '42%',
                            content: [panelConfig('tools-b', 'Tool Bar B', { minWidth: 300, minHeight: 44, maxHeight: 56 })],
                        },
                    ],
                },
                {
                    type: 'row',
                    id: 'main-row',
                    size: '82%',
                    content: [
                        {
                            type: 'column',
                            id: 'docs-col',
                            size: '70%',
                            content: [
                                {
                                    type: 'stack',
                                    id: 'doc-1',
                                    size: '60%',
                                    activeItemIndex: 0,
                                    content: [
                                        panelConfig('doc1-a', 'Long Text A', { minWidth: 260, minHeight: 320 }),
                                        panelConfig('doc1-b', 'Wide Tool Tab B', { minWidth: 520, minHeight: 120 }),
                                        panelConfig('doc1-c', 'Tall Text Tab C', { minWidth: 300, minHeight: 420 }),
                                    ],
                                },
                                {
                                    type: 'stack',
                                    id: 'doc-2',
                                    size: '40%',
                                    content: [panelConfig('doc-2', 'Long Text C2', { minWidth: 220, minHeight: 220 })],
                                },
                            ],
                        },
                        {
                            type: 'stack',
                            id: 'inspector',
                            size: '30%',
                            content: [panelConfig('inspector', 'Inspector', { minWidth: 240, minHeight: 200 })],
                        },
                    ],
                },
            ],
        },
    };
}

function dragConfig(): LayoutConfig {
    return {
        root: {
            type: 'row',
            id: 'drag-row',
            content: [
                {
                    type: 'stack',
                    id: 'drag-a',
                    size: '50%',
                    content: [
                        {
                            type: 'component',
                            componentType: 'constraintsPanel',
                            title: 'Drag A',
                            componentState: { panelId: 'da', constraints: { minWidth: 200, minHeight: 100 } },
                        },
                    ],
                },
                {
                    type: 'stack',
                    id: 'drag-b',
                    size: '50%',
                    content: [
                        {
                            type: 'component',
                            componentType: 'constraintsPanel',
                            title: 'Drag B',
                            componentState: { panelId: 'db', constraints: { minWidth: 150, minHeight: 100 } },
                        },
                    ],
                },
            ],
        },
    };
}

function createHost(width: number, height: number): HTMLElement {
    const host = document.createElement('div');
    host.className = 'ct-host';
    host.style.width = `${width}px`;
    host.style.height = `${height}px`;
    document.body.appendChild(host);
    return host;
}

function registerPanels(layout: GoldenLayout, panels: Map<string, PanelController>): void {
    layout.registerComponentFactoryFunction('constraintsPanel', (container: ComponentContainer, state?: unknown) => {
        const panelState = (state ?? {}) as PanelState;
        const body = document.createElement('div');
        body.className = 'ct-panel-body';
        const spec = panelState.constraints ?? {};

        if (spec.maxHeight !== undefined || (panelState.panelId ?? '').startsWith('tools')) {
            for (let i = 0; i < 8; i++) {
                const button = document.createElement('span');
                button.className = 'ct-tool-button';
                button.textContent = `B${i + 1}`;
                body.appendChild(button);
            }
        } else {
            const lineCount = panelState.lines ?? 10;
            for (let i = 0; i < lineCount; i++) {
                const line = document.createElement('div');
                line.className = 'ct-text-line';
                line.textContent = `${panelState.panelId ?? 'panel'} line ${i + 1}`;
                body.appendChild(line);
            }
        }
        container.element.appendChild(body);

        const controller: PanelController = {
            container,
            report: (report: PanelConstraintSpec): SizeConstraints => container.reportSizeConstraints(report),
        };
        if (panelState.panelId !== undefined) {
            panels.set(panelState.panelId, controller);
        }
        if (panelState.constraints !== undefined) {
            container.reportSizeConstraints(panelState.constraints);
        }
        return undefined;
    });
}

function createLab(width = 1100, height = 720, config?: LayoutConfig): Lab {
    const host = createHost(width, height);
    const layout = new GoldenLayout(host);
    const panels = new Map<string, PanelController>();
    registerPanels(layout, panels);
    layout.loadLayout(config ?? nestedConfig());
    return { layout, host, panels };
}

function walkItems(item: ContentItem, callback: (item: ContentItem) => void): void {
    callback(item);
    for (const child of item.contentItems) {
        walkItems(child, callback);
    }
}

function findItem(layout: GoldenLayout, id: string): ContentItem {
    let match: ContentItem | undefined;
    walkItems(layout.rootItem as ContentItem, (item) => {
        if (item.id === id) {
            match = item;
        }
    });
    if (match === undefined) {
        throw new Error(`content item with id "${id}" not found`);
    }
    return match;
}

function constraintsOf(item: ContentItem): SizeConstraints {
    return (item as unknown as ConstraintBearer).getSizeConstraints();
}

/** `size` is an internal field on ContentItem; read it structurally for assertions. */
function itemSize(item: ContentItem): number {
    return (item as unknown as SizeBearer).size;
}

function rectWidth(element: HTMLElement): number {
    return element.getBoundingClientRect().width;
}

function rectHeight(element: HTMLElement): number {
    return element.getBoundingClientRect().height;
}

const wait = (ms: number): Promise<void> => new Promise((resolve) => setTimeout(resolve, ms));

async function settleFrames(): Promise<void> {
    await new Promise<void>((resolve) => {
        requestAnimationFrame(() => requestAnimationFrame(() => resolve()));
    });
    await wait(25);
}

function firePointer(type: string, target: EventTarget, x: number, y: number): void {
    const event = new PointerEvent(type, {
        bubbles: true,
        cancelable: true,
        composed: true,
        clientX: x,
        clientY: y,
        isPrimary: true,
    });
    // DragListener gates on isPrimary and computes cumulative deltas from
    // pageX/pageY. Native Chrome wires these from the init dictionary; define
    // them explicitly too so the simulation is robust in lightweight DOMs.
    Object.defineProperty(event, 'isPrimary', { value: true });
    Object.defineProperty(event, 'pageX', { value: x });
    Object.defineProperty(event, 'pageY', { value: y });
    target.dispatchEvent(event);
}

function splitterCenter(splitter: HTMLElement): { x: number; y: number } {
    const rect = splitter.getBoundingClientRect();
    return { x: rect.left + rect.width / 2, y: rect.top + rect.height / 2 };
}

function parsedStyleOffset(splitter: HTMLElement, axis: 'width' | 'height'): number {
    const value = axis === 'width' ? splitter.style.left : splitter.style.top;
    return parseFloat(value || '0') || 0;
}

describe('ComponentContainer size constraints', () => {
    let labs: Lab[] = [];

    beforeEach(() => {
        window.scrollTo(0, 0);
        labs = [];
    });

    afterEach(() => {
        for (const lab of labs) {
            try {
                lab.layout.destroy();
            } catch {
                // ignore cleanup errors between specs
            }
            lab.host.remove();
        }
        labs = [];
    });

    function track(lab: Lab): Lab {
        labs.push(lab);
        return lab;
    }

    function panelOf(lab: Lab, panelId: string): PanelController {
        const panel = lab.panels.get(panelId);
        if (panel === undefined) {
            throw new Error(`panel controller "${panelId}" was not registered`);
        }
        return panel;
    }

    it('defaults maximums to Infinity and exposes the reported constraints', () => {
        const lab = track(createLab(800, 600, {
            root: {
                type: 'stack',
                id: 'plain-stack',
                content: [
                    {
                        type: 'component',
                        componentType: 'constraintsPanel',
                        title: 'Plain',
                        componentState: { panelId: 'plain' },
                    },
                ],
            },
        } as LayoutConfig));

        const plain = panelOf(lab, 'plain').container;
        expect(plain.sizeConstraints).toEqual({
            minWidth: 0,
            maxWidth: Number.POSITIVE_INFINITY,
            minHeight: 0,
            maxHeight: Number.POSITIVE_INFINITY,
        });

        const next = plain.reportSizeConstraints({ minWidth: 120, minHeight: 80 });
        expect(next.minWidth).toBe(120);
        expect(next.maxWidth).toBe(Number.POSITIVE_INFINITY);
        expect(plain.sizeConstraints.minHeight).toBe(80);
    });

    it('rejects an illegal report atomically without affecting other panels', () => {
        const lab = track(createLab());
        const docA = panelOf(lab, 'doc1-a').container;
        const before = docA.sizeConstraints;

        let eventPayload: SizeConstraints | undefined;
        docA.on('sizeConstraintsChanged', (constraints) => {
            eventPayload = constraints;
        });

        expect(() => docA.reportSizeConstraints({ minWidth: 9999, maxWidth: 10 }))
            .toThrowError(ConstraintReportError);
        expect(docA.sizeConstraints).toBe(before);
        expect(docA.sizeConstraints.minWidth).toBe(260);
        expect(eventPayload).toBeUndefined();

        expect(() => docA.reportSizeConstraints({ minHeight: Number.NaN })).toThrowError(ConstraintReportError);
        expect(() => docA.reportSizeConstraints({ maxWidth: -4 })).toThrowError(ConstraintReportError);
        expect(() => docA.reportSizeConstraints({ minWidth: 'wide' as unknown as number }))
            .toThrowError(ConstraintReportError);
        expect(docA.sizeConstraints.minHeight).toBe(320);

        const inspector = panelOf(lab, 'inspector');
        expect(inspector.container.sizeConstraints.minWidth).toBe(240);
        inspector.report({ minWidth: 280, minHeight: 210 });
        expect(inspector.container.sizeConstraints.minWidth).toBe(280);
        expect(inspector.container.sizeConstraints.minHeight).toBe(210);

        const accepted = docA.reportSizeConstraints({ minWidth: 300, minHeight: 340, maxWidth: 900 });
        expect(accepted.minWidth).toBe(300);
        expect(eventPayload?.minWidth).toBe(300);
    });

    it('composes constraints along both axes counting header and splitter pixels', () => {
        const lab = track(createLab());

        const toolsA = findItem(lab.layout, 'tools-a');
        const toolsB = findItem(lab.layout, 'tools-b');
        const topRow = findItem(lab.layout, 'top-row');
        const doc1 = findItem(lab.layout, 'doc-1');
        const doc2 = findItem(lab.layout, 'doc-2');
        const docsCol = findItem(lab.layout, 'docs-col');
        const inspector = findItem(lab.layout, 'inspector');
        const mainRow = findItem(lab.layout, 'main-row');
        const rootCol = findItem(lab.layout, 'root-col');

        // Stack adds the real 20px top header to the height axis.
        expect(constraintsOf(toolsA)).toEqual({
            minWidth: 420, maxWidth: Number.POSITIVE_INFINITY, minHeight: 64, maxHeight: 76,
        });
        expect(constraintsOf(toolsB)).toEqual({
            minWidth: 300, maxWidth: Number.POSITIVE_INFINITY, minHeight: 64, maxHeight: 76,
        });
        // Row sums main-axis widths plus one 5px splitter; cross height intersects maxes.
        expect(constraintsOf(topRow)).toEqual({
            minWidth: 725, maxWidth: Number.POSITIVE_INFINITY, minHeight: 64, maxHeight: 76,
        });
        // doc-1 active tab A only.
        expect(constraintsOf(doc1)).toEqual({
            minWidth: 260, maxWidth: Number.POSITIVE_INFINITY, minHeight: 340, maxHeight: Number.POSITIVE_INFINITY,
        });
        expect(constraintsOf(doc2).minHeight).toBe(240);
        // Column sums heights (340 + 240 + 5 splitter); cross width takes the max.
        expect(constraintsOf(docsCol)).toEqual({
            minWidth: 260, maxWidth: Number.POSITIVE_INFINITY, minHeight: 585, maxHeight: Number.POSITIVE_INFINITY,
        });
        expect(constraintsOf(inspector)).toEqual({
            minWidth: 240, maxWidth: Number.POSITIVE_INFINITY, minHeight: 220, maxHeight: Number.POSITIVE_INFINITY,
        });
        // Main row sums widths (260 + 240 + 5); cross height is the max child min.
        expect(constraintsOf(mainRow)).toEqual({
            minWidth: 505, maxWidth: Number.POSITIVE_INFINITY, minHeight: 585, maxHeight: Number.POSITIVE_INFINITY,
        });
        // Root column sums heights (64 + 585 + 5); cross width is max(725, 505).
        expect(constraintsOf(rootCol)).toEqual({
            minWidth: 725, maxWidth: Number.POSITIVE_INFINITY, minHeight: 654, maxHeight: Number.POSITIVE_INFINITY,
        });
    });

    it('checks real DOM sizes honor the reported minimums at 1100x720', () => {
        const lab = track(createLab(1100, 720));
        const rootCol = findItem(lab.layout, 'root-col');
        const topRow = findItem(lab.layout, 'top-row');
        const mainRow = findItem(lab.layout, 'main-row');
        const docsCol = findItem(lab.layout, 'docs-col');
        const inspector = findItem(lab.layout, 'inspector');
        const doc1 = findItem(lab.layout, 'doc-1');
        const doc2 = findItem(lab.layout, 'doc-2');

        expect(lab.layout.constraintOverflow.overflowX).toBeFalse();
        expect(lab.layout.constraintOverflow.overflowY).toBeFalse();
        expect(rectWidth(rootCol.element)).toBeGreaterThanOrEqual(1096);
        expect(rectHeight(rootCol.element)).toBeGreaterThanOrEqual(716);

        // The top row's cross max (56 content + 20 header = 76) caps it; the
        // remaining height goes to the main row.
        expect(rectHeight(topRow.element)).toBeLessThanOrEqual(82);
        expect(rectHeight(mainRow.element)).toBeGreaterThanOrEqual(630);

        expect(rectWidth(docsCol.element)).toBeGreaterThan(700);
        expect(rectWidth(inspector.element)).toBeGreaterThan(280);
        expect(rectHeight(doc1.element)).toBeGreaterThan(360);
        expect(rectHeight(doc2.element)).toBeGreaterThan(240);

        // Active component content boxes meet their reports in real layout.
        const activeDoc1 = (doc1 as Stack).getActiveComponentItem() as ComponentItem;
        const activeDoc2 = (doc2 as Stack).getActiveComponentItem() as ComponentItem;
        const activeInspector = (inspector as Stack).getActiveComponentItem() as ComponentItem;
        expect(rectHeight(activeDoc1.container.element)).toBeGreaterThanOrEqual(320 - 2);
        expect(rectHeight(activeDoc2.container.element)).toBeGreaterThanOrEqual(220 - 2);
        expect(rectWidth(activeInspector.container.element)).toBeGreaterThanOrEqual(240 - 2);

        // Hidden tab B's large report must not have influenced the layout.
        expect(constraintsOf(doc1).minWidth).toBe(260);
    });

    it('forwards only the active tab constraints and updates immediately on switch', async () => {
        const lab = track(createLab(1100, 720));
        const doc1 = findItem(lab.layout, 'doc-1') as Stack;
        const docsCol = findItem(lab.layout, 'docs-col');
        const tabB = doc1.contentItems[1] as ComponentItem;
        const tabC = doc1.contentItems[2] as ComponentItem;
        const tabA = doc1.contentItems[0] as ComponentItem;

        expect(doc1.getActiveComponentItem()).toBe(tabA);
        expect(constraintsOf(doc1).minWidth).toBe(260);
        expect(constraintsOf(docsCol).minWidth).toBe(260);
        expect(panelOf(lab, 'doc1-b').container.sizeConstraints.minWidth).toBe(520);

        doc1.setActiveComponentItem(tabB, false);
        await settleFrames();
        expect(constraintsOf(doc1).minWidth).toBe(520);
        expect(constraintsOf(doc1).minHeight).toBe(140);
        expect(constraintsOf(docsCol).minWidth).toBe(520);
        expect(lab.layout.constraintOverflow.overflowX).toBeFalse();
        expect(rectWidth(doc1.element)).toBeGreaterThanOrEqual(520 - 4);

        doc1.setActiveComponentItem(tabC, false);
        await settleFrames();
        expect(constraintsOf(doc1).minHeight).toBe(440);
        expect(constraintsOf(docsCol).minHeight).toBe(685);

        doc1.setActiveComponentItem(tabA, false);
        await settleFrames();
        expect(constraintsOf(doc1)).toEqual({
            minWidth: 260, maxWidth: Number.POSITIVE_INFINITY, minHeight: 340, maxHeight: Number.POSITIVE_INFINITY,
        });
        expect(constraintsOf(docsCol).minHeight).toBe(585);
    });

    it('enters explicit scrollable overflow below the minimums and restores ratios when feasible', async () => {
        const lab = track(createLab(1100, 720));
        const rootCol = findItem(lab.layout, 'root-col');
        const topRow = findItem(lab.layout, 'top-row');
        const mainRow = findItem(lab.layout, 'main-row');
        const docsCol = findItem(lab.layout, 'docs-col');
        const inspector = findItem(lab.layout, 'inspector');

        const restored = {
            topHeight: rectHeight(topRow.element),
            mainHeight: rectHeight(mainRow.element),
            docsWidth: rectWidth(docsCol.element),
            inspectorWidth: rectWidth(inspector.element),
        };
        expect(restored.topHeight).toBeGreaterThan(70);

        // Shrink the controlled host below the aggregated 725 x 654 minimum.
        lab.host.style.width = '500px';
        lab.host.style.height = '400px';
        lab.layout.setSize(500, 400);
        await settleFrames();

        const state = lab.layout.constraintOverflow;
        expect(state.overflowX).toBeTrue();
        expect(state.overflowY).toBeTrue();
        expect(state.requiredWidth).toBe(725);
        expect(state.requiredHeight).toBe(654);
        expect(lab.host.classList.contains('lm_constraints_overflow')).toBeTrue();
        expect(lab.host.style.overflowX).toBe('auto');
        expect(lab.host.style.overflowY).toBe('auto');
        // Real browser scrolling: the enlarged root overflows the host.
        expect(lab.host.scrollWidth).toBeGreaterThanOrEqual(720);
        expect(lab.host.scrollHeight).toBeGreaterThanOrEqual(650);
        expect(rectWidth(rootCol.element)).toBeGreaterThanOrEqual(721);
        expect(rectHeight(rootCol.element)).toBeGreaterThanOrEqual(650);

        // Minimums are preserved on real DOM boxes.
        const toolsA = findItem(lab.layout, 'tools-a');
        const toolsB = findItem(lab.layout, 'tools-b');
        const doc1 = findItem(lab.layout, 'doc-1') as Stack;
        expect(rectWidth(toolsA.element)).toBeGreaterThanOrEqual(416);
        expect(rectWidth(toolsB.element)).toBeGreaterThanOrEqual(296);
        expect(rectHeight((doc1.getActiveComponentItem() as ComponentItem).container.element))
            .toBeGreaterThanOrEqual(318);
        expect(rectWidth(inspector.element)).toBeGreaterThanOrEqual(236);

        // Overflow must not rewrite the saved percentage ratios.
        const overflowConfig = lab.layout.saveLayout() as unknown as SavedLayoutLike;
        const savedRoot = overflowConfig.root as SavedConfigNode;
        const savedMainRow = savedRoot.content?.[1] as SavedConfigNode;
        const savedDocs = (savedMainRow.content?.[0] as SavedConfigNode);
        expect(Math.abs((savedMainRow.size ?? 0) - 82)).toBeLessThan(1e-9);
        expect(Math.abs((savedDocs.size ?? 0) - 70)).toBeLessThan(1e-9);

        // Grow back: feasible again and the last feasible ratios return.
        lab.host.style.width = '1100px';
        lab.host.style.height = '720px';
        lab.layout.setSize(1100, 720);
        await settleFrames();
        expect(lab.layout.constraintOverflow.overflowX).toBeFalse();
        expect(lab.layout.constraintOverflow.overflowY).toBeFalse();
        expect(lab.host.classList.contains('lm_constraints_overflow')).toBeFalse();
        expect(lab.host.style.overflowX).toBe('');
        expect(rectHeight(topRow.element)).toBeCloseTo(restored.topHeight, 0);
        expect(rectHeight(mainRow.element)).toBeCloseTo(restored.mainHeight, 0);
        expect(rectWidth(docsCol.element)).toBeCloseTo(restored.docsWidth, 0);
        expect(rectWidth(inspector.element)).toBeCloseTo(restored.inspectorWidth, 0);
    });

    it('drags a splitter with real pointer events, saves ratios and restores them after reload', async () => {
        const lab = track(createLab(1000, 600, dragConfig()));
        const row = findItem(lab.layout, 'drag-row') as RowOrColumn;
        const a = findItem(lab.layout, 'drag-a');
        const b = findItem(lab.layout, 'drag-b');
        const splitter = row.element.querySelectorAll('.lm_splitter')[0] as HTMLElement;

        const center = splitterCenter(splitter);
        firePointer('pointerdown', splitter, center.x, center.y);
        firePointer('pointermove', document, center.x + 120, center.y);
        await wait(10);
        firePointer('pointermove', document, center.x + 150, center.y);
        await wait(10);
        expect(parsedStyleOffset(splitter, 'width')).toBeGreaterThan(140);
        firePointer('pointerup', document, center.x + 150, center.y);
        await settleFrames();

        const sizeA = itemSize(a);
        const sizeB = itemSize(b);
        const committedRatio = sizeA / (sizeA + sizeB);
        expect(committedRatio).toBeGreaterThan(0.64);
        expect(committedRatio).toBeLessThan(0.66);
        expect(splitter.style.left).toBe('0px');
        expect(rectWidth(a.element)).toBeGreaterThan(620);
        expect(rectWidth(b.element)).toBeGreaterThan(300);

        const saved = lab.layout.saveLayout();
        const savedLike = saved as unknown as SavedLayoutLike;
        const savedNodes = (savedLike.root as SavedConfigNode).content ?? [];
        const savedSizeA = savedNodes[0]?.size ?? 0;
        const savedSizeB = savedNodes[1]?.size ?? 0;
        const savedARatio = savedSizeA / (savedSizeA + savedSizeB);
        expect(Math.abs(savedARatio - committedRatio)).toBeLessThan(1e-9);

        // Simulate persistence (JSON) and the documented resolved->config conversion.
        const persisted = JSON.parse(JSON.stringify(saved)) as typeof saved;
        const reloadConfig = LayoutConfig.fromResolved(persisted);

        const reloaded = track(createLab(1000, 600, reloadConfig));
        const a2 = findItem(reloaded.layout, 'drag-a');
        const b2 = findItem(reloaded.layout, 'drag-b');
        const reloadedRatio = rectWidth(a2.element) / (rectWidth(a2.element) + rectWidth(b2.element));
        expect(Math.abs(reloadedRatio - committedRatio)).toBeLessThan(0.02);
        expect(rectWidth(a2.element)).toBeGreaterThan(620);
        expect(rectWidth(b2.element)).toBeGreaterThan(300);
    });

    it('recomputes the feasible interval from the current gesture when switching tabs mid-drag', async () => {
        const lab = track(createLab(1100, 720));
        const mainRow = findItem(lab.layout, 'main-row') as RowOrColumn;
        const docsCol = findItem(lab.layout, 'docs-col');
        const inspector = findItem(lab.layout, 'inspector');
        const doc1 = findItem(lab.layout, 'doc-1') as Stack;
        const tabB = doc1.contentItems[1] as ComponentItem; // minWidth 520

        // The main row's OWN splitter is a direct child; querySelectorAll would
        // also return the nested docs-column splitter (earlier in document order).
        const splitter = Array.from(mainRow.element.children)
            .find((child) => child.classList.contains('lm_splitter')) as HTMLElement;
        expect(splitter).toBeDefined();
        const center = splitterCenter(splitter);

        // Begin a leftward gesture that clamps the docs side to tab A's min (260).
        firePointer('pointerdown', splitter, center.x, center.y);
        firePointer('pointermove', document, center.x - 600, center.y);
        await wait(15);
        const offsetBeforeSwitch = parsedStyleOffset(splitter, 'width');
        expect(offsetBeforeSwitch).toBeLessThan(-450);

        // Switch to the wide tab while the gesture is still active.
        doc1.setActiveComponentItem(tabB, false);
        await wait(30);
        expect(constraintsOf(doc1).minWidth).toBe(520);

        // Continue the same gesture: bounds must be recomputed from the current
        // frame and clamped to the new feasible edge, without jumping to the
        // drag-start ratio and without negative sizes.
        firePointer('pointermove', document, center.x - 600, center.y);
        await wait(15);
        const offsetAfterSwitch = parsedStyleOffset(splitter, 'width');
        expect(offsetAfterSwitch).toBeLessThan(-200);
        expect(offsetAfterSwitch).toBeGreaterThan(-320);
        expect(offsetAfterSwitch).toBeGreaterThan(offsetBeforeSwitch + 150);
        expect(rectWidth(docsCol.element)).toBeGreaterThan(0);
        expect(rectWidth(inspector.element)).toBeGreaterThan(0);

        firePointer('pointerup', document, center.x - 600, center.y);
        await settleFrames();

        expect(rectWidth(docsCol.element)).toBeGreaterThanOrEqual(516);
        expect(rectWidth(inspector.element)).toBeGreaterThanOrEqual(236);
        expect(Number.isFinite(itemSize(docsCol))).toBeTrue();
        expect(Number.isFinite(itemSize(inspector))).toBeTrue();
    });

    it('converges back to the active geometry after consecutive tab switches', async () => {
        const lab = track(createLab(1100, 720));
        const doc1 = findItem(lab.layout, 'doc-1') as Stack;
        const docsCol = findItem(lab.layout, 'docs-col');

        const measure = () => ({
            doc1Width: rectWidth(doc1.element),
            doc1Height: rectHeight(doc1.element),
            docsWidth: rectWidth(docsCol.element),
            docsHeight: rectHeight(docsCol.element),
            minWidth: constraintsOf(doc1).minWidth,
            minHeight: constraintsOf(doc1).minHeight,
        });

        const firstA = measure();
        expect(firstA.doc1Height).toBeGreaterThan(360);

        const sequence = [1, 2, 1, 0, 2, 0, 1, 2, 2, 1, 0, 0];
        for (const index of sequence) {
            doc1.setActiveComponentItem(doc1.contentItems[index] as ComponentItem, false);
            await wait(15);
            const m = measure();
            for (const value of Object.values(m)) {
                expect(Number.isFinite(value) && value >= 0).toBeTrue();
            }
            if (index === 1) {
                expect(m.minWidth).toBe(520);
                expect(m.docsWidth).toBeGreaterThanOrEqual(516);
            }
            if (index === 2) {
                expect(m.minHeight).toBe(440);
            }
        }

        doc1.setActiveComponentItem(doc1.contentItems[0] as ComponentItem, false);
        await settleFrames();
        const finalA = measure();
        expect(Math.abs(finalA.doc1Width - firstA.doc1Width)).toBeLessThan(8);
        expect(Math.abs(finalA.doc1Height - firstA.doc1Height)).toBeLessThan(8);
        expect(finalA.minWidth).toBe(260);
        expect(finalA.minHeight).toBe(340);

        lab.layout.updateRootSize(true);
        await wait(10);
        const stable1 = measure();
        lab.layout.updateRootSize(true);
        await wait(10);
        const stable2 = measure();
        expect(stable2).toEqual(stable1);
    });
});
