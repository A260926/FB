import {
    ComponentContainer,
    GoldenLayout,
    LayoutConfig,
    ResolvedLayoutConfig,
    SizeConstraints,
    Stack,
} from '../src/index';

/*
 * Constraints Lab — an interactive nested Golden Layout that demonstrates
 * pixel-level component size reports.
 *
 * The page owns a fixed-size host (#layoutHost) whose width/height are
 * controlled by the sidebar. Components report constraints through
 * ComponentContainer.reportSizeConstraints(); the library composes them up
 * the nested row/column/stack tree (active tab only, headers and splitters
 * included) and drives clamping / overflow / ratio restoration.
 *
 * Styles (demo.css + the Golden Layout base/theme LESS) are bundled as
 * webpack entry points rather than imported from TypeScript.
 */

interface PanelSpec {
    minWidth?: number;
    maxWidth?: number;
    minHeight?: number;
    maxHeight?: number;
}

type PanelKind = 'toolbar' | 'text' | 'inspector';

interface PanelState {
    panelId: string;
    kind: PanelKind;
    buttons?: number;
    lines?: number;
    constraints?: PanelSpec;
}

interface PanelHandle {
    id: string;
    kind: PanelKind;
    initial: PanelState;
    state: PanelState;
    container: ComponentContainer;
    body: HTMLElement;
    render(): void;
    report(spec: PanelSpec): SizeConstraints;
    currentConstraints(): SizeConstraints;
}

const HOST_DEFAULT_WIDTH = 1100;
const HOST_DEFAULT_HEIGHT = 720;

const panels = new Map<string, PanelHandle>();
let layout: GoldenLayout | undefined;
let savedConfig: ResolvedLayoutConfig | undefined;
let autoTabTimer: number | undefined;

function $(id: string): HTMLElement {
    const element = document.getElementById(id);
    if (element === null) {
        throw new Error(`Required element #${id} not found`);
    }
    return element;
}

function log(message: string, level: 'info' | 'ok' | 'error' = 'info'): void {
    const logEl = $('log');
    const entry = document.createElement('div');
    entry.className = `lab-log-entry ${level}`;
    entry.textContent = `[${new Date().toLocaleTimeString()}] ${message}`;
    logEl.prepend(entry);
    while (logEl.children.length > 30) {
        logEl.lastElementChild?.remove();
    }
}

// ---------------------------------------------------------------------------
// Layout configuration (string percentages — the public LayoutConfig format)
// ---------------------------------------------------------------------------

function component(state: PanelState): Record<string, unknown> {
    return {
        type: 'component',
        componentType: 'labPanel',
        title: state.panelId,
        componentState: state,
    };
}

function initialConfig(): LayoutConfig {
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
                            content: [component({
                                panelId: 'tools-a',
                                kind: 'toolbar',
                                buttons: 8,
                            })],
                        },
                        {
                            type: 'stack',
                            id: 'tools-b',
                            size: '42%',
                            content: [component({
                                panelId: 'tools-b',
                                kind: 'toolbar',
                                buttons: 6,
                            })],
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
                                        component({ panelId: 'doc1-a', kind: 'text', lines: 10 }),
                                        component({ panelId: 'doc1-b', kind: 'toolbar', buttons: 12 }),
                                        component({ panelId: 'doc1-c', kind: 'text', lines: 14 }),
                                    ],
                                },
                                {
                                    type: 'stack',
                                    id: 'doc-2',
                                    size: '40%',
                                    content: [component({ panelId: 'doc-2', kind: 'text', lines: 7 })],
                                },
                            ],
                        },
                        {
                            type: 'stack',
                            id: 'inspector',
                            size: '30%',
                            content: [component({ panelId: 'inspector', kind: 'inspector' })],
                        },
                    ],
                },
            ],
        },
    } as unknown as LayoutConfig;
}

