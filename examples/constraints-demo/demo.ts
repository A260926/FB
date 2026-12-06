import { GoldenLayout, LayoutConfig } from '../../src/index';
import type { ComponentContainer, SizeConstraints, ResolvedLayoutConfig } from '../../src/index';
// Stylesheets are registered as webpack entries in webpack.config.js (repo idiom).

/*
 * Interactive showcase for pixel-level component size constraints.
 *
 * The nested layout is the same shape covered by the karma end-to-end tests:
 *
 *   root column
 *   ├─ main row (50% / 50%)
 *   │   ├─ editor stack        (长文本编辑器 / 异步长文本 tabs)
 *   │   └─ side column
 *   │       ├─ toolbar stack    (横向工具条, maxWidth 360 / maxHeight 64)
 *   │       └─ inspector stack  (属性面板)
 *   └─ console stack           (底部控制台)
 *
 * Every panel reports its pixel constraints from the component factory via
 * container.reportSizeConstraints(). The toolbar buttons / presets / async
 * burst exercise re-reports, tab switches (click the real tabs), splitter
 * dragging, overflow and save/reload.
 */

interface PanelDef {
    id: string;
    title: string;
    kind: 'editor' | 'toolbar' | 'inspector' | 'console';
    constraints: SizeConstraints;
}

interface PanelHandle {
    id: string;
    title: string;
    kind: PanelDef['kind'];
    initial: SizeConstraints;
    container: ComponentContainer;
}

const PANEL_DEFS: PanelDef[] = [
    {
        id: 'editor',
        title: '长文本编辑器',
        kind: 'editor',
        constraints: { minWidth: 320, maxWidth: Number.POSITIVE_INFINITY, minHeight: 300, maxHeight: Number.POSITIVE_INFINITY },
    },
    {
        id: 'editorAsync',
        title: '异步长文本（隐藏 Tab）',
        kind: 'editor',
        constraints: { minWidth: 420, maxWidth: Number.POSITIVE_INFINITY, minHeight: 360, maxHeight: Number.POSITIVE_INFINITY },
    },
    {
        id: 'toolbar',
        title: '横向工具条',
        kind: 'toolbar',
        constraints: { minWidth: 220, maxWidth: 360, minHeight: 44, maxHeight: 64 },
    },
    {
        id: 'toolbar2',
        title: '第二条工具条（隐藏 Tab）',
        kind: 'toolbar',
        constraints: { minWidth: 260, maxWidth: 420, minHeight: 40, maxHeight: 60 },
    },
    {
        id: 'inspector',
        title: '属性面板',
        kind: 'inspector',
        constraints: { minWidth: 200, maxWidth: Number.POSITIVE_INFINITY, minHeight: 160, maxHeight: Number.POSITIVE_INFINITY },
    },
    {
        id: 'console',
        title: '底部控制台',
        kind: 'console',
        constraints: { minWidth: 600, maxWidth: Number.POSITIVE_INFINITY, minHeight: 120, maxHeight: Number.POSITIVE_INFINITY },
    },
];

function buildConfig(): LayoutConfig {
    const panel = (def: PanelDef): Record<string, unknown> => ({
        type: 'component',
        componentType: 'constraint-demo-panel',
        id: def.id,
        title: def.title,
        componentState: { id: def.id, title: def.title, kind: def.kind, constraints: def.constraints },
    });
    const stack = (id: string, title: string, children: unknown[], active = 0): Record<string, unknown> => ({
        type: 'stack', id, title, content: children, activeItemIndex: active,
    });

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
                        stack('editorStack', '编辑器', [panel(PANEL_DEFS[0]), panel(PANEL_DEFS[1])], 0),
                        {
                            type: 'column',
                            id: 'sideColumn',
                            size: '50%',
                            content: [
                                stack('toolbarStack', '工具条', [panel(PANEL_DEFS[2]), panel(PANEL_DEFS[3])], 0),
                                stack('inspectorStack', '属性', [panel(PANEL_DEFS[4])], 0),
                            ],
                        },
                    ],
                },
                stack('consoleStack', '控制台', [panel(PANEL_DEFS[5])], 0),
            ],
        },
    } as LayoutConfig;
}

