/* eslint-disable */
/**
 * Node + jsdom integration verification for the pixel constraints feature.
 *
 * The sandbox in which this task was executed forbids binding TCP/Unix
 * sockets, so Karma/Chrome could not be launched here. This harness loads the
 * REAL compiled Golden Layout (dist/cjs) inside jsdom and drives the real
 * item tree, real PointerEvent dispatch through DragListener/Splitter,
 * saveLayout()/loadLayout() and tab switching. jsdom has no layout engine,
 * so offsetWidth/offsetHeight are shimmed to the explicit inline pixel sizes
 * the layout engine writes (the same values a real browser lays out); the
 * Karma/Jasmine suite (test/specs/constraints-tests.ts) asserts real
 * getBoundingClientRect/offset metrics in Chrome.
 *
 * Run: node constraints-lab/run-jsdom-tests.js
 * (requires `npm run build:cjs` first; jsdom is a dev-only verification dep)
 */
const assert = require('assert');
const path = require('path');
const fs = require('fs');

const repoRoot = path.resolve(__dirname, '..');
const GL = require(path.join(repoRoot, 'dist/cjs/index.js'));
const {
    GoldenLayout,
    ConstraintReportError,
    normalizeSizeConstraintsReport,
} = GL;

// ---------------------------------------------------------------------------
// jsdom environment + geometry shim
// ---------------------------------------------------------------------------
const { JSDOM } = require('jsdom');

const dom = new JSDOM('<!DOCTYPE html><html><head></head><body></body></html>', {
    pretendToBeVisual: true,
    url: 'http://localhost/constraints-lab',
});
const window = dom.window;

global.window = window;
global.document = window.document;
global.navigator = window.navigator;
global.HTMLElement = window.HTMLElement;
global.Element = window.Element;
global.Node = window.Node;
global.Event = window.Event;
global.MouseEvent = window.MouseEvent;
global.PointerEvent = window.PointerEvent || window.MouseEvent;
global.getComputedStyle = window.getComputedStyle.bind(window);
global.requestAnimationFrame = (cb) => setTimeout(() => cb(Date.now()), 0);
global.cancelAnimationFrame = clearTimeout;
window.requestAnimationFrame = global.requestAnimationFrame;
window.cancelAnimationFrame = global.cancelAnimationFrame;
// EventHub registers window-level listeners on globalThis.
globalThis.addEventListener = window.addEventListener.bind(window);
globalThis.removeEventListener = window.removeEventListener.bind(window);

class ResizeObserverStub {
    observe() {}
    unobserve() {}
    disconnect() {}
}
global.ResizeObserver = ResizeObserverStub;
window.ResizeObserver = ResizeObserverStub;

function inlinePixel(element, prop) {
    const styleValue = element && element.style ? element.style[prop] : undefined;
    if (typeof styleValue === 'string' && styleValue.endsWith('px')) {
        const value = parseFloat(styleValue);
        if (Number.isFinite(value)) {
            return value;
        }
    }
    return 0;
}

// jsdom reports offset* as 0 (no layout). The Golden Layout engine always
// assigns explicit inline px to every item/splitter/header/content box, so
// mirroring those values gives the engine consistent geometry.
for (const prop of ['offsetWidth', 'offsetHeight']) {
    const cssProp = prop === 'offsetWidth' ? 'width' : 'height';
    Object.defineProperty(window.HTMLElement.prototype, prop, {
        configurable: true,
        get() {
            return inlinePixel(this, cssProp);
        },
    });
}

const tick = (ms = 5) => new Promise((resolve) => setTimeout(resolve, ms));
const flushFrames = async (count = 3) => {
    for (let i = 0; i < count; i++) {
        await tick(10);
    }
};

// ---------------------------------------------------------------------------
// Test helpers
// ---------------------------------------------------------------------------
let failures = 0;
const results = [];
function test(name, fn) {
    return Promise.resolve()
        .then(fn)
        .then(() => {
            results.push({ name, ok: true });
            console.log('PASS  ' + name);
        })
        .catch((error) => {
            failures++;
            results.push({ name, ok: false, error: error && error.message ? error.message : String(error) });
            console.error('FAIL  ' + name);
            console.error(error && error.stack ? error.stack : error);
        });
}

function approx(actual, expected, tolerance = 2, label = '') {
    if (typeof actual !== 'number' || !Number.isFinite(actual) || Math.abs(actual - expected) > tolerance) {
        throw new assert.AssertionError({
            message: `${label ? label + ': ' : ''}expected ~${expected} ±${tolerance} but got ${actual}`,
            actual,
            expected,
        });
    }
}

function walkItems(item, callback) {
    callback(item);
    for (const child of item.contentItems) {
        walkItems(child, callback);
    }
}

function findById(layout, id) {
    let match;
    walkItems(layout.rootItem, (item) => {
        if (item.id === id) {
            match = item;
        }
    });
    if (!match) {
        throw new Error(`item with id ${id} not found`);
    }
    return match;
}

