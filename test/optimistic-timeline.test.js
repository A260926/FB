/**
 * Executable version of the worked example documented in
 * examples/optimistic.md: two interleaved instances of the same action
 * (A = older, slow, fails; B = newer, fast, confirms) plus one direct
 * `store.setState` edit. Every timepoint records both the store state and
 * the UI frame a connected component would render.
 */
import createStore from '../src';

const sleep = ms => new Promise(r => setTimeout(r, ms));

function deferred() {
	let resolve, reject;
	const promise = new Promise((res, rej) => {
		resolve = res;
		reject = rej;
	});
	return { promise, resolve, reject };
}

// The view model of the connected document panel.
function ui(state) {
	return `标题:${state.title} ｜ 备注:${state.note ?? '∅(已删除)'} ｜ 摘要:${state.summary}`;
}

function snapshot(store) {
	return JSON.stringify(store.getState(), null, 0);
}

describe('worked example: two interleaved optimistic actions + one direct edit', () => {
	it('records the UI and store state at every timepoint', async () => {
		const store = createStore({
			title: '季度报告',
			note: '初始备注',
			summary: '初稿'
		});

		const frames = [];
		store.subscribe(state => frames.push(ui(state)));

		const log = [];
		const record = (time, event) => {
			const line = `\n[t${time}] ${event}\n  store = ${snapshot(store)}\n  UI    = ${ui(store.getState())}`;
			log.push(line);
			// eslint-disable-next-line no-console
			console.log(line);
		};

		// t0 — initial render.
		record(0, '应用挂载，connect 首次渲染');
		expect(store.getState()).toEqual({ title: '季度报告', note: '初始备注', summary: '初稿' });

		// t1 — older action A starts: immediate optimistic commit.
		const dA = deferred();
		const A = store.transaction({
			key: 'saveDoc',
			optimistic: { title: 'A 临时标题', note: 'A 临时备注' },
			promise: dA.promise
		});
		record(1, '动作 A（实例 #1，慢请求）开始：乐观写入 title + note');
		expect(store.getState()).toEqual({ title: 'A 临时标题', note: 'A 临时备注', summary: '初稿' });

		// t2 — the user directly edits `summary` (no transaction owns it).
		store.setState({ summary: '用户手动补充：背景已更新' });
		record(2, '用户直接编辑摘要：store.setState({ summary })');
		expect(store.getState().summary).toBe('用户手动补充：背景已更新');

		// t3 — newer instance B of the same action starts, overlapping title.
		const dB = deferred();
		const B = store.transaction({
			key: 'saveDoc',
			optimistic: { title: 'B 临时标题' },
			promise: dB.promise
		});
		record(3, '同一动作的较新实例 B（#2，快请求）开始：乐观覆盖 title');
		expect(A.seq).toBe(1);
		expect(B.seq).toBe(2);
		expect(store.getState()).toEqual({ title: 'B 临时标题', note: 'A 临时备注', summary: '用户手动补充：背景已更新' });

		// t4 — older A's request fails late.
		dA.reject(new Error('HTTP 500'));
		const resultA = await A.promise;
		await sleep(1);
		record(4, '较旧的 A 晚到失败：只回滚 A 仍拥有的 note；title 已归 B，summary 是手动编辑');
		expect(resultA.status).toBe('rolled-back');
		expect(store.getState()).toEqual({
			title: 'B 临时标题',
			note: '初始备注',
			summary: '用户手动补充：背景已更新'
		});

		// t5 — newer B confirms.
		dB.resolve({ title: 'B 服务器确认标题' });
		const resultB = await B.promise;
		await sleep(1);
		record(5, '较新的 B 成功确认：写入服务器值');
		expect(resultB.status).toBe('committed');
		expect(store.getState()).toEqual({
			title: 'B 服务器确认标题',
			note: '初始备注',
			summary: '用户手动补充：背景已更新'
		});

		// The subscriber (connect's update) saw exactly one frame per logical
		// commit — five commits after mount — never a half-rolled-back state.
		expect(frames).toEqual([
			'标题:A 临时标题 ｜ 备注:A 临时备注 ｜ 摘要:初稿',
			'标题:A 临时标题 ｜ 备注:A 临时备注 ｜ 摘要:用户手动补充：背景已更新',
			'标题:B 临时标题 ｜ 备注:A 临时备注 ｜ 摘要:用户手动补充：背景已更新',
			'标题:B 临时标题 ｜ 备注:初始备注 ｜ 摘要:用户手动补充：背景已更新',
			'标题:B 服务器确认标题 ｜ 备注:初始备注 ｜ 摘要:用户手动补充：背景已更新'
		]);

		expect(log.join('\n')).toContain('[t5]');
	});
});