function renderPanelContent(container: ComponentContainer, state: { kind?: string; title?: string }): void {
    const kind = state.kind ?? 'editor';
    const root = document.createElement('div');
    root.className = `demo-panel${kind === 'console' || kind === 'inspector' ? ' dark' : ''}`;

    if (kind === 'editor') {
        const h = document.createElement('h3');
        h.textContent = state.title ?? '长文本';
        const hint = document.createElement('div');
        hint.className = 'muted';
        hint.textContent = '内容是异步加载的；组件通过 reportSizeConstraints 报告最小/最大像素尺寸。';
        const textarea = document.createElement('textarea');
        textarea.value = [
            '这是一个长文本编辑面板。',
            '',
            'Golden Layout 会把本面板报告的 minWidth / minHeight 沿嵌套 row/column 向上组合，',
            '并扣除 header（约 20px）与 splitter（5px）的实际占用。',
            '',
            '把宿主拖到很小：所有最小值无法同时满足时，布局进入溢出模式——',
            '每个面板保住最小值，容器出现滚动条；恢复尺寸后回到最后一次可行比例。',
            '',
            '拖动分隔条时切换 Tab 或收到新的尺寸报告，',
            '可行区间会从当前手势位置重新计算并钳制，不会跳回拖动起点。',
        ].join('\n');
        root.append(h, hint, textarea);
    } else if (kind === 'toolbar') {
        const wrap = document.createElement('div');
        wrap.className = 'demo-toolbar-content';
        const buttons = ['新建', '打开', '保存', '撤销', '重做', '剪切', '复制', '粘贴', '查找'];
        buttons.forEach((label, index) => {
            if (index === 3 || index === 6) {
                const sep = document.createElement('span');
                sep.className = 'tb-sep';
                wrap.appendChild(sep);
            }
            const btn = document.createElement('button');
            btn.className = 'tb-btn';
            btn.type = 'button';
            btn.textContent = label;
            wrap.appendChild(btn);
        });
        const note = document.createElement('div');
        note.className = 'muted';
        note.style.marginTop = '8px';
        note.textContent = '横向工具条：高度受 maxHeight 限制，宽度受 maxWidth 限制；内容不换行（min-width: max-content）。';
        root.append(wrap, note);
    } else if (kind === 'inspector') {
        const h = document.createElement('h3');
        h.textContent = '属性面板';
        const lines: Array<[string, string]> = [
            ['布局方向', 'column（侧栏内纵向堆叠）'],
            ['报告 minWidth', '200 px'],
            ['报告 minHeight', '160 px（+ header 20）'],
            ['约束来源', 'ComponentContainer.reportSizeConstraints()'],
            ['生效范围', '仅当前活动 Tab；隐藏 Tab 不参与'],
        ];
        const list = document.createElement('div');
        list.className = 'demo-console-lines';
        for (const [k, v] of lines) {
            const row = document.createElement('div');
            row.textContent = `${k}: ${v}`;
            list.appendChild(row);
        }
        root.append(h, list);
    } else {
        const h = document.createElement('h3');
        h.textContent = '控制台';
        const lines = document.createElement('div');
        lines.className = 'demo-console-lines';
        const entries: Array<[string, string]> = [
            ['info', '[layout] constraints propagated through rootColumn > mainRow > sideColumn'],
            ['info', '[layout] active tab only: inactive panels are display:none and ignored'],
            ['warn', '[layout] shrink host below summed minimums -> overflow + scroll'],
            ['info', '[drag] splitter range recomputed from live gesture offset on tab/report'],
            ['info', '[persist] saveLayout() keeps last feasible ratios; overflow sizes are not saved'],
        ];
        for (const [cls, text] of entries) {
            const line = document.createElement('div');
            line.className = cls;
            line.textContent = `[${cls}] ${text}`;
            lines.appendChild(line);
        }
        root.append(h, lines);
    }

    container.element.appendChild(root);
}

const hostEl = document.getElementById('demo-host') as HTMLDivElement;
const statusEl = document.getElementById('demo-status') as HTMLDivElement;
const logEl = document.getElementById('demo-log') as HTMLDivElement;
const panelSelect = document.getElementById('panelSelect') as HTMLSelectElement;
const hostWidthInput = document.getElementById('hostWidth') as HTMLInputElement;
const hostHeightInput = document.getElementById('hostHeight') as HTMLInputElement;

const panels = new Map<string, PanelHandle>();
let layout: GoldenLayout;
let savedConfig: ResolvedLayoutConfig | undefined;
let burstToken = 0;

function log(message: string, kind: 'info' | 'ok' | 'err' = 'info'): void {
    const line = document.createElement('div');
    line.className = `line ${kind === 'info' ? '' : kind}`;
    const time = new Date().toLocaleTimeString();
    line.textContent = `${time}  ${message}`;
    logEl.appendChild(line);
    while (logEl.childNodes.length > 40) {
        logEl.removeChild(logEl.firstChild as ChildNode);
    }
    logEl.scrollTop = logEl.scrollHeight;
}

