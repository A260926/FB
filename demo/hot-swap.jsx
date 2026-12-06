import { useState, useRef, useEffect, useLayoutEffect } from 'preact/hooks';
import { createHotSwap, Component } from 'preact';

/**
 * Switchable hot-replacement preview example.
 *
 * A local component previewer hosts one stable <hot.Slot> per preview target.
 * When a new component version is loaded, the previewer calls `hot.replace`
 * with the old function, the new function and an explicit mapping of stable
 * hook-slot ids to hook call positions in each version. Slot identity is never
 * inferred from function source text.
 *
 * Run the demo app and open the "Hot Swap" route.
 */

/* ------------------------------------------------------------------ */
/* A tiny shared tick store backing the keyed subscription component.  */
/* ------------------------------------------------------------------ */

function createTickStore() {
	const listeners = new Set();
	let ticks = 0;
	return {
		subscribe(fn) {
			listeners.add(fn);
			return () => listeners.delete(fn);
		},
		emit() {
			ticks++;
			listeners.forEach(fn => fn(ticks));
		},
		getTicks() {
			return ticks;
		}
	};
}

/* ------------------------------------------------------------------ */
/* Stable keyed subscription child: the SAME function reference in     */
/* every Counter version, so hot swaps reconcile it in place.         */
/* ------------------------------------------------------------------ */

function Subscriber({ store, bus }) {
	const [tick, setTick] = useState(0);
	useEffect(() => {
		bus.life.push('Subscriber effect setup');
		const unsubscribe = store.subscribe(() => setTick(t => t + 1));
		return () => {
			bus.life.push('Subscriber effect cleanup');
			unsubscribe();
		};
	}, [store, bus]);
	return (
		<div class="hs-sub" data-subscriber="true">
			<span class="hs-sub-dot" />
			<span>
				订阅组件 <code>&lt;Subscriber key="sub"&gt;</code>
			</span>
			<span class="hs-sub-tick" data-sub-tick>
				收到 tick：{tick}
			</span>
		</div>
	);
}

/* ------------------------------------------------------------------ */
/* Counter V1 — hook order:                                           */
/*   0 count (useState)        -> slot id "count"                      */
/*   1 rootRef (useRef)        -> slot id "rootRef"                    */
/*   2 telemetry (useEffect)   -> slot id "telemetry"                  */
/* ------------------------------------------------------------------ */

function CounterV1({ bus, store }) {
	const [count, setCount] = useState(0);
	const rootRef = useRef(null);
	useEffect(() => {
		bus.life.push('V1 telemetry setup（被动 effect）');
		const timer = setInterval(
			() => bus.life.push('V1 telemetry heartbeat'),
			4000
		);
		return () => {
			bus.life.push('V1 telemetry cleanup');
			clearInterval(timer);
		};
	}, [bus]);
	bus.setCount = setCount;
	return (
		<div ref={rootRef} class="hs-counter" data-version="v1">
			<div class="hs-counter-head">
				<span class="hs-version-badge">Counter V1</span>
				<span class="hs-slot-chips">
					<Chip>count#0</Chip>
					<Chip>rootRef#1</Chip>
					<Chip>telemetry#2 ⏱</Chip>
				</span>
			</div>
			<div class="hs-counter-body">
				<span class="hs-count" data-count>
					{count}
				</span>
				<button class="hs-btn" data-inc onClick={() => setCount(c => c + 1)}>
					+1
				</button>
				<button
					class="hs-btn hs-btn-ghost"
					data-inc-five
					onClick={() => setCount(c => c + 5)}
				>
					+5
				</button>
			</div>
			<Subscriber key="sub" store={store} bus={bus} />
		</div>
	);
}