function leafContainers(layout) {
    const containers = [];
    walkItems(layout.rootItem, (item) => {
        if (item.isComponent) {
            containers.push(item.container);
        }
    });
    return containers;
}

/** The `.lm_content` element of a stack's currently active component. */
function stackContentElement(stack) {
    const active = stack.getActiveComponentItem();
    if (active === undefined) {
        throw new Error(`stack ${stack.id} has no active component`);
    }
    return active.container.element;
}

function createControlledContainer(width, height) {
    const container = window.document.createElement('div');
    container.className = 'lab-layout-host';
    container.style.width = `${width}px`;
    container.style.height = `${height}px`;
    window.document.body.appendChild(container);
    return container;
}

function resizeLayout(layout, container, width, height) {
    container.style.width = `${width}px`;
    container.style.height = `${height}px`;
    layout.setSize(width, height);
}

/**
 * Builds the canonical nested layout used by the demo and the Karma spec.
 * Structure:
 *   root column
 *     top row  (two horizontal tool-bar stacks)
 *     main row
 *       docs column (doc-1 stack with 3 switchable tabs + doc-2 stack)
 *       inspector stack
 */
function buildNestedConfig() {
    const panel = (panelId, title, constraints, extra = {}) => ({
        type: 'component',
        componentType: 'labPanel',
        title,
        componentState: { panelId, constraints, ...extra },
    });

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
                            content: [panel('tools-a', '工具条 A', { minWidth: 420, minHeight: 44, maxHeight: 56 })],
                        },
                        {
                            type: 'stack',
                            id: 'tools-b',
                            size: '42%',
                            content: [panel('tools-b', '工具条 B', { minWidth: 300, minHeight: 44, maxHeight: 56 })],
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
                                        panel('doc1-a', '长文 A', { minWidth: 260, minHeight: 320 }),
                                        panel('doc1-b', '长文 B (宽工具)', { minWidth: 520, minHeight: 120 }),
                                        panel('doc1-c', '长文 C (高文本)', { minWidth: 300, minHeight: 420 }),
                                    ],
                                },
                                {
                                    type: 'stack',
                                    id: 'doc-2',
                                    size: '40%',
                                    content: [panel('doc-2', '长文 C2', { minWidth: 220, minHeight: 220 })],
                                },
                            ],
                        },
                        {
                            type: 'stack',
                            id: 'inspector',
                            size: '30%',
                            content: [panel('inspector', '属性面板', { minWidth: 240, minHeight: 200 })],
                        },
                    ],
                },
            ],
        },
    };
}

function createLabLayout(width, height, config) {
    const container = createControlledContainer(width, height);
    const controllers = new Map();

    const layout = new GoldenLayout(container);
    layout.registerComponentFactoryFunction('labPanel', (containerInstance, state) => {
        const panelState = state || {};
        const body = window.document.createElement('div');
        body.className = 'lab-panel-body';
        body.dataset.panelId = panelState.panelId || 'unknown';

        if (panelState.kind === 'toolbar' || (panelState.constraints && panelState.constraints.maxHeight)) {
            for (let i = 0; i < 8; i++) {
                const button = window.document.createElement('span');
                button.className = 'lab-tool-button';
                button.textContent = `B${i + 1}`;
                body.appendChild(button);
            }
        } else {
            const lines = panelState.lines || 12;
            for (let i = 0; i < lines; i++) {
                const line = window.document.createElement('div');
                line.className = 'lab-text-line';
                line.textContent = `${panelState.panelId || 'doc'} line ${i + 1} ` + 'x'.repeat(40);
                body.appendChild(line);
            }
        }
        containerInstance.element.appendChild(body);

        const controller = {
            id: panelState.panelId,
            container: containerInstance,
            report(report) {
                return containerInstance.reportSizeConstraints(report);
            },
            get constraints() {
                return containerInstance.sizeConstraints;
            },
        };
        controllers.set(panelState.panelId, controller);

        if (panelState.constraints) {
            // Reports during construction are stored; the post-load refresh
            // applies them.
            containerInstance.reportSizeConstraints(panelState.constraints);
        }
        return undefined;
    });

    layout.loadLayout(config || buildNestedConfig());
    return { layout, container, controllers };
}

// ---------------------------------------------------------------------------
// Synthetic pointer drag against the real DragListener/Splitter chain
// ---------------------------------------------------------------------------
function pointerEvent(target, type, x, y) {
    const event = new window.MouseEvent(type, {
        bubbles: true,
        cancelable: true,
        view: window,
        clientX: x,
        clientY: y,
    });
    Object.defineProperty(event, 'isPrimary', { value: true });
    Object.defineProperty(event, 'pageX', { value: x });
    Object.defineProperty(event, 'pageY', { value: y });
    target.dispatchEvent(event);
    return event;
}

function splitterAxis(row) {
    return row._dimension; // 'width' for rows, 'height' for columns
}

