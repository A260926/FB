import 'raf/polyfill';
import React, { Component } from 'react';
import { mount, configure } from 'enzyme';
import Adapter from 'enzyme-adapter-react-16';
configure({ adapter: new Adapter() });

import createStore, { REMOVE } from '../../src';
import { Provider, connect } from '../../src/integrations/react';

const sleep = ms => new Promise(r => setTimeout(r, ms));
const tick = () => sleep(1);

function deferred() {
	let resolve, reject;
	const promise = new Promise((res, rej) => {
		resolve = res;
		reject = rej;
	});
	return { promise, resolve, reject };
}

// Mirrors the documented example UI: title / note / summary lines.
const view = p => `${p.title ?? '∅'}|${p.note ?? '∅'}|${p.summary ?? '∅'}`;

describe('optimistic transactions + react connect', () => {
	it('renders one logical commit per phase and never a half-rolled-back frame', async () => {
		const store = createStore({ title: '季度报告', note: '初始备注', summary: '初稿' });
		const Child = jest.fn(props => <div data-testid="view">{view(props)}</div>);
		const Connected = connect(['title', 'note', 'summary'])(Child);

		const wrapper = mount(
			<Provider store={store}>
				<Connected />
			</Provider>
		);

		const frames = () => Child.mock.calls.map(call => view(call[0]));
		expect(frames()).toEqual(['季度报告|初始备注|初稿']);

		// Time 1 — older action A starts: optimistic title + note.
		const dA = deferred();
		const A = store.transaction({
			key: 'saveDoc',
			optimistic: { title: 'A 临时标题', note: 'A 临时备注' },
			promise: dA.promise
		});
		await tick();
		expect(frames()).toEqual([
			'季度报告|初始备注|初稿',
			'A 临时标题|A 临时备注|初稿'
		]);

		// Time 2 — one direct user edit to `summary` (a field no action owns).
		store.setState({ summary: '用户手动补充：背景已更新' });
		await tick();
		expect(frames()[frames().length - 1]).toBe('A 临时标题|A 临时备注|用户手动补充：背景已更新');

		// Time 3 — newer instance B of the same action starts, overlapping title.
		const dB = deferred();
		const B = store.transaction({
			key: 'saveDoc',
			optimistic: { title: 'B 临时标题' },
			promise: dB.promise
		});
		await tick();
		expect(frames()[frames().length - 1]).toBe('B 临时标题|A 临时备注|用户手动补充：背景已更新');
		expect(A.seq).toBe(1);
		expect(B.seq).toBe(2);

		// Time 4 — older A fails late. title is owned by B (preserved);
		// note is still owned by A (restored) — all in ONE rollback commit.
		dA.reject(new Error('A: server 500'));
		await A.promise;
		await tick();

		// Exact UI frame sequence up to the rollback: each store commit is
		// one rendered frame, and the rollback frame is atomic (B's title +
		// restored note never appear as two separate half-rolled frames).
		expect(frames()).toEqual([
			'季度报告|初始备注|初稿',
			'A 临时标题|A 临时备注|初稿',
			'A 临时标题|A 临时备注|用户手动补充：背景已更新',
			'B 临时标题|A 临时备注|用户手动补充：背景已更新',
			'B 临时标题|初始备注|用户手动补充：背景已更新'
		]);
		const lastFrame = frames()[frames().length - 1];
		expect(lastFrame).toBe('B 临时标题|初始备注|用户手动补充：背景已更新');

		// Time 5 — newer B confirms with the server value.
		dB.resolve({ title: 'B 服务器确认标题' });
		await B.promise;
		await tick();

		expect(frames()).toEqual([
			'季度报告|初始备注|初稿',
			'A 临时标题|A 临时备注|初稿',
			'A 临时标题|A 临时备注|用户手动补充：背景已更新',
			'B 临时标题|A 临时备注|用户手动补充：背景已更新',
			'B 临时标题|初始备注|用户手动补充：背景已更新',
			'B 服务器确认标题|初始备注|用户手动补充：背景已更新'
		]);
		expect(store.getState()).toEqual({
			title: 'B 服务器确认标题',
			note: '初始备注',
			summary: '用户手动补充：背景已更新'
		});

		// Initial + 5 logical commits => exactly 6 Child renders (one per commit).
		expect(Child).toHaveBeenCalledTimes(6);
		wrapper.unmount();
	});

	it('renders field deletion optimistically and the restored field after failure', async () => {
		const store = createStore({ name: '文档', draft: '未保存草稿' });
		const Child = jest.fn(props => (
			<div>
				<span data-testid="name">{props.name}</span>
				<span data-testid="draft">{props.draft === undefined ? '<deleted>' : props.draft}</span>
			</div>
		));
		const Connected = connect(['name', 'draft'])(Child);
		const wrapper = mount(<Provider store={store}><Connected /></Provider>);

		expect(wrapper.find('[data-testid="draft"]').text()).toBe('未保存草稿');

		const d = deferred();
		const tx = store.transaction({
			optimistic: { name: '重命名中', draft: REMOVE },
			promise: d.promise
		});
		await tick();

		expect(wrapper.find('[data-testid="name"]').text()).toBe('重命名中');
		expect(wrapper.find('[data-testid="draft"]').text()).toBe('<deleted>');
		expect('draft' in store.getState()).toBe(false);

		d.reject(new Error('boom'));
		await tx.promise;
		await tick();

		// One rollback commit restores BOTH owned fields together.
		expect(wrapper.find('[data-testid="name"]').text()).toBe('文档');
		expect(wrapper.find('[data-testid="draft"]').text()).toBe('未保存草稿');
		expect(store.getState()).toEqual({ name: '文档', draft: '未保存草稿' });
		wrapper.unmount();
	});

	it('supports a retry button: failed attempt rolls back, retry confirms', async () => {
		const store = createStore({ title: '原始标题', status: 'idle', error: undefined });
		const requests = [];
		const fakeRequest = () => {
			const d = deferred();
			requests.push(d);
			return d.promise;
		};

		const actions = {
			save(state, label) {
				return store.transaction({
					key: 'save',
					optimistic: { title: label + '…', status: 'saving', error: REMOVE },
					promise: fakeRequest(),
					onError: err => store.setState({ error: err.message })
				});
			}
		};

		const Child = ({ title, status, error, save }) => (
			<div>
				<span data-testid="title">{title}</span>
				<span data-testid="status">{status}</span>
				<span data-testid="error">{error || ''}</span>
				<button data-testid="save" onClick={() => save('报告')}>保存</button>
				<button data-testid="retry" onClick={() => save('报告')}>重试</button>
			</div>
		);
		const Connected = connect(['title', 'status', 'error'], actions)(Child);
		const wrapper = mount(<Provider store={store}><Connected /></Provider>);

		// First attempt fails.
		wrapper.find('[data-testid="save"]').simulate('click');
		await tick();
		expect(wrapper.find('[data-testid="title"]').text()).toBe('报告…');
		expect(wrapper.find('[data-testid="status"]').text()).toBe('saving');
		expect(store.activeTransactions()).toHaveLength(1);

		requests[0].reject(new Error('网络错误'));
		await sleep(2);
		await tick();

		expect(wrapper.find('[data-testid="title"]').text()).toBe('原始标题');
		expect(wrapper.find('[data-testid="status"]').text()).toBe('idle');
		expect(wrapper.find('[data-testid="error"]').text()).toBe('网络错误');
		expect(store.activeTransactions()).toHaveLength(0);

		// Retry succeeds.
		wrapper.find('[data-testid="retry"]').simulate('click');
		await tick();
		expect(wrapper.find('[data-testid="title"]').text()).toBe('报告…');
		requests[1].resolve({ title: '报告已保存', status: 'done' });
		await sleep(2);
		await tick();

		expect(wrapper.find('[data-testid="title"]').text()).toBe('报告已保存');
		expect(wrapper.find('[data-testid="status"]').text()).toBe('done');
		expect(requests).toHaveLength(2);
		// The manual error banner was cleared optimistically by the retry tx.
		expect('error' in store.getState()).toBe(false);
		wrapper.unmount();
	});

	it('releases the connect subscription when the component unmounts while waiting', async () => {
		const store = createStore({ a: 0 });
		jest.spyOn(store, 'unsubscribe');
		const Child = jest.fn(props => <div>{props.a}</div>);
		const Connected = connect('a')(Child);

		const wrapper = mount(<Provider store={store}><Connected /></Provider>);
		const rendersAtMount = Child.mock.calls.length;
		expect(store.unsubscribe).not.toHaveBeenCalled();

		const d = deferred();
		const tx = store.transaction({ optimistic: { a: 1 }, promise: d.promise });
		await tick();
		expect(Child.mock.calls.length).toBe(rendersAtMount + 1);

		const errorSpy = jest.spyOn(console, 'error').mockImplementation(() => {});
		wrapper.unmount();
		expect(store.unsubscribe).toHaveBeenCalled();

		// Settle the request after unmount: the store keeps working, but the
		// unmounted connect component must not render or warn.
		d.resolve({ a: 2 });
		await tx.promise;
		await sleep(5);

		expect(Child.mock.calls.length).toBe(rendersAtMount + 1);
		const unmountWarnings = errorSpy.mock.calls
			.map(args => String(args[0]))
			.filter(msg => /unmounted|setState/i.test(msg));
		expect(unmountWarnings).toEqual([]);
		errorSpy.mockRestore();
	});

	it('cancels the transaction from componentWillUnmount and releases its wait/registry', async () => {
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
				return (
					<div>
						<span data-testid="title">{this.props.title}</span>
						<button data-testid="start" onClick={() => { this.tx = this.props.start(); }}>
							start
						</button>
					</div>
				);
			}
		}

		const Connected = connect(['title'], {
			start: () => store.transaction({
				key: 'panel-save',
				optimistic: { title: 'saving…' },
				promise: d.promise
			})
		})(Panel);

		const wrapper = mount(<Provider store={store}><Connected /></Provider>);
		wrapper.find('[data-testid="start"]').simulate('click');
		await tick();
		expect(wrapper.find('[data-testid="title"]').text()).toBe('saving…');
		expect(store.activeTransactions()).toHaveLength(1);

		wrapper.unmount();

		const tx = store.activeTransactions()[0];
		// cancel() ran inside componentWillUnmount; registry already emptied.
		expect(tx).toBeUndefined();
		await sleep(1);
		expect(store.getState()).toEqual({ title: 'loaded' });

		// The orphaned request settling later cannot resurrect the value.
		d.resolve({ title: 'server value' });
		await sleep(5);
		expect(store.getState().title).toBe('loaded');
	});
});