/* ------------------------------------------------------------------ */
/* Counter V2 — slots are reordered and grown:                         */
/*   0 count (mapped 0 -> 0)        "count"                            */
/*   1 label (NEW useState)                                          */
/*   2 rootRef (mapped 1 -> 2)      "rootRef"                         */
/*   3 probe (NEW useLayoutEffect)                                   */
/*   4 telemetry (mapped 2 -> 4)    "telemetry"                       */
/* ------------------------------------------------------------------ */

function CounterV2({ bus, store }) {
	const [count, setCount] = useState(0);
	const [label] = useState('V2 新增的 label 槽（初始值）');
	const rootRef = useRef(null);
	useLayoutEffect(() => {
		bus.life.push('V2 layout probe setup（提交阶段同步）');
		const width = rootRef.current ? rootRef.current.offsetWidth : 0;
		bus.life.push(`V2 layout probe 测得宽度 ${width}px`);
		return () => bus.life.push('V2 layout probe cleanup');
	}, [bus]);
	useEffect(() => {
		bus.life.push('V2 telemetry setup（槽位移到 #4）');
		const timer = setInterval(
			() => bus.life.push('V2 telemetry heartbeat'),
			4000
		);
		return () => {
			bus.life.push('V2 telemetry cleanup');
			clearInterval(timer);
		};
	}, [bus]);
	bus.setCount = setCount;
	return (
		<div ref={rootRef} class="hs-counter" data-version="v2">
			<div class="hs-counter-head">
				<span class="hs-version-badge hs-badge-v2">Counter V2</span>
				<span class="hs-slot-chips">
					<Chip>count#0</Chip>
					<Chip class="hs-chip-new">label#1 新增</Chip>
					<Chip>rootRef#2</Chip>
					<Chip class="hs-chip-new">probe#3 布局</Chip>
					<Chip>telemetry#4 ⏱</Chip>
				</span>
			</div>
			<div class="hs-counter-body">
				<span class="hs-count" data-count>
					{count}
				</span>
				<button class="hs-btn" data-inc onClick={() => setCount(c => c + 1)}>
					+1
				</button>
				<button
					class="hs-btn hs-btn-ghost"
					data-inc-five
					onClick={() => setCount(c => c + 5)}
				>
					+5
				</button>
				<span class="hs-label" data-label>
					{label}
				</span>
			</div>
			<Subscriber key="sub" store={store} bus={bus} />
		</div>
	);
}

/* ------------------------------------------------------------------ */
/* Counter V3 — keeps count/label/rootRef, adds bonus, removes both     */
/* effect slots (their cleanups run during the swap):                  */
/*   0 count (2 -> 0)  "count"                                        */
/*   1 label (1 -> 1)  "label"                                        */
/*   2 rootRef (2 -> 2) "rootRef"                                     */
/*   3 bonus (NEW useState)                                           */
/* ------------------------------------------------------------------ */

function CounterV3({ bus, store }) {
	const [count, setCount] = useState(0);
	const [label] = useState('V2 新增的 label 槽（初始值）');
	const rootRef = useRef(null);
	const [bonus] = useState(7);
	bus.setCount = setCount;
	return (
		<div ref={rootRef} class="hs-counter" data-version="v3">
			<div class="hs-counter-head">
				<span class="hs-version-badge hs-badge-v3">Counter V3</span>
				<span class="hs-slot-chips">
					<Chip>count#0</Chip>
					<Chip>label#1</Chip>
					<Chip>rootRef#2</Chip>
					<Chip class="hs-chip-new">bonus#3 新增</Chip>
					<Chip class="hs-chip-removed">telemetry/probe 已删除</Chip>
				</span>
			</div>
			<div class="hs-counter-body">
				<span class="hs-count" data-count>
					{count}
				</span>
				<button class="hs-btn" data-inc onClick={() => setCount(c => c + 1)}>
					+1
				</button>
				<button
					class="hs-btn hs-btn-ghost"
					data-inc-five
					onClick={() => setCount(c => c + 5)}
				>
					+5
				</button>
				<span class="hs-bonus" data-bonus>
					bonus = {bonus}
				</span>
				<span class="hs-label" data-label>
					{label}
				</span>
			</div>
			<Subscriber key="sub" store={store} bus={bus} />
		</div>
	);
}