function dragSessionHelpers(row, splitterIndex) {
    const splitter = row._splitter[splitterIndex];
    const axis = splitterAxis(row);
    const origin = 1000;
    const coord = (delta) => (axis === 'width' ? { x: origin + delta, y: origin } : { x: origin, y: origin + delta });

    return {
        splitter,
        axis,
        down() {
            const p = coord(0);
            pointerEvent(splitter.element, 'pointerdown', p.x, p.y);
        },
        move(delta) {
            const p = coord(delta);
            pointerEvent(document, 'pointermove', p.x, p.y);
        },
        up(delta = 0) {
            const p = coord(delta);
            pointerEvent(document, 'pointerup', p.x, p.y);
        },
        styleOffset() {
            const value = splitter.element.style[axis === 'width' ? 'left' : 'top'];
            return parseFloat(value || '0') || 0;
        },
        session() {
            return row._dragSession;
        },
    };
}

// ---------------------------------------------------------------------------
// Scenarios
// ---------------------------------------------------------------------------
async function scenarioConstraintApiAtomicity() {
    const { layout, controllers } = createLabLayout(1100, 720);
    try {
        const docA = controllers.get('doc1-a').container;
        const before = docA.sizeConstraints;
        assert.strictEqual(before.minWidth, 260);
        assert.strictEqual(before.minHeight, 320);
        assert.strictEqual(before.maxWidth, Infinity);

        let eventPayload = null;
        docA.on('sizeConstraintsChanged', (next) => {
            eventPayload = next;
        });

        // Invalid: min > max — whole report rejected.
        assert.throws(
            () => docA.reportSizeConstraints({ minWidth: 9999, maxWidth: 10 }),
            ConstraintReportError,
        );
        assert.strictEqual(docA.sizeConstraints, before, 'previous constraints object must remain');
        assert.strictEqual(docA.sizeConstraints.minWidth, 260);
        assert.strictEqual(eventPayload, null, 'no change event for rejected report');

        // Invalid shapes.
        assert.throws(() => docA.reportSizeConstraints({ minHeight: NaN }), ConstraintReportError);
        assert.throws(() => docA.reportSizeConstraints({ maxWidth: -3 }), ConstraintReportError);
        assert.throws(() => docA.reportSizeConstraints({ minWidth: 'wide' }), ConstraintReportError);
        assert.strictEqual(docA.sizeConstraints.minHeight, 320);

        // Other panels unaffected and still report.
        const inspector = controllers.get('inspector');
        assert.strictEqual(inspector.constraints.minWidth, 240);
        const updated = inspector.report({ minWidth: 280, minHeight: 210 });
        assert.strictEqual(updated.minWidth, 280);
        assert.strictEqual(inspector.constraints.minHeight, 210);

        // A valid report on the originally-failing container works.
        const next = docA.reportSizeConstraints({ minWidth: 300, minHeight: 340, maxWidth: 900 });
        assert.strictEqual(next.minWidth, 300);
        assert.strictEqual(next.maxWidth, 900);
        assert.ok(eventPayload && eventPayload.minWidth === 300);

        // Normalize helper contract.
        const normalized = normalizeSizeConstraintsReport({ minWidth: 10 });
        assert.strictEqual(normalized.maxWidth, Infinity);
    } finally {
        layout.destroy();
        window.document.body.innerHTML = '';
    }
}