// ---------------------------------------------------------------------------
// Panel components: they render their content and report pixel constraints
// derived from that content (the realistic async-content pattern).
// ---------------------------------------------------------------------------

function toolbarConstraints(buttons: number): PanelSpec {
    // Each button slot is ~48px (44px button + gaps/padding); bar height is
    // fixed by the theme between 44 and 56px.
    return {
        minWidth: buttons * 48 + 16,
        maxWidth: Number.POSITIVE_INFINITY,
        minHeight: 44,
        maxHeight: 56,
    };
}

function textConstraints(lines: number): PanelSpec {
    // 22px line + 8px gap per line, plus 24px vertical padding.
    return {
        minWidth: 240,
        maxWidth: Number.POSITIVE_INFINITY,
        minHeight: lines * 30 + 24,
        maxHeight: Number.POSITIVE_INFINITY,
    };
}

function createPanel(container: ComponentContainer, rawState: unknown): PanelHandle {
    const state = (rawState ?? { panelId: 'panel', kind: 'text', lines: 8 }) as PanelState;
    const body = document.createElement('div');
    body.className = 'ct-panel-body';
    container.element.appendChild(body);

    const handle: PanelHandle = {
        id: state.panelId,
        kind: state.kind,
        initial: JSON.parse(JSON.stringify(state)) as PanelState,
        state,
        container,
        body,
        render() {
            body.innerHTML = '';
            if (this.kind === 'toolbar') {
                const bar = document.createElement('div');
                bar.className = 'ct-toolbar';
                const count = this.state.buttons ?? 0;
                for (let i = 0; i < count; i++) {
                    const button = document.createElement('span');
                    button.className = `ct-tool-button${i === 0 ? ' ct-tool-accent' : ''}`;
                    button.textContent = `${this.id.toUpperCase()}-${i + 1}`;
                    bar.appendChild(button);
                }
                body.appendChild(bar);
                this.report(toolbarConstraints(count));
            } else if (this.kind === 'text') {
                const doc = document.createElement('div');
                doc.className = 'ct-text-doc';
                const count = this.state.lines ?? 0;
                const heading = document.createElement('h3');
                heading.textContent = this.id;
                heading.style.margin = '0 0 10px';
                heading.style.fontSize = '13px';
                doc.appendChild(heading);
                for (let i = 0; i < count; i++) {
                    const line = document.createElement('div');
                    line.className = 'ct-text-line';
                    line.textContent = `${this.id} paragraph line ${i + 1}`;
                    doc.appendChild(line);
                }
                body.appendChild(doc);
                this.report(textConstraints(count));
            } else {
                const panel = document.createElement('div');
                panel.className = 'ct-inspector';
                panel.innerHTML = `
                    <h3>Inspector</h3>
                    <div class="ct-prop"><span>Panel</span><code>${this.id}</code></div>
                    <div class="ct-prop"><span>Kind</span><code>inspector</code></div>
                    <div class="ct-prop"><span>Min width</span><code>240px</code></div>
                    <div class="ct-prop"><span>Min height</span><code>200px</code></div>
                    <p class="lab-hint">该面板报告固定的像素最小值；拖动分隔条时区间会按这些约束钳制。</p>
                `;
                body.appendChild(panel);
                this.report({ minWidth: 240, maxWidth: Number.POSITIVE_INFINITY, minHeight: 200, maxHeight: Number.POSITIVE_INFINITY });
            }
        },
        report(spec: PanelSpec): SizeConstraints {
            this.state.constraints = spec;
            return container.reportSizeConstraints(spec);
        },
        currentConstraints(): SizeConstraints {
            return container.sizeConstraints;
        },
    };

    handle.render();
    panels.set(handle.id, handle);
    return handle;
}

// ---------------------------------------------------------------------------
// Tree helpers / readouts
// ---------------------------------------------------------------------------