/* A version that throws while rendering, used to demonstrate boundary  */
/* containment and recoverability after a failed replacement.          */

function BrokenCounter() {
	useState(0);
	useRef(null);
	throw new Error('模拟的坏版本：渲染时抛出 boom');
}

function Chip({ children, class: cls }) {
	return <span class={'hs-chip ' + (cls || '')}>{children}</span>;
}

/* ------------------------------------------------------------------ */
/* Explicit mapping table — the caller (previewer) owns this.          */
/* ------------------------------------------------------------------ */

const VERSIONS = {
	v1: { fn: CounterV1, label: 'V1 基础版' },
	v2: { fn: CounterV2, label: 'V2 增槽 + 重排' },
	v3: { fn: CounterV3, label: 'V3 删效应槽 + 加 bonus' }
};

/** Mapping for each supported transition. Indices are hook call positions. */
const TRANSITIONS = {
	'v1->v2': {
		from: CounterV1,
		to: CounterV2,
		slots: {
			count: { from: 0, to: 0 },
			rootRef: { from: 1, to: 2 },
			telemetry: { from: 2, to: 4 }
		}
	},
	'v2->v3': {
		from: CounterV2,
		to: CounterV3,
		slots: {
			count: { from: 0, to: 0 },
			label: { from: 1, to: 1 },
			rootRef: { from: 2, to: 2 }
		}
	},
	'v3->v1': {
		from: CounterV3,
		to: CounterV1,
		// label(#1) and bonus(#3) are unmapped old slots -> dropped;
		// V1 telemetry at new #2 is a freshly initialized added slot.
		slots: {
			count: { from: 0, to: 0 },
			rootRef: { from: 2, to: 1 }
		}
	},
	'v2->v1': {
		from: CounterV2,
		to: CounterV1,
		slots: {
			count: { from: 0, to: 0 },
			rootRef: { from: 2, to: 1 },
			telemetry: { from: 4, to: 2 }
		}
	}
};

/* ------------------------------------------------------------------ */
/* Error boundary wrapping the preview slot.                            */
/* ------------------------------------------------------------------ */

class PreviewBoundary extends Component {
	constructor(props) {
		super(props);
		this.state = { error: null };
	}
	static getDerivedStateFromError(error) {
		return { error };
	}
	componentDidCatch(error) {
		this.props.bus.life.push(`ErrorBoundary 捕获：${error.message}`);
		this.props.onError(error);
	}
	render() {
		const { error } = this.state;
		if (error) {
			return (
				<div class="hs-boundary" data-boundary="error">
					<strong>替换后的组件抛出了错误，已被 ErrorBoundary 捕获</strong>
					<pre>{error.message}</pre>
					<button
						class="hs-btn hs-btn-danger"
						onClick={() => {
							this.setState({ error: null });
							this.props.onRecover();
						}}
					>
						恢复预览（重新挂载 V1）
					</button>
				</div>
			);
		}
		return this.props.children;
	}
}

/* ------------------------------------------------------------------ */
/* The previewer page.                                                 */
/* ------------------------------------------------------------------ */