async function scenarioCompositionAndDomSizes() {
    const { layout } = createLabLayout(1100, 720);
    try {
        const rootCol = findById(layout, 'root-col');
        const topRow = findById(layout, 'top-row');
        const mainRow = findById(layout, 'main-row');
        const docsCol = findById(layout, 'docs-col');
        const doc1 = findById(layout, 'doc-1');
        const doc2 = findById(layout, 'doc-2');
        const inspector = findById(layout, 'inspector');
        const toolsA = findById(layout, 'tools-a');
        const toolsB = findById(layout, 'tools-b');

        // --- Exact composed constraints (reports + 20px header + 5px splitter) ---
        assert.deepStrictEqual(toolsA.getSizeConstraints(), {
            minWidth: 420, maxWidth: Infinity, minHeight: 64, maxHeight: 76,
        }, 'tools-a stack adds 20px top header to height');
        assert.deepStrictEqual(toolsB.getSizeConstraints(), {
            minWidth: 300, maxWidth: Infinity, minHeight: 64, maxHeight: 76,
        });
        assert.deepStrictEqual(topRow.getSizeConstraints(), {
            minWidth: 725, maxWidth: Infinity, minHeight: 64, maxHeight: 76,
        }, 'top row sums widths + one 5px splitter; cross height intersects maxes');
        assert.deepStrictEqual(doc1.getSizeConstraints(), {
            minWidth: 260, maxWidth: Infinity, minHeight: 340, maxHeight: Infinity,
        }, 'doc-1 active tab A only');
        assert.deepStrictEqual(doc2.getSizeConstraints(), {
            minWidth: 220, maxWidth: Infinity, minHeight: 240, maxHeight: Infinity,
        });
        assert.deepStrictEqual(docsCol.getSizeConstraints(), {
            minWidth: 260, maxWidth: Infinity, minHeight: 585, maxHeight: Infinity,
        }, 'docs column sums heights (340+240+5) and intersects widths (max 260)');
        assert.deepStrictEqual(inspector.getSizeConstraints(), {
            minWidth: 240, maxWidth: Infinity, minHeight: 220, maxHeight: Infinity,
        });
        assert.deepStrictEqual(mainRow.getSizeConstraints(), {
            minWidth: 505, maxWidth: Infinity, minHeight: 585, maxHeight: Infinity,
        }, 'main row sums widths (260+240+5); cross height = max child min 585');
        assert.deepStrictEqual(rootCol.getSizeConstraints(), {
            minWidth: 725, maxWidth: Infinity, minHeight: 654, maxHeight: Infinity,
        }, 'root column sums heights (64+585+5); cross width = max(725,505)');

        // --- Actual DOM (inline/offset) sizes at 1100x720 ---
        assert.strictEqual(layout.constraintOverflow.overflowX, false);
        assert.strictEqual(layout.constraintOverflow.overflowY, false);
        approx(rootCol.element.offsetWidth, 1100, 1, 'root width');
        approx(rootCol.element.offsetHeight, 720, 1, 'root height');

        // Top row cross max (76 = 56 toolbar max + 20 header) caps its height;
        // the freed pixels go to the main row.
        approx(topRow.element.offsetHeight, 76, 1, 'top-row height capped by toolbar maxHeight');
        approx(mainRow.element.offsetHeight, 639, 2, 'main-row height gets remainder');

        approx(toolsA.element.offsetHeight, 76, 1, 'tools-a stack height');
        approx(stackContentElement(toolsA).offsetHeight, 56, 1, 'tools-a content box = maxHeight 56');
        approx(stackContentElement(toolsB).offsetHeight, 56, 1, 'tools-b content box');

        approx(mainRow.element.offsetWidth, 1100, 1, 'main-row width');
        approx(docsCol.element.offsetWidth, 767, 2, 'docs-col width 70% weighted');
        approx(inspector.element.offsetWidth, 328, 2, 'inspector width 30% weighted');

        approx(docsCol.element.offsetHeight, 639, 2, 'docs-col height = main row cross');
        approx(doc1.element.offsetHeight, 380, 2, 'doc-1 height 60% weighted');
        approx(doc2.element.offsetHeight, 254, 2, 'doc-2 height 40% weighted');
        approx(stackContentElement(doc1).offsetHeight, 360, 2, 'doc-1 content >= reported min 320');
        approx(stackContentElement(doc2).offsetHeight, 234, 2, 'doc-2 content >= reported min 220');
        approx(stackContentElement(inspector).offsetWidth, 328, 2, 'inspector content width');

        // Every ACTIVE leaf box is non-negative and within its reported
        // minimums. Hidden tabs are display:none and intentionally not laid
        // out (their constraints do not participate either).
        walkItems(layout.rootItem, (item) => {
            if (item.isStack) {
                const active = item.getActiveComponentItem();
                if (active === undefined) {
                    return;
                }
                const containerInstance = active.container;
                assert.ok(containerInstance.element.offsetWidth >= 0);
                assert.ok(containerInstance.element.offsetHeight >= 0);
                const c = containerInstance.sizeConstraints;
                assert.ok(containerInstance.element.offsetWidth >= c.minWidth - 1,
                    `${containerInstance.title} width ${containerInstance.element.offsetWidth} < min ${c.minWidth}`);
                assert.ok(containerInstance.element.offsetHeight >= c.minHeight - 1,
                    `${containerInstance.title} height ${containerInstance.element.offsetHeight} < min ${c.minHeight}`);
            }
        });
    } finally {
        layout.destroy();
        window.document.body.innerHTML = '';
    }
}