function findItemById(id: string): { element: HTMLElement; sizeText: string } | undefined {
    if (layout === undefined || layout.rootItem === undefined) {
        return undefined;
    }
    let match: { element: HTMLElement } | undefined;
    const walk = (item: { id: string; element: HTMLElement; contentItems: Array<{ id: string; element: HTMLElement; contentItems: unknown[] }> }): void => {
        if (item.id === id) {
            match = { element: item.element };
        }
        for (const child of item.contentItems) {
            walk(child as never);
        }
    };
    walk(layout.rootItem as never);
    if (match === undefined) {
        return undefined;
    }
    const element = match.element;
    return {
        element,
        sizeText: `${Math.round(element.getBoundingClientRect().width)} × ${Math.round(element.getBoundingClientRect().height)}`,
    };
}

const READOUT_IDS: Array<[string, string]> = [
    ['root-col', '根 Column'],
    ['top-row', '顶部 Row（工具条）'],
    ['tools-a', '工具条 A Stack'],
    ['tools-b', '工具条 B Stack'],
    ['main-row', '主 Row'],
    ['docs-col', '文档 Column'],
    ['doc-1', '文档 1 Stack（多 Tab）'],
    ['doc-2', '文档 2 Stack'],
    ['inspector', '属性 Stack'],
];

function refreshReadouts(): void {
    const body = $('readoutBody');
    const rows: string[] = [];
    for (const [id, label] of READOUT_IDS) {
        const found = findItemById(id);
        rows.push(`<tr><td>${label} <code style="color:#94a3b8">${id}</code></td><td>${found?.sizeText ?? '—'}</td></tr>`);
    }
    const overflow = layout?.constraintOverflow;
    if (overflow) {
        rows.push(`<tr><td>溢出状态</td><td>${overflow.overflowX || overflow.overflowY ? `X:${overflow.overflowX} Y:${overflow.overflowY}` : '可行'}</td></tr>`);
    }
    body.innerHTML = rows.join('');
}