export default function HotSwapDemo() {
	const storeRef = useRef(null);
	if (!storeRef.current) storeRef.current = createTickStore();
	const store = storeRef.current;

	const busRef = useRef(null);
	if (!busRef.current) {
		busRef.current = { life: [], setCount: null, ping: () => {} };
	}
	const bus = busRef.current;

	const hotRef = useRef(null);
	const [reports, setReports] = useState([]);
	// The tick value itself is not rendered; bumping it re-renders the log pane.
	const [, setLifeTick] = useState(0);
	const [version, setVersion] = useState('v1');
	const [nonce, setNonce] = useState(0);
	const [boundaryKey, setBoundaryKey] = useState(0);

	if (!hotRef.current) {
		hotRef.current = createHotSwap({
			onReport: event => {
				const line = formatReport(event);
				setReports(prev => [...prev.slice(-29), line]);
				if (event.type === 'effect-cleanup') {
					bus.life.push(
						`[报告] ${event.phase} 槽 #${event.oldIndex} 的 cleanup 已执行`
					);
					setLifeTick(t => t + 1);
				}
			}
		});
	}
	const hot = hotRef.current;
	bus.ping = () => setLifeTick(t => t + 1);

	// Live ticking for the keyed subscription child.
	useEffect(() => {
		const timer = setInterval(() => store.emit(), 1000);
		return () => clearInterval(timer);
	}, [store]);

	// Refresh the lifecycle log when effects write to the bus.
	useEffect(() => {
		const id = setInterval(() => setLifeTick(t => t + 1), 500);
		return () => clearInterval(id);
	}, []);

	const pushReport = line => setReports(prev => [...prev.slice(-29), line]);
	const noteLife = line => {
		bus.life.push(line);
		setLifeTick(t => t + 1);
	};

	const switchTo = next => {
		if (next === version) return;
		const transition = TRANSITIONS[`${version}->${next}`];
		if (!transition) {
			pushReport(
				`不支持的直接切换：${version} -> ${next}（请按 V1→V2→V3 顺序）`
			);
			return;
		}
		const result = hot.replace({ id: 'counter', ...transition });
		pushReport(
			`replace ${version}→${next}：迁移 ${result.migrated.length} 槽，新增 ${result.added.length}，删除 ${result.removed.length}，丢弃更新 ${result.droppedUpdates.length}`
		);
		setVersion(next);
		noteLife(`── 热替换为 ${VERSIONS[next].label} ──`);
	};

	const swapWithPendingUpdate = () => {
		// Queue a count update and replace in the same handler: the mapped
		// count slot carries its pending value into the new version.
		if (typeof bus.setCount === 'function') bus.setCount(c => c + 10);
		const next = version === 'v1' ? 'v2' : version === 'v2' ? 'v3' : 'v1';
		switchTo(next);
		pushReport(
			'已在同一事件中先 setState(+10) 再替换：映射的 count 槽保留待处理值'
		);
	};

	const injectBroken = () => {
		// Guarantee a known base layout by applying the V3/V2 -> V1 migration
		// synchronously (render is coalesced into the same queue), then swap in
		// the broken version from V1's slot layout.
		if (version !== 'v1') {
			const back = TRANSITIONS[`${version}->v1`];
			if (back) hot.replace({ id: 'counter', ...back });
		}
		hot.replace({
			id: 'counter',
			from: CounterV1,
			to: BrokenCounter,
			slots: {
				count: { from: 0, to: 0 },
				rootRef: { from: 1, to: 1 }
			}
		});
		setVersion('broken');
		pushReport('已注入坏版本 BrokenCounter，等待 ErrorBoundary 捕获…');
	};

	const recover = () => {
		setBoundaryKey(k => k + 1);
		setNonce(n => n + 1);
		setVersion('v1');
		pushReport('边界恢复：以初始 V1 重新挂载 Slot（新实例、新记录）');
	};

	const clearLogs = () => {
		bus.life.length = 0;
		setReports([]);
		setLifeTick(t => t + 1);
	};

	return (
		<div class="hs-page">
			<style>{CSS}</style>
			<header class="hs-header">
				<h2>显式 opt-in 热替换示例（稳定 hook 槽映射）</h2>
				<p>
					调用 <code>createHotSwap()</code> 得到预览器控制器；
					<code>&lt;hot.Slot id="counter" initial={CounterV1}/&gt;</code>{' '}
					是稳定宿主。切换版本时由调用方提供{' '}
					<code>{'{ id: { from: 旧槽位, to: 新槽位 } }'}</code>{' '}
					映射，不解析函数源码。映射一致的 state/ref
					沿用原对象，新槽走初始化器， 删除槽执行清理，keyed 子组件与 DOM
					节点保持身份。
				</p>
			</header>

			<div class="hs-toolbar">
				<div class="hs-toolbar-group">
					{Object.keys(VERSIONS).map(key => (
						<button
							key={key}
							class={
								'hs-btn hs-version-btn' +
								(version === key ? ' hs-btn-active' : '')
							}
							onClick={() => switchTo(key)}
						>
							{VERSIONS[key].label}
						</button>
					))}
				</div>
				<div class="hs-toolbar-group">
					<button
						class="hs-btn"
						disabled={version === 'broken'}
						onClick={swapWithPendingUpdate}
					>
						计数 +10 并立即切换
					</button>
					<button
						class="hs-btn hs-btn-danger"
						disabled={version === 'broken'}
						onClick={injectBroken}
					>
						注入坏版本
					</button>
					<button class="hs-btn hs-btn-ghost" onClick={() => store.emit()}>
						手动 tick
					</button>
					<button class="hs-btn hs-btn-ghost" onClick={clearLogs}>
						清空日志
					</button>
				</div>
			</div>

			<div class="hs-grid">
				<section class="hs-pane">
					<h3>预览区域</h3>
					<PreviewBoundary
						key={boundaryKey}
						bus={bus}
						onError={() => setLifeTick(t => t + 1)}
						onRecover={recover}
					>
						<hot.Slot
							key={nonce}
							id="counter"
							initial={CounterV1}
							bus={bus}
							store={store}
						/>
					</PreviewBoundary>
					<p class="hs-hint">
						提示：切换版本后点击计数器 +1，状态延续；Subscriber 始终是同一个
						keyed 子组件，其 tick 计数与 DOM 节点不重建。
					</p>
				</section>

				<section class="hs-pane">
					<h3>替换报告（onReport）</h3>
					<pre class="hs-log" data-report-log>
						{reports.length ? reports.join('\n') : '（暂无报告）'}
					</pre>
					<h3>Effect / 清理顺序</h3>
					<pre class="hs-log hs-log-life" data-life-log>
						{bus.life.length
							? bus.life
									.slice(-40)
									.map(
										(line, i) => `${String(i + 1).padStart(2, ' ')}. ${line}`
									)
									.join('\n')
							: '（暂无生命周期记录）'}
					</pre>
				</section>
			</div>
		</div>
	);
}