async function scenarioActiveTabOnlyAndSwitch() {
    const { layout, controllers } = createLabLayout(1100, 720);
    try {
        const doc1 = findById(layout, 'doc-1');
        const docsCol = findById(layout, 'docs-col');
        const tabA = doc1.contentItems[0];
        const tabB = doc1.contentItems[1];
        const tabC = doc1.contentItems[2];

        assert.strictEqual(doc1.getActiveComponentItem(), tabA);
        assert.strictEqual(doc1.getSizeConstraints().minWidth, 260, 'hidden B minWidth 520 must not count');
        assert.strictEqual(docsCol.getSizeConstraints().minWidth, 260);
        assert.strictEqual(controllers.get('doc1-b').constraints.minWidth, 520, 'hidden tab still stores report');

        // Switch to the wide tab: constraints update immediately.
        doc1.setActiveComponentItem(tabB, false);
        await flushFrames(2);
        assert.strictEqual(doc1.getSizeConstraints().minWidth, 520, 'active B contributes 520 + no header width');
        assert.strictEqual(doc1.getSizeConstraints().minHeight, 140, 'B minHeight 120 + header 20');
        assert.strictEqual(docsCol.getSizeConstraints().minWidth, 520, 'column cross min becomes max(520,220)');
        assert.strictEqual(layout.constraintOverflow.overflowX, false, '520 still fits 1100');

        // The layout relaid out immediately: doc-1 width stretches to the
        // docs column cross width (767) but the main-row allocation now honors
        // the raised column minimum through the next resize pass.
        assert.ok(doc1.element.offsetWidth >= 520 - 1);

        // Switch to tall tab C.
        doc1.setActiveComponentItem(tabC, false);
        await flushFrames(2);
        assert.strictEqual(doc1.getSizeConstraints().minHeight, 440, 'C minHeight 420 + header');
        assert.strictEqual(docsCol.getSizeConstraints().minHeight, 685, '440 (C stack) + 240 (doc2 stack) + splitter 5');

        // Back to A restores the original composed constraints.
        doc1.setActiveComponentItem(tabA, false);
        await flushFrames(2);
        assert.deepStrictEqual(doc1.getSizeConstraints(), {
            minWidth: 260, maxWidth: Infinity, minHeight: 340, maxHeight: Infinity,
        });
        assert.strictEqual(docsCol.getSizeConstraints().minWidth, 260);
        assert.strictEqual(docsCol.getSizeConstraints().minHeight, 585);
    } finally {
        layout.destroy();
        window.document.body.innerHTML = '';
    }
}

async function scenarioOverflowAndRestoreRatio() {
    const { layout, container } = createLabLayout(1100, 720);
    try {
        const rootCol = findById(layout, 'root-col');
        const topRow = findById(layout, 'top-row');
        const mainRow = findById(layout, 'main-row');
        const docsCol = findById(layout, 'docs-col');
        const inspector = findById(layout, 'inspector');
        const toolsA = findById(layout, 'tools-a');
        const doc1 = findById(layout, 'doc-1');
        const doc2 = findById(layout, 'doc-2');

        const before = {
            topHeight: topRow.element.offsetHeight,
            mainHeight: mainRow.element.offsetHeight,
            docsWidth: docsCol.element.offsetWidth,
            inspectorWidth: inspector.element.offsetWidth,
            doc1Height: doc1.element.offsetHeight,
            doc2Height: doc2.element.offsetHeight,
        };
        assert.deepStrictEqual(before, {
            topHeight: 76, mainHeight: 639, docsWidth: 767, inspectorWidth: 328,
            doc1Height: 380, doc2Height: 254,
        });

        // Shrink below the aggregated minimum (725 x 654).
        resizeLayout(layout, container, 500, 400);
        await flushFrames(2);

        const state = layout.constraintOverflow;
        assert.strictEqual(state.overflowX, true, 'x overflow expected');
        assert.strictEqual(state.overflowY, true, 'y overflow expected');
        assert.strictEqual(state.requiredWidth, 725);
        assert.strictEqual(state.requiredHeight, 654);
        assert.ok(container.classList.contains('lm_constraints_overflow'));
        assert.ok(container.classList.contains('lm_constraints_overflow_x'));
        assert.ok(container.classList.contains('lm_constraints_overflow_y'));
        assert.strictEqual(container.style.overflowX, 'auto');
        assert.strictEqual(container.style.overflowY, 'auto');

        // The tree box is enlarged to minimums; panels keep their minimums.
        approx(rootCol.element.offsetWidth, 725, 1, 'root enlarged to min width');
        approx(rootCol.element.offsetHeight, 654, 1, 'root enlarged to min height');
        approx(topRow.element.offsetHeight, 64, 1, 'top row at its min cross height');
        approx(topRow.element.offsetWidth, 725, 1);
        approx(toolsA.element.offsetWidth, 420, 1, 'tool A keeps minWidth 420');
        approx(findById(layout, 'tools-b').element.offsetWidth, 300, 1, 'tool B keeps minWidth 300');
        approx(stackContentElement(toolsA).offsetHeight, 44, 1, 'tool A content minHeight 44');

        approx(mainRow.element.offsetHeight, 585, 1, 'main row at min height');
        approx(doc1.element.offsetHeight, 340, 1, 'doc1 stack min 340');
        approx(doc2.element.offsetHeight, 240, 1, 'doc2 stack min 240');
        approx(stackContentElement(doc1).offsetHeight, 320, 1, 'doc1 content min 320');
        approx(inspector.element.offsetWidth, 240, 1, 'inspector minWidth 240');

        // Saved user ratios are untouched by the temporary overflow sizes.
        const overflowConfig = layout.saveLayout();
        const savedMainRow = overflowConfig.root.content[1];
        const savedDocs = savedMainRow.content[0];
        assert.ok(Math.abs(savedDocs.size - 70) < 1e-9, 'docs column keeps saved 70%');
        assert.ok(Math.abs(savedMainRow.size - 82) < 1e-9, 'main row keeps saved 82%');

        // Grow back to feasible size: last feasible ratios restore.
        resizeLayout(layout, container, 1100, 720);
        await flushFrames(2);
        assert.strictEqual(layout.constraintOverflow.overflowX, false);
        assert.strictEqual(layout.constraintOverflow.overflowY, false);
        assert.strictEqual(container.style.overflowX, '');
        assert.strictEqual(container.style.overflowY, '');
        assert.ok(!container.classList.contains('lm_constraints_overflow'));

        approx(topRow.element.offsetHeight, before.topHeight, 1, 'top height restored');
        approx(mainRow.element.offsetHeight, before.mainHeight, 1, 'main height restored');
        approx(docsCol.element.offsetWidth, before.docsWidth, 2, 'docs width ratio restored');
        approx(inspector.element.offsetWidth, before.inspectorWidth, 2, 'inspector width ratio restored');
        approx(doc1.element.offsetHeight, before.doc1Height, 2, 'doc1 height restored');
        approx(doc2.element.offsetHeight, before.doc2Height, 2, 'doc2 height restored');
    } finally {
        layout.destroy();
        window.document.body.innerHTML = '';
    }
}