function renderRatioSummary(config: { root?: unknown }): void {
    const lines: string[] = [];
    const walkNode = (node: unknown, depth: number): void => {
        if (node === null || typeof node !== 'object') {
            return;
        }
        const record = node as { type?: string; id?: string; size?: number | string; content?: unknown[] };
        const indent = '  '.repeat(depth);
        if (record.type === 'row' || record.type === 'column' || record.type === 'stack') {
            const size = typeof record.size === 'number' ? `${record.size.toFixed(2)}%` : String(record.size ?? '?');
            lines.push(`${indent}${record.type}${record.id ? ` #${record.id}` : ''}  size=${size}`);
        }
        if (Array.isArray(record.content)) {
            for (const child of record.content) {
                walkNode(child, depth + 1);
            }
        }
    };
    walkNode((config as { root?: unknown }).root, 0);
    $('savedJson').textContent = lines.join('\n');
}

// ---------------------------------------------------------------------------
// Controls
// ---------------------------------------------------------------------------

function applyViewport(width: number, height: number): void {
    const host = $('layoutHost');
    host.style.width = `${width}px`;
    host.style.height = `${height}px`;
    ($('widthRange') as HTMLInputElement).value = String(width);
    ($('heightRange') as HTMLInputElement).value = String(height);
    $('widthValue').textContent = String(width);
    $('heightValue').textContent = String(height);
    layout?.setSize(width, height);
}

function setAutoTabs(enabled: boolean): void {
    const button = $('autoTabs');
    if (enabled) {
        button.classList.add('lab-btn-active');
        button.textContent = '自动连续切 Tab：开';
        autoTabTimer = window.setInterval(() => {
            if (layout === undefined) {
                return;
            }
            const doc1 = findItemById('doc-1');
            if (doc1 === undefined) {
                return;
            }
            // Access the Stack instance through the layout tree via the public
            // root item traversal used by the test harness.
            const stack = findStackById(layout, 'doc-1');
            if (stack !== undefined) {
                const count = stack.contentItems.length;
                const current = stack.getActiveComponentItem();
                const currentIndex = current === undefined ? -1 : stack.contentItems.indexOf(current);
                const nextIndex = (currentIndex + 1) % count;
                stack.setActiveComponentItem(stack.contentItems[nextIndex] as never, false);
            }
        }, 900);
    } else {
        button.classList.remove('lab-btn-active');
        button.textContent = '自动连续切 Tab：关';
        if (autoTabTimer !== undefined) {
            window.clearInterval(autoTabTimer);
            autoTabTimer = undefined;
        }
    }
}

function findStackById(currentLayout: GoldenLayout, id: string): Stack | undefined {
    let found: Stack | undefined;
    const walk = (item: { id: string; isStack: boolean; contentItems: unknown[] }): void => {
        if (item.id === id && item.isStack) {
            found = item as unknown as Stack;
        }
        for (const child of item.contentItems) {
            walk(child as never);
        }
    };
    if (currentLayout.rootItem !== undefined) {
        walk(currentLayout.rootItem as never);
    }
    return found;
}

function resetPanels(): void {
    for (const handle of panels.values()) {
        handle.state = JSON.parse(JSON.stringify(handle.initial)) as PanelState;
        handle.render();
    }
    log('已重置全部面板的内容与约束报告', 'ok');
}

function bindControls(): void {
    const widthRange = $('widthRange') as HTMLInputElement;
    const heightRange = $('heightRange') as HTMLInputElement;
    widthRange.addEventListener('input', () => applyViewport(Number(widthRange.value), Number(heightRange.value)));
    heightRange.addEventListener('input', () => applyViewport(Number(widthRange.value), Number(heightRange.value)));

    document.querySelectorAll<HTMLButtonElement>('[data-size]').forEach((button) => {
        button.addEventListener('click', () => {
            const [w, h] = (button.dataset.size ?? '1100,720').split(',').map(Number);
            applyViewport(w, h);
            log(`视口切换为 ${w}×${h}`, 'info');
        });
    });

    $('growToolbarA').addEventListener('click', () => {
        const handle = panels.get('tools-a');
        if (handle !== undefined && handle.state.kind === 'toolbar') {
            handle.state.buttons = (handle.state.buttons ?? 8) + 3;
            handle.render();
            log(`工具条 A 增加 3 个按钮，报告 minWidth=${handle.currentConstraints().minWidth}`, 'ok');
        }
    });
    $('shrinkToolbarA').addEventListener('click', () => {
        const handle = panels.get('tools-a');
        if (handle !== undefined) {
            handle.state.buttons = 8;
            handle.render();
            log('工具条 A 复原为 8 个按钮', 'ok');
        }
    });
    $('growTextA').addEventListener('click', () => {
        const handle = panels.get('doc1-a');
        if (handle !== undefined) {
            handle.state.lines = (handle.state.lines ?? 10) + 4;
            handle.render();
            log(`长文 A 增加 4 行，报告 minHeight=${handle.currentConstraints().minHeight}`, 'ok');
        }
    });
    $('shrinkTextA').addEventListener('click', () => {
        const handle = panels.get('doc1-a');
        if (handle !== undefined) {
            handle.state.lines = 10;
            handle.render();
            log('长文 A 复原为 10 行', 'ok');
        }
    });
    $('asyncGrow').addEventListener('click', () => {
        log('异步内容加载中…（1.2s 后更新约束）', 'info');
        window.setTimeout(() => {
            const handle = panels.get('doc1-a');
            if (handle !== undefined) {
                handle.state.lines = (handle.state.lines ?? 10) + 6;
                handle.render();
                log(`异步内容到达：长文 A 增至 ${handle.state.lines} 行，minHeight=${handle.currentConstraints().minHeight}`, 'ok');
            }
        }, 1200);
    });
    $('reportInvalid').addEventListener('click', () => {
        const handle = panels.get('doc1-a');
        if (handle === undefined) {
            return;
        }
        const before = handle.currentConstraints();
        try {
            handle.report({ minWidth: 99999, maxWidth: 10 });
            log('非法报告未被拒绝（不应发生）', 'error');
        } catch (error) {
            const message = error instanceof Error ? error.message : String(error);
            log(`非法区间整次拒绝：${message}；原约束 minWidth=${before.minWidth} 保持不变`, 'error');
        }
    });
    $('autoTabs').addEventListener('click', () => {
        setAutoTabs(autoTabTimer === undefined);
    });
    $('resetConstraints').addEventListener('click', resetPanels);

    $('saveButton').addEventListener('click', () => {
        if (layout === undefined) {
            return;
        }
        savedConfig = layout.saveLayout();
        $('reloadButton').removeAttribute('disabled');
        renderRatioSummary(savedConfig);
        log('布局已保存（百分比比例，不含临时溢出尺寸）', 'ok');
    });
    $('reloadButton').addEventListener('click', () => {
        if (layout === undefined || savedConfig === undefined) {
            return;
        }
        setAutoTabs(false);
        panels.clear();
        layout.loadLayout(LayoutConfig.fromResolved(savedConfig));
        log('已从保存的配置重新加载布局并恢复比例', 'ok');
        window.setTimeout(refreshReadouts, 60);
    });
    $('resetButton').addEventListener('click', () => {
        setAutoTabs(false);
        panels.clear();
        savedConfig = undefined;
        $('reloadButton').setAttribute('disabled', 'true');
        $('savedJson').textContent = '尚未保存';
        layout?.loadLayout(initialConfig());
        applyViewport(HOST_DEFAULT_WIDTH, HOST_DEFAULT_HEIGHT);
        log('示例已重置为初始嵌套布局', 'ok');
        window.setTimeout(refreshReadouts, 60);
    });
}

function updateOverflowBadge(state: { overflowX: boolean; overflowY: boolean; requiredWidth: number; requiredHeight: number }): void {
    const badge = $('overflowBadge');
    const host = $('layoutHost');
    badge.classList.remove('lab-badge-ok', 'lab-badge-overflow-x', 'lab-badge-overflow-y', 'lab-badge-overflow-xy');
    host.classList.toggle('lm_constraints_overflow', state.overflowX || state.overflowY);
    if (state.overflowX && state.overflowY) {
        badge.textContent = `溢出滚动 X+Y（需 ${state.requiredWidth}×${state.requiredHeight}）`;
        badge.classList.add('lab-badge-overflow-xy');
    } else if (state.overflowX) {
        badge.textContent = `溢出滚动 X（需宽 ${state.requiredWidth}）`;
        badge.classList.add('lab-badge-overflow-x');
    } else if (state.overflowY) {
        badge.textContent = `溢出滚动 Y（需高 ${state.requiredHeight}）`;
        badge.classList.add('lab-badge-overflow-y');
    } else {
        badge.textContent = '布局可行';
        badge.classList.add('lab-badge-ok');
    }
}

// ---------------------------------------------------------------------------
// Boot
// ---------------------------------------------------------------------------

function boot(): void {
    const host = $('layoutHost');
    host.style.width = `${HOST_DEFAULT_WIDTH}px`;
    host.style.height = `${HOST_DEFAULT_HEIGHT}px`;

    layout = new GoldenLayout(host);
    layout.registerComponentFactoryFunction('labPanel', (container: ComponentContainer, state?: unknown) => {
        createPanel(container, state);
        return undefined;
    });
    layout.on('constraintOverflowChanged', (state) => updateOverflowBadge(state));

    bindControls();
    layout.loadLayout(initialConfig());

    window.setInterval(refreshReadouts, 250);
    refreshReadouts();
    log('约束实验室已启动：拖动分隔条、切换 Tab、调整视口或报告新约束。', 'ok');
}

if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', boot, { once: true });
} else {
    boot();
}
