import { h, render, Component } from 'preact';
import createStore, { REMOVE } from '../../src';
import { Provider, connect } from '../../src/integrations/preact';

const sleep = ms => new Promise(r => setTimeout(r, ms));

function deferred() {
	let resolve, reject;
	const promise = new Promise((res, rej) => {
		resolve = res;
		reject = rej;
	});
	return { promise, resolve, reject };
}

const view = p => `${p.title ?? '∅'}|${p.note ?? '∅'}|${p.summary ?? '∅'}`;

describe('optimistic transactions + preact connect', () => {
	let container;
	afterEach(() => {
		if (container) {
			render(null, container);
			container.remove();
			container = null;
		}
	});

	function mountTree(tree) {
		container = document.createElement('div');
		document.body.appendChild(container);
		render(tree, container);
		return container;
	}

	it('renders the exact atomic frame sequence for two interleaved actions + a direct edit', async () => {
		const store = createStore({ title: '季度报告', note: '初始备注', summary: '初稿' });
		const Child = jest.fn(props => h('div', { 'data-view': true }, view(props)));
		const Connected = connect(['title', 'note', 'summary'])(Child);

		mountTree(h(Provider, { store }, h(Connected)));

		const frames = () => Child.mock.calls.map(call => view(call[0]));
		await sleep(1);
		expect(frames()).toEqual(['季度报告|初始备注|初稿']);

		const dA = deferred();
		const A = store.transaction({
			key: 'saveDoc',
			optimistic: { title: 'A 临时标题', note: 'A 临时备注' },
			promise: dA.promise
		});
		await sleep(1);
		expect(frames()[frames().length - 1]).toBe('A 临时标题|A 临时备注|初稿');

		store.setState({ summary: '用户手动补充：背景已更新' });
		await sleep(1);
		expect(frames()[frames().length - 1]).toBe('A 临时标题|A 临时备注|用户手动补充：背景已更新');

		const dB = deferred();
		const B = store.transaction({
			key: 'saveDoc',
			optimistic: { title: 'B 临时标题' },
			promise: dB.promise
		});
		await sleep(1);
		expect(frames()[frames().length - 1]).toBe('B 临时标题|A 临时备注|用户手动补充：背景已更新');

		// Older A fails: its still-owned `note` rolls back atomically while
		// B's newer `title` and the manual `summary` are preserved.
		dA.reject(new Error('A: server 500'));
		await A.promise;
		await sleep(1);

		expect(frames()).toEqual([
			'季度报告|初始备注|初稿',
			'A 临时标题|A 临时备注|初稿',
			'A 临时标题|A 临时备注|用户手动补充：背景已更新',
			'B 临时标题|A 临时备注|用户手动补充：背景已更新',
			'B 临时标题|初始备注|用户手动补充：背景已更新'
		]);

		dB.resolve({ title: 'B 服务器确认标题' });
		await B.promise;
		await sleep(1);

		expect(frames()[frames().length - 1]).toBe('B 服务器确认标题|初始备注|用户手动补充：背景已更新');
		expect(store.getState()).toEqual({
			title: 'B 服务器确认标题',
			note: '初始备注',
			summary: '用户手动补充：背景已更新'
		});
	});

	it('renders deleted fields optimistically and restores them after failure', async () => {
		const store = createStore({ name: '文档', draft: '未保存草稿' });
		const Child = jest.fn(props => h('div', null, [
			h('span', { 'data-testid': 'name' }, props.name),
			h('span', { 'data-testid': 'draft' }, props.draft === undefined ? '<deleted>' : props.draft)
		]));
		const Connected = connect(['name', 'draft'])(Child);
		const root = mountTree(h(Provider, { store }, h(Connected)));
		await sleep(1);

		expect(root.querySelector('[data-testid="draft"]').textContent).toBe('未保存草稿');

		const d = deferred();
		const tx = store.transaction({
			optimistic: { name: '重命名中', draft: REMOVE },
			promise: d.promise
		});
		await sleep(1);
		expect(root.querySelector('[data-testid="name"]').textContent).toBe('重命名中');
		expect(root.querySelector('[data-testid="draft"]').textContent).toBe('<deleted>');

		d.reject(new Error('boom'));
		await tx.promise;
		await sleep(1);

		expect(root.querySelector('[data-testid="name"]').textContent).toBe('文档');
		expect(root.querySelector('[data-testid="draft"]').textContent).toBe('未保存草稿');
		expect(store.getState()).toEqual({ name: '文档', draft: '未保存草稿' });
	});

	it('unsubscribes on unmount while a transaction is waiting and stops rendering', async () => {
		const store = createStore({ a: 0 });
		jest.spyOn(store, 'unsubscribe');
		const Child = jest.fn(props => h('div', null, String(props.a)));
		const Connected = connect('a')(Child);

		const root = mountTree(h(Provider, { store }, h(Connected)));
		await sleep(1);
		const rendersAtMount = Child.mock.calls.length;

		const d = deferred();
		const tx = store.transaction({ optimistic: { a: 1 }, promise: d.promise });
		await sleep(1);
		expect(Child.mock.calls.length).toBe(rendersAtMount + 1);
		expect(root.textContent).toBe('1');

		// Unmount the connected tree while the request is still pending.
		render(null, container);
		container.remove();
		container = null;
		expect(store.unsubscribe).toHaveBeenCalled();
		const rendersAfterUnmount = Child.mock.calls.length;

		d.resolve({ a: 2 });
		await tx.promise;
		await sleep(5);

		expect(Child.mock.calls.length).toBe(rendersAfterUnmount);
		expect(store.getState().a).toBe(2);
	});

	it('cancels the waiting transaction from componentWillUnmount and releases it', async () => {
		const store = createStore({ title: 'loaded' });
		const d = deferred();

		class Panel extends Component {
			constructor(props) {
				super(props);
				this.tx = null;
			}
			componentWillUnmount() {
				if (this.tx) this.tx.cancel('panel unmounted');
			}
			render() {
				return h('div', null, [
					h('span', { 'data-testid': 'title' }, this.props.title),
					h('button', {
						'data-testid': 'start',
						onClick: () => { this.tx = this.props.start(); }
					}, 'start')
				]);
			}
		}

		const Connected = connect(['title'], {
			start: () => store.transaction({
				key: 'panel-save',
				optimistic: { title: 'saving…' },
				promise: d.promise
			})
		})(Panel);

		const root = mountTree(h(Provider, { store }, h(Connected)));
		await sleep(1);
		root.querySelector('[data-testid="start"]').click();
		await sleep(1);
		expect(root.querySelector('[data-testid="title"]').textContent).toBe('saving…');
		expect(store.activeTransactions()).toHaveLength(1);

		render(null, container);
		container.remove();
		container = null;
		await sleep(1);

		// Unmount hook cancelled + rolled back; registry released.
		expect(store.getState()).toEqual({ title: 'loaded' });
		expect(store.activeTransactions()).toEqual([]);

		// Late settlement of the orphaned request is ignored by the cancelled tx.
		d.resolve({ title: 'server value' });
		await sleep(5);
		expect(store.getState().title).toBe('loaded');
	});
});