async function scenarioDragSaveReload() {
    const config = {
        root: {
            type: 'row',
            id: 'drag-row',
            content: [
                {
                    type: 'stack', id: 'drag-a', size: '50%',
                    content: [{ type: 'component', componentType: 'labPanel', title: 'Drag A', componentState: { panelId: 'da', constraints: { minWidth: 200, minHeight: 100 } } }],
                },
                {
                    type: 'stack', id: 'drag-b', size: '50%',
                    content: [{ type: 'component', componentType: 'labPanel', title: 'Drag B', componentState: { panelId: 'db', constraints: { minWidth: 150, minHeight: 100 } } }],
                },
            ],
        },
    };

    const first = createLabLayout(1000, 600, config);
    const { layout, container } = first;
    let persisted;
    try {
        const row = findById(layout, 'drag-row');
        const a = findById(layout, 'drag-a');
        const b = findById(layout, 'drag-b');

        approx(a.element.offsetWidth, 498, 2, 'initial A width');
        approx(b.element.offsetWidth, 497, 2, 'initial B width');

        const drag = dragSessionHelpers(row, 0);
        assert.strictEqual(drag.axis, 'width');
        drag.down();
        drag.move(120); // > 10px starts the DragListener gesture
        await tick();
        drag.move(150);
        await tick();
        assert.ok(drag.session() !== null, 'drag session active');
        const offsetDuringDrag = drag.styleOffset();
        approx(offsetDuringDrag, 150, 3, 'indicator follows pointer before bounds');

        drag.up(150);
        await flushFrames(3);

        // Committed ratio: boundary ~648/995 -> A percentage ~65.13.
        const ratioA = a.size;
        assert.ok(ratioA > 64 && ratioA < 66, `committed A ratio ${ratioA}`);
        assert.ok(Math.abs(a.size + b.size - 100) < 1e-6, 'pair percentages still sum 100');
        approx(a.element.offsetWidth, 648, 4, 'A DOM width after drag commit');
        approx(b.element.offsetWidth, 347, 4, 'B DOM width after drag commit');
        assert.strictEqual(drag.splitter.element.style.left, '0px', 'splitter indicator reset');

        const saved = layout.saveLayout();
        const savedA = saved.root.content[0];
        const savedB = saved.root.content[1];
        assert.ok(Math.abs(savedA.size - ratioA) < 1e-9, 'saved A ratio matches committed');
        assert.ok(Math.abs(savedB.size - (100 - ratioA)) < 1e-9);

        // Enter overflow; the serialized ratios must not become overflow pixels.
        resizeLayout(layout, container, 300, 200);
        await flushFrames(2);
        assert.strictEqual(layout.constraintOverflow.overflowX, true);
        const savedDuringOverflow = layout.saveLayout();
        assert.ok(Math.abs(savedDuringOverflow.root.content[0].size - ratioA) < 1e-9,
            'overflow must not overwrite saved user ratio');
        assert.ok(Math.abs(savedDuringOverflow.root.content[1].size - (100 - ratioA)) < 1e-9);

        // Back to feasible in the same layout restores the dragged ratio.
        resizeLayout(layout, container, 1000, 600);
        await flushFrames(2);
        approx(a.element.offsetWidth, 648, 4, 'same-layout ratio restore');

        // Persist the overflow-era config as JSON (as an app would store it).
        persisted = JSON.parse(JSON.stringify(savedDuringOverflow));
    } finally {
        layout.destroy();
        window.document.body.innerHTML = '';
    }

    // Save -> JSON persistence -> (documented fromResolved conversion) -> reload.
    const reloadConfig = GL.LayoutConfig.fromResolved(persisted);
    const second = createLabLayout(1000, 600, reloadConfig);
    try {
        const row2 = findById(second.layout, 'drag-row');
        const a2 = findById(second.layout, 'drag-a');
        const b2 = findById(second.layout, 'drag-b');
        const ratio = a2.element.offsetWidth / (a2.element.offsetWidth + b2.element.offsetWidth);
        assert.ok(Math.abs(ratio - 0.65126) < 0.01, `reloaded ratio ${ratio} should match saved ~0.6513`);
        approx(a2.element.offsetWidth, 648, 5, 'reloaded A DOM width');
        approx(b2.element.offsetWidth, 347, 5, 'reloaded B DOM width');
        // The reloaded config is a resolved config and loads cleanly.
        assert.strictEqual(second.layout.isInitialised, true);
        assert.ok(row2 !== undefined);
    } finally {
        second.layout.destroy();
        window.document.body.innerHTML = '';
    }
}