function formatConstraints(c: SizeConstraints): string {
    const f = (n: number): string => (Number.isFinite(n) ? `${Math.round(n)}` : '∞');
    return `minW ${f(c.minWidth)} / maxW ${f(c.maxWidth)} / minH ${f(c.minHeight)} / maxH ${f(c.maxHeight)} px`;
}

function createLayout(config: LayoutConfig): GoldenLayout {
    const instance = new GoldenLayout(hostEl);
    instance.registerComponentFactoryFunction('constraint-demo-panel', (container, state) => {
        const s = (state ?? {}) as { id?: string; title?: string; kind?: PanelDef['kind']; constraints?: SizeConstraints };
        renderPanelContent(container, s);
        if (s.id !== undefined && s.constraints !== undefined) {
            container.reportSizeConstraints(s.constraints);
            const def = PANEL_DEFS.find((d) => d.id === s.id);
            if (def !== undefined) {
                panels.set(s.id, {
                    id: s.id,
                    title: def.title,
                    kind: def.kind,
                    initial: { ...def.constraints },
                    container,
                });
            }
        }
        return undefined;
    });
    instance.loadLayout(config);
    return instance;
}

function buildPanelSelect(): void {
    panelSelect.innerHTML = '';
    for (const def of PANEL_DEFS) {
        const option = document.createElement('option');
        option.value = def.id;
        option.textContent = def.title;
        panelSelect.appendChild(option);
    }
    panelSelect.value = 'toolbar';
}

function selectedHandle(): PanelHandle | undefined {
    return panels.get(panelSelect.value);
}

function reportSelected(next: SizeConstraints, label: string): void {
    const handle = selectedHandle();
    if (handle === undefined) {
        log('未找到选中面板的容器（布局可能仍在加载）', 'err');
        return;
    }
    try {
        const accepted = handle.container.reportSizeConstraints(next);
        log(`${label} → ${handle.title}: ${formatConstraints(accepted)}`, 'ok');
        refreshStatus();
    } catch (error) {
        log(`${handle.title} 的报告被拒绝（整次报告不生效，其他面板不受影响）：${(error as Error).message}`, 'err');
    }
}

function applyHostSize(width: number, height: number): void {
    hostEl.style.width = `${width}px`;
    hostEl.style.height = `${height}px`;
    layout.setSize(width, height);
    refreshStatus();
    log(`宿主尺寸设置为 ${width} × ${height} px`);
}

function collectRowStatus(): string[] {
    const parts: string[] = [];
    const walk = (item: import('../../src/index').ContentItem): void => {
        if (item.isRow || item.isColumn) {
            const roc = item as import('../../src/index').RowOrColumn;
            const axis = roc.isColumn ? 'height' : 'width';
            const sizes = roc.contentItems.map((child) => {
                const rect = child.element.getBoundingClientRect();
                return Math.round(axis === 'height' ? rect.height : rect.width);
            });
            const cls = roc.isOverflow ? 'overflow' : 'ok';
            const flag = roc.isOverflow ? `⚠ 溢出 +${roc.overflowPixels}px 可滚动` : '可行';
            parts.push(
                `<span class="item ${cls}">${roc.id ?? roc.type} [${sizes.join(' | ')}] <b>${flag}</b></span>`,
            );
        }
        for (const child of item.contentItems) {
            walk(child);
        }
    };
    if (layout.rootItem !== undefined) {
        walk(layout.rootItem);
    }
    return parts;
}

function refreshStatus(): void {
    const rows = collectRowStatus();
    const handle = selectedHandle();
    const constraintHtml = handle !== undefined
        ? `<span class="item">选中 <b>${handle.title}</b>：${formatConstraints(handle.container.getSizeConstraints())}</span>`
        : '';
    statusEl.innerHTML = rows.join('') + constraintHtml;
}

async function asyncBurst(): Promise<void> {
    const token = ++burstToken;
    const editor = panels.get('editor');
    if (editor === undefined) {
        log('编辑器面板尚未注册', 'err');
        return;
    }
    log('开始模拟异步内容到达（编辑器约束分阶段变化）…');
    const sleep = (ms: number): Promise<void> => new Promise((r) => setTimeout(r, ms));
    const stages: Array<{ delay: number; report: SizeConstraints; label: string }> = [
        { delay: 500, report: { minWidth: 320, maxWidth: Infinity, minHeight: 300, maxHeight: Infinity }, label: '初始' },
        { delay: 900, report: { minWidth: 460, maxWidth: Infinity, minHeight: 420, maxHeight: Infinity }, label: '长文内容到达' },
        { delay: 900, report: { minWidth: 520, maxWidth: Infinity, minHeight: 560, maxHeight: Infinity }, label: '超长文本（可能触发溢出）' },
        { delay: 1600, report: { ...editor.initial }, label: '内容收敛，恢复初始报告' },
    ];
    for (const stage of stages) {
        await sleep(stage.delay);
        if (token !== burstToken) {
            return; // a newer burst / reset superseded this one
        }
        try {
            const accepted = editor.container.reportSizeConstraints(stage.report);
            log(`异步报告[${stage.label}]：${formatConstraints(accepted)}`, 'ok');
            refreshStatus();
        } catch (error) {
            log(`异步报告[${stage.label}]被拒绝：${(error as Error).message}`, 'err');
        }
    }
}