function formatReport(event) {
	switch (event.type) {
		case 'replace':
			return `replace id=${event.id} migrated=${event.migrated} added=${event.added} removed=${event.removed} dropped=${event.dropped}`;
		case 'dropped-update':
			return `dropped-update id=${event.id} slot#${event.oldIndex} reason=${event.reason}`;
		case 'effect-cleanup':
			return `effect-cleanup id=${event.id} ${event.phase} slot#${event.oldIndex} (${event.hook})`;
		case 'cleanup-error':
			return `cleanup-error id=${event.id} ${event.phase} slot#${event.oldIndex}: ${event.error}`;
		default:
			return `${event.type} id=${event.id}`;
	}
}

const CSS = `
.hs-page{font-family: -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;color:#1f2937;max-width:1100px;margin:0 auto;padding:16px;}
.hs-header h2{margin:0 0 8px;font-size:20px;}
.hs-header p{margin:0 0 12px;font-size:13px;line-height:1.7;color:#4b5563;}
.hs-header code,.hs-pane code{background:#f3f4f6;padding:1px 5px;border-radius:4px;font-size:12px;}
.hs-toolbar{display:flex;flex-wrap:wrap;gap:10px;justify-content:space-between;align-items:center;margin-bottom:14px;}
.hs-toolbar-group{display:flex;flex-wrap:wrap;gap:8px;}
.hs-btn{border:1px solid #d1d5db;background:#fff;color:#111827;border-radius:8px;padding:7px 12px;font-size:13px;cursor:pointer;transition:all .15s;}
.hs-btn:hover{border-color:#6366f1;color:#4f46e5;}
.hs-btn:disabled{opacity:.5;cursor:default;}
.hs-btn-active{background:#4f46e5;border-color:#4f46e5;color:#fff;}
.hs-btn-active:hover{color:#fff;}
.hs-btn-ghost{background:#f9fafb;}
.hs-btn-danger{border-color:#fca5a5;color:#b91c1c;background:#fef2f2;}
.hs-btn-danger:hover{border-color:#dc2626;color:#991b1b;}
.hs-grid{display:grid;grid-template-columns:minmax(0,1.2fr) minmax(0,1fr);gap:14px;}
@media (max-width:860px){.hs-grid{grid-template-columns:1fr;}}
.hs-pane{border:1px solid #e5e7eb;border-radius:12px;padding:14px;background:#fff;box-shadow:0 1px 2px rgba(0,0,0,.04);}
.hs-pane h3{margin:0 0 10px;font-size:14px;}
.hs-counter{border:2px solid #c7d2fe;border-radius:12px;padding:14px;background:linear-gradient(180deg,#f5f3ff,#fff);}
.hs-counter[data-version="v2"]{border-color:#a5b4fc;}
.hs-counter[data-version="v3"]{border-color:#86efac;}
.hs-counter-head{display:flex;flex-wrap:wrap;gap:8px;align-items:center;justify-content:space-between;margin-bottom:12px;}
.hs-version-badge{font-weight:700;font-size:13px;background:#4f46e5;color:#fff;padding:3px 10px;border-radius:999px;}
.hs-badge-v2{background:#4338ca;}
.hs-badge-v3{background:#15803d;}
.hs-slot-chips{display:flex;flex-wrap:wrap;gap:4px;}
.hs-chip{font-size:11px;font-family:ui-monospace,SFMono-Regular,Menlo,monospace;background:#eef2ff;color:#3730a3;border:1px solid #c7d2fe;border-radius:6px;padding:2px 6px;}
.hs-chip-new{background:#dcfce7;color:#166534;border-color:#86efac;}
.hs-chip-removed{background:#fee2e2;color:#991b1b;border-color:#fca5a5;}
.hs-counter-body{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin-bottom:12px;}
.hs-count{font-size:34px;font-weight:800;min-width:56px;text-align:center;color:#312e81;}
.hs-label,.hs-bonus{font-size:12px;color:#4b5563;background:#f3f4f6;border-radius:6px;padding:4px 8px;}
.hs-bonus{background:#dcfce7;color:#166534;}
.hs-sub{display:flex;flex-wrap:wrap;gap:8px;align-items:center;border-top:1px dashed #c7d2fe;padding-top:10px;font-size:13px;color:#374151;}
.hs-sub-dot{width:9px;height:9px;border-radius:50%;background:#22c55e;box-shadow:0 0 0 4px #dcfce7;}
.hs-sub-tick{margin-left:auto;font-family:ui-monospace,Menlo,monospace;font-size:12px;color:#15803d;}
.hs-boundary{border:2px solid #fca5a5;background:#fef2f2;border-radius:12px;padding:16px;color:#991b1b;}
.hs-boundary pre{background:#fff;border:1px solid #fecaca;border-radius:8px;padding:8px;font-size:12px;overflow:auto;}
.hs-hint{font-size:12px;color:#6b7280;margin:10px 0 0;line-height:1.6;}
.hs-log{background:#0f172a;color:#d1fae5;border-radius:10px;padding:10px;font-size:11.5px;line-height:1.55;min-height:120px;max-height:260px;overflow:auto;white-space:pre-wrap;word-break:break-all;margin:0 0 14px;}
.hs-log-life{color:#fde68a;min-height:160px;}
`;