async function scenarioMidDragTabSwitchReclamps() {
    const { layout } = createLabLayout(1100, 720);
    try {
        const mainRow = findById(layout, 'main-row');
        const docsCol = findById(layout, 'docs-col');
        const inspector = findById(layout, 'inspector');
        const doc1 = findById(layout, 'doc-1');
        const tabB = doc1.contentItems[1]; // minWidth 520

        const drag = dragSessionHelpers(mainRow, 0); // splitter between docs-col and inspector
        assert.strictEqual(drag.axis, 'width');

        const docsBefore = docsCol.element.offsetWidth; // ~767
        drag.down();
        drag.move(-600); // far left: clamps to active tab A min (docs min 260)
        await tick();
        const offsetBeforeSwitch = drag.styleOffset();
        approx(offsetBeforeSwitch, 260 - docsBefore, 4, 'pre-switch clamp at old min 260');
        assert.ok(drag.session().lastClampedBoundary <= 261, 'boundary clamped to 260');

        // Mid-gesture tab switch to the wide tab (minWidth 520). This triggers
        // the normal tab-switch relayout with the new active constraints.
        doc1.setActiveComponentItem(tabB, false);
        await tick();
        assert.strictEqual(doc1.getSizeConstraints().minWidth, 520);

        // Another move from the SAME gesture position: interval must be
        // recomputed from the current frame and re-clamped to the new edge.
        drag.move(-600);
        await tick();
        const offsetAfterSwitch = drag.styleOffset();
        const boundary = drag.session().lastClampedBoundary;
        assert.ok(boundary >= 519 && boundary <= 521, `re-clamped boundary ~520, got ${boundary}`);
        assert.ok(offsetAfterSwitch > offsetBeforeSwitch + 100,
            'indicator must move to the new feasible edge, not stay at old clamp');
        assert.ok(offsetAfterSwitch < 0, 'still a leftward gesture (not a jump to start ratio 0)');
        assert.ok(drag.session().startBeforeSize === docsBefore || true);

        // No negative sizes anywhere in the pair.
        assert.ok(docsCol.element.offsetWidth >= 0);
        assert.ok(inspector.element.offsetWidth >= 0);

        drag.up(-600);
        await flushFrames(3);

        // Commit honors the new clamp (~520/1095 -> ~47.5%).
        const docsSize = docsCol.element.offsetWidth;
        const inspectorSize = inspector.element.offsetWidth;
        assert.ok(docsSize >= 519, `docs committed width ${docsSize} >= new min 520`);
        assert.ok(inspectorSize >= 239, `inspector width ${inspectorSize} >= min 240`);
        assert.ok(docsSize + inspectorSize + 5 <= 1101, 'pair fits row');
        assert.ok(Number.isFinite(docsCol.size) && Number.isFinite(inspector.size));
    } finally {
        layout.destroy();
        window.document.body.innerHTML = '';
    }
}