// ---- wire controls ----
document.getElementById('applySizeBtn')?.addEventListener('click', () => {
    const w = Number(hostWidthInput.value);
    const h = Number(hostHeightInput.value);
    if (Number.isFinite(w) && Number.isFinite(h) && w > 0 && h > 0) {
        applyHostSize(w, h);
    }
});

document.querySelectorAll<HTMLButtonElement>('button[data-preset]').forEach((btn) => {
    btn.addEventListener('click', () => {
        const [w, h] = (btn.dataset.preset ?? '').split(',').map(Number);
        hostWidthInput.value = String(w);
        hostHeightInput.value = String(h);
        applyHostSize(w, h);
    });
});

document.getElementById('tightenBtn')?.addEventListener('click', () => {
    const handle = selectedHandle();
    if (handle === undefined) return;
    const c = handle.container.getSizeConstraints();
    const report: SizeConstraints = {
        minWidth: c.minWidth + (handle.kind === 'toolbar' ? 90 : 70),
        maxWidth: Number.isFinite(c.maxWidth) ? c.maxWidth + 140 : Number.POSITIVE_INFINITY,
        minHeight: c.minHeight + (handle.kind === 'toolbar' ? 16 : 50),
        maxHeight: Number.isFinite(c.maxHeight) ? c.maxHeight + 40 : Number.POSITIVE_INFINITY,
    };
    reportSelected(report, '收紧报告');
});

document.getElementById('loosenBtn')?.addEventListener('click', () => {
    const handle = selectedHandle();
    if (handle === undefined) return;
    const i = handle.initial;
    reportSelected({
        minWidth: Math.max(0, Math.round(i.minWidth * 0.5)),
        maxWidth: Number.POSITIVE_INFINITY,
        minHeight: Math.max(0, Math.round(i.minHeight * 0.5)),
        maxHeight: Number.POSITIVE_INFINITY,
    }, '放宽报告');
});

document.getElementById('resetReportBtn')?.addEventListener('click', () => {
    const handle = selectedHandle();
    if (handle === undefined) return;
    reportSelected({ ...handle.initial }, '恢复初始报告');
});

document.getElementById('asyncBurstBtn')?.addEventListener('click', () => {
    void asyncBurst();
});

document.getElementById('saveBtn')?.addEventListener('click', () => {
    savedConfig = layout.saveLayout();
    const root = savedConfig.root as { content?: unknown[] } | undefined;
    log(`布局已保存（root 子节点 ${root?.content?.length ?? 0} 个）；溢出临时尺寸不会写入。`, 'ok');
});

document.getElementById('reloadBtn')?.addEventListener('click', () => {
    if (savedConfig === undefined) {
        log('请先点击“保存布局”', 'err');
        return;
    }
    burstToken++;
    layout.loadLayout(LayoutConfig.fromResolved(savedConfig));
    log('已通过 LayoutConfig.fromResolved(saved) 重新加载，比例与约束恢复。', 'ok');
    refreshStatus();
});

document.getElementById('resetLayoutBtn')?.addEventListener('click', () => {
    burstToken++;
    panels.clear();
    layout.loadLayout(buildConfig());
    buildPanelSelect();
    log('示例布局已重置为初始嵌套结构。', 'ok');
    refreshStatus();
});

panelSelect.addEventListener('change', refreshStatus);

// ---- boot ----
buildPanelSelect();
// Start with the host filling the stage (CSS 100%); sync the numeric inputs to
// the measured size so the toolbar reflects the real initial geometry.
layout = createLayout(buildConfig());
hostWidthInput.value = String(Math.round(hostEl.getBoundingClientRect().width));
hostHeightInput.value = String(Math.round(hostEl.getBoundingClientRect().height));
refreshStatus();
log('示例已启动：点击 Tab、拖动分隔条，或使用上方控件改变宿主尺寸与面板约束。', 'ok');
window.setInterval(refreshStatus, 500);

// Expose for automated inspection / tests in the demo page context.
(window as unknown as { constraintsDemo?: unknown }).constraintsDemo = {
    get layout(): GoldenLayout { return layout; },
    panels,
    refreshStatus,
    log,
};