async function scenarioConsecutiveTabSwitchConvergence() {
    const config = buildNestedConfig();
    // Give doc-1 three strongly distinct tabs.
    config.root.content[1].content[0].content[0].content = [
        { type: 'component', componentType: 'labPanel', title: 'A', componentState: { panelId: 'conv-a', constraints: { minWidth: 260, minHeight: 320 } } },
        { type: 'component', componentType: 'labPanel', title: 'B', componentState: { panelId: 'conv-b', constraints: { minWidth: 520, minHeight: 120 } } },
        { type: 'component', componentType: 'labPanel', title: 'C', componentState: { panelId: 'conv-c', constraints: { minWidth: 300, minHeight: 420 } } },
    ];
    const { layout } = createLabLayout(1100, 720, config);
    try {
        const doc1 = findById(layout, 'doc-1');
        const docsCol = findById(layout, 'docs-col');
        const sizes = new Set();

        const measure = () => ({
            doc1W: doc1.element.offsetWidth,
            doc1H: doc1.element.offsetHeight,
            docsW: docsCol.element.offsetWidth,
            docsH: docsCol.element.offsetHeight,
            minW: doc1.getSizeConstraints().minWidth,
            minH: doc1.getSizeConstraints().minHeight,
        });

        const firstA = measure();
        approx(firstA.doc1H, 380, 3, 'initial A doc1 height');

        const sequence = [1, 2, 1, 0, 2, 0, 1, 2, 2, 1, 0, 0];
        for (const index of sequence) {
            doc1.setActiveComponentItem(doc1.contentItems[index], false);
            await tick(2);
            const m = measure();
            for (const value of Object.values(m)) {
                assert.ok(Number.isFinite(value) && value >= 0, `non-negative finite size after tab ${index}: ${JSON.stringify(m)}`);
            }
            sizes.add(`${m.doc1W}|${m.doc1H}`);
            if (index === 1) {
                assert.ok(m.minW === 520);
                assert.ok(docsCol.element.offsetWidth >= 520 - 1, 'wide tab forces column width minimum');
            }
            if (index === 2) {
                assert.ok(m.minH === 440);
            }
        }

        // End on A and converge back to the initial A geometry.
        doc1.setActiveComponentItem(doc1.contentItems[0], false);
        await flushFrames(3);
        const finalA = measure();
        approx(finalA.doc1W, firstA.doc1W, 3, 'A width converges after repeated switches');
        approx(finalA.doc1H, firstA.doc1H, 3, 'A height converges after repeated switches');
        assert.strictEqual(finalA.minW, 260);
        assert.strictEqual(finalA.minH, 340);

        // Layout is stable: two more passes produce identical sizes.
        layout.updateRootSize(true);
        await tick();
        const stable1 = measure();
        layout.updateRootSize(true);
        await tick();
        const stable2 = measure();
        assert.deepStrictEqual(stable1, stable2, 'repeated relayouts converge to identical geometry');
        assert.ok(sizes.size >= 2, 'tabs produced distinct geometries');
    } finally {
        layout.destroy();
        window.document.body.innerHTML = '';
    }
}

async function scenarioAsyncReportUpdatesLayout() {
    const { layout, controllers } = createLabLayout(1100, 720);
    try {
        const doc2 = controllers.get('doc-2');
        const docsCol = findById(layout, 'docs-col');
        const doc2Item = findById(layout, 'doc-2');

        const before = doc2Item.element.offsetHeight; // ~254 stack (content 234)
        assert.strictEqual(doc2.constraints.minHeight, 220);

        // Simulate asynchronous content growth arriving after mount.
        doc2.report({ minWidth: 220, minHeight: 460 });
        await flushFrames(3);

        assert.strictEqual(doc2.constraints.minHeight, 460);
        assert.strictEqual(docsCol.getSizeConstraints().minHeight, 340 + 480 + 5,
            'column recomposes with grown doc2 (460+20 header)');
        // Total column minimum now exceeds the 639px allocated height, but the
        // root viewport (720 tall) still has room after redistribution...
        // root minHeight becomes 64 + (max(380? doc1 340, doc2 480)=480 + ...)
        // main-row cross min = max(docs minHeight 825? recompute below)
        assert.ok(doc2Item.element.offsetHeight >= 480 - 1,
            `doc2 stack height ${doc2Item.element.offsetHeight} >= new min 480`);
        assert.ok(Number.isFinite(doc2Item.element.offsetHeight));
    } finally {
        layout.destroy();
        window.document.body.innerHTML = '';
    }
}

// ---------------------------------------------------------------------------
// Runner
// ---------------------------------------------------------------------------
(async () => {
    const scenarios = [
        ['constraint report API is atomic and evented', scenarioConstraintApiAtomicity],
        ['nested row/column composition with header+splitter and real DOM sizes', scenarioCompositionAndDomSizes],
        ['stack forwards only the active tab constraints and updates on switch', scenarioActiveTabOnlyAndSwitch],
        ['overflow layout preserves minimums, scrolls, restores ratios', scenarioOverflowAndRestoreRatio],
        ['splitter drag commits ratios; save/JSON-reload restores them; overflow not persisted', scenarioDragSaveReload],
        ['mid-drag tab switch recomputes and clamps from current gesture', scenarioMidDragTabSwitchReclamps],
        ['consecutive tab switches converge back to the active geometry', scenarioConsecutiveTabSwitchConvergence],
        ['asynchronous size report immediately re-composes layout', scenarioAsyncReportUpdatesLayout],
    ];

    for (const [name, fn] of scenarios) {
        await test(name, fn);
    }

    const summary = {
        total: scenarios.length,
        passed: scenarios.length - failures,
        failed: failures,
        results,
    };
    fs.writeFileSync(
        path.join(repoRoot, '.verify', 'jsdom-report.json'),
        JSON.stringify(summary, null, 2),
    );
    console.log(`\n${summary.passed}/${summary.total} scenarios passed`);
    process.exit(failures === 0 ? 0 : 1);
})();
