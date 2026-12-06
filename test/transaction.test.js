import createStore, { REMOVE } from '../src';
import { TRANSACTION_BRAND, isTransaction } from '../src/transaction';

const flush = (ms = 0) => new Promise(resolve => setTimeout(resolve, ms));

function deferred() {
	let resolve, reject;
	const promise = new Promise((res, rej) => {
		resolve = res;
		reject = rej;
	});
	return { promise, resolve, reject };
}

describe('store.transaction() optimistic action transactions', () => {
	it('exposes an explicit transaction interface alongside the original API', () => {
		const store = createStore({ a: 1 });
		expect(store.transaction).toBeInstanceOf(Function);
		expect(store.optimistic).toBe(store.transaction);
		expect(store.optimisticAction).toBe(store.transaction);
		expect(store.activeTransactions).toBeInstanceOf(Function);
		expect(store.cancelTransactions).toBeInstanceOf(Function);
		expect(store.REMOVE).toBe(REMOVE);
		expect(store.setState).toBeInstanceOf(Function);
		expect(store.action).toBeInstanceOf(Function);
		expect(store.subscribe).toBeInstanceOf(Function);
		expect(store.getState()).toEqual({ a: 1 });
	});

	it('commits the optimistic patch immediately as one notification', () => {
		const store = createStore({ title: 'old' });
		const listener = jest.fn();
		store.subscribe(listener);
		const d = deferred();

		const tx = store.transaction({
			key: 'save',
			optimistic: { title: 'temporary' },
			promise: d.promise
		});

		expect(isTransaction(tx)).toBe(true);
		expect(tx[TRANSACTION_BRAND]).toBe(true);
		expect(tx.status).toBe('pending');
		expect(tx.key).toBe('save');
		expect(tx.seq).toBe(1);
		expect(tx.fields).toEqual(['title']);
		expect(store.getState()).toEqual({ title: 'temporary' });
		expect(listener).toHaveBeenCalledTimes(1);
		expect(listener).toHaveBeenLastCalledWith(store.getState(), expect.objectContaining({ phase: 'optimistic' }));
		expect(store.activeTransactions()).toEqual([tx]);

		d.resolve({ title: 'confirmed' });
		return tx.promise.then(result => {
			expect(result.status).toBe('committed');
			expect(store.getState()).toEqual({ title: 'confirmed' });
			expect(tx.status).toBe('committed');
			expect(store.activeTransactions()).toEqual([]);
			expect(listener).toHaveBeenCalledTimes(2);
			expect(listener.mock.calls[1][1].phase).toBe('committed');
		});
	});

	it('accepts the positional (optimistic, promise) shape and function patches/thunks', async () => {
		const store = createStore({ n: 1 });
		const d = deferred();
		const thunk = jest.fn(ctx => {
			expect(ctx.state).toBe(store.getState());
			expect(ctx.key).toBe('pos');
			expect(ctx.signal).toBeInstanceOf(AbortSignal);
			return d.promise;
		});

		const tx = store.transaction(state => ({ n: state.n + 1 }), thunk, { key: 'pos' });
		expect(store.getState()).toEqual({ n: 2 });
		expect(thunk).toHaveBeenCalled();

		d.resolve({ n: 42 });
		const result = await tx; // handle is thenable
		expect(result.status).toBe('committed');
		expect(store.getState().n).toBe(42);
	});

	it('applies a confirmation patch only for fields the instance still owns', async () => {
		const store = createStore({ a: 0, b: 0 });
		const d = deferred();
		const tx = store.transaction({ optimistic: { a: 1 }, promise: d.promise });

		// A manual direct edit to `b` while waiting is a stable writer.
		store.setState({ b: 2 });

		d.resolve({ a: 10, b: 20 });
		await tx.promise;

		// `a` was still owned by the tx -> confirmed; `b` was manually edited -> preserved.
		expect(store.getState()).toEqual({ a: 10, b: 2 });
	});

	it('rolls back only still-owned fields on rejection, in a single commit', async () => {
		const store = createStore({ title: 'original', note: 'initial', untouched: 7 });
		const frames = [];
		store.subscribe(state => frames.push({ ...state }));

		const d = deferred();
		const tx = store.transaction({
			key: 'save',
			optimistic: { title: 'temporary', note: REMOVE },
			promise: d.promise
		});

		expect(store.getState()).toEqual({ title: 'temporary', untouched: 7 });
		expect('note' in store.getState()).toBe(false);

		d.reject(new Error('server 500'));
		const result = await tx.promise;

		expect(result.status).toBe('rolled-back');
		expect(tx.error.message).toBe('server 500');
		// Both owned fields restored together: note key returns with its value.
		expect(store.getState()).toEqual({ title: 'original', note: 'initial', untouched: 7 });

		// Exactly two logical commits: optimistic + one rollback.
		expect(frames).toHaveLength(2);
		expect(frames[0]).toEqual({ title: 'temporary', untouched: 7 });
		expect(frames[1]).toEqual({ title: 'original', note: 'initial', untouched: 7 });
	});

	it('keeps manual setState edits made while waiting when rolling back', async () => {
		const store = createStore({ title: 'original', body: 'old body' });
		const d = deferred();
		const tx = store.transaction({ optimistic: { title: 'optimistic' }, promise: d.promise });

		// User directly edits the same field the transaction owns.
		store.setState({ title: 'user edit', body: 'new body' });

		d.reject(new Error('fail'));
		await tx.promise;

		// The user's same-field edit wins; the unrelated body edit is untouched.
		expect(store.getState()).toEqual({ title: 'user edit', body: 'new body' });
		// No rollback commit was needed because the tx no longer owned any field.
	});

	it('preserves fields a newer transaction has taken over when an older one fails', async () => {
		const store = createStore({ title: 'original', note: 'note' });
		const trace = [];
		store.subscribe(state => trace.push({ title: state.title, note: state.note }));

		const dA = deferred();
		const dB = deferred();

		const A = store.transaction({ key: 'saveTitle', optimistic: { title: 'A temp', note: 'A note' }, promise: dA.promise });
		const B = store.transaction({ key: 'saveTitle', optimistic: { title: 'B temp' }, promise: dB.promise });

		expect(A.seq).toBe(1);
		expect(B.seq).toBe(2);
		expect(store.getState()).toEqual({ title: 'B temp', note: 'A note' });

		// Older request fails first: title is owned by B -> kept; note still A's -> restored.
		dA.reject(new Error('A failed'));
		await A.promise;

		expect(store.getState()).toEqual({ title: 'B temp', note: 'note' });
		// The rollback frame is atomic: B's title and restored note in one state.
		const rollbackFrame = trace[trace.length - 1];
		expect(rollbackFrame).toEqual({ title: 'B temp', note: 'note' });

		// Newer request confirms afterwards.
		dB.resolve({ title: 'B confirmed' });
		await B.promise;
		expect(store.getState()).toEqual({ title: 'B confirmed', note: 'note' });
	});

	it('never lets a stale older completion overwrite a newer confirmed value', async () => {
		const store = createStore({ title: 'initial' });
		const dOld = deferred();
		const dNew = deferred();

		const oldTx = store.transaction({ key: 'rename', optimistic: { title: 'old optimistic' }, promise: dOld.promise });
		const newTx = store.transaction({ key: 'rename', optimistic: { title: 'new optimistic' }, promise: dNew.promise });

		// Newer request completes first with the server-confirmed value.
		dNew.resolve({ title: 'new confirmed' });
		await newTx.promise;
		expect(store.getState().title).toBe('new confirmed');

		// Older request completes late with its own confirmation.
		dOld.resolve({ title: 'old confirmed' });
		await oldTx.promise;

		expect(store.getState().title).toBe('new confirmed');
		expect(oldTx.status).toBe('committed');
		expect(newTx.status).toBe('committed');
	});

	it('protects fields from a newer transaction even across different action keys', async () => {
		const store = createStore({ name: 'a' });
		const d1 = deferred();
		const d2 = deferred();
		const tx1 = store.transaction({ key: 'k1', optimistic: { name: 't1' }, promise: d1.promise });
		const tx2 = store.transaction({ key: 'k2', optimistic: { name: 't2' }, promise: d2.promise });

		d1.resolve({ name: 'c1' }); // stale: tx2 owns name
		await tx1.promise;
		expect(store.getState().name).toBe('t2');

		d2.resolve({ name: 'c2' });
		await tx2.promise;
		expect(store.getState().name).toBe('c2');
	});

	it('supports deleting fields optimistically and restoring them on failure', async () => {
		const store = createStore({ name: 'doc', draft: 'unsaved', meta: { x: 1 } });
		const d = deferred();
		const tx = store.transaction({
			optimistic: { name: 'renamed', draft: REMOVE },
			promise: d.promise
		});

		expect(store.getState()).toEqual({ name: 'renamed', meta: { x: 1 } });
		expect('draft' in store.getState()).toBe(false);

		d.reject(new Error('delete failed'));
		await tx.promise;

		expect(store.getState()).toEqual({ name: 'doc', draft: 'unsaved', meta: { x: 1 } });
	});

	it('does not restore a deleted field when a manual edit re-created it meanwhile', async () => {
		const store = createStore({ oldField: 'value' });
		const d = deferred();
		const tx = store.transaction({ optimistic: { oldField: REMOVE }, promise: d.promise });
		expect('oldField' in store.getState()).toBe(false);

		store.setState({ oldField: 'manually re-added' });
		d.reject(new Error('fail'));
		await tx.promise;

		expect(store.getState().oldField).toBe('manually re-added');
	});

	it('does not restore a deleted field when a newer transaction owns it', async () => {
		const store = createStore({ oldField: 'value' });
		const dA = deferred();
		const dB = deferred();
		const A = store.transaction({ key: 'del', optimistic: { oldField: REMOVE }, promise: dA.promise });
		const B = store.transaction({ key: 'edit', optimistic: { oldField: 'new value' }, promise: dB.promise });

		dA.reject(new Error('A fail'));
		await A.promise;
		expect(store.getState().oldField).toBe('new value');

		dB.resolve();
		await B.promise;
		expect(store.getState().oldField).toBe('new value');
	});

	it('cancels a pending transaction: rolls back, settles waiters and releases registry/signal', async () => {
		const store = createStore({ a: 0, b: 1 });
		const d = deferred();
		const onCancel = jest.fn();
		const tx = store.transaction({
			key: 'cancel-me',
			optimistic: { a: 1, b: REMOVE },
			promise: d.promise,
			onCancel
		});

		expect(store.activeTransactions()).toHaveLength(1);
		const result = tx.cancel('user navigated away');

		expect(result).toBe(tx);
		expect(tx.status).toBe('cancelled');
		expect(tx.cancelled).toBe(true);
		expect(tx.signal.aborted).toBe(true);
		expect(onCancel).toHaveBeenCalledWith(tx, 'user navigated away');
		expect(store.getState()).toEqual({ a: 0, b: 1 }); // both owned fields restored
		expect(store.activeTransactions()).toEqual([]);

		// The awaiting promise resolves (never hangs) with the cancellation descriptor.
		await expect(tx.promise).resolves.toMatchObject({ status: 'cancelled' });

		// A late settlement of the underlying request is ignored.
		d.reject(new Error('late failure'));
		await flush();
		expect(tx.status).toBe('cancelled');
		expect(store.getState()).toEqual({ a: 0, b: 1 });

		// Cancel is idempotent.
		expect(tx.cancel()).toBe(tx);
		expect(store.activeTransactions()).toEqual([]);
	});

	it('cancelTransactions(key) cancels only matching instances', async () => {
		const store = createStore({ x: 0 });
		const d1 = deferred();
		const d2 = deferred();
		const t1 = store.transaction({ key: 'alpha', optimistic: { x: 1 }, promise: d1.promise });
		const t2 = store.transaction({ key: 'beta', optimistic: { x: 2 }, promise: d2.promise });

		const cancelled = store.cancelTransactions('alpha');
		expect(cancelled).toEqual([t1]);
		expect(t1.status).toBe('cancelled');
		expect(t2.status).toBe('pending');
		expect(store.activeTransactions()).toEqual([t2]);

		await t1.promise;
		store.cancelTransactions();
		expect(t2.status).toBe('cancelled');
		await t2.promise;
		expect(store.activeTransactions()).toEqual([]);
	});

	it('supports failure then retry: first rollback, second confirmation wins', async () => {
		const store = createStore({ title: 'draft', attempts: 0 });
		const requests = [];
		const request = jest.fn(() => {
			const d = deferred();
			requests.push(d);
			return d.promise;
		});

		const save = () => store.transaction({
			key: 'save',
			optimistic: { title: 'saving…' },
			promise: request()
		});

		const first = save();
		expect(store.getState().title).toBe('saving…');
		requests[0].reject(new Error('network down'));
		await first.promise;
		expect(store.getState().title).toBe('draft');

		// Retry with a healthy request.
		const second = save();
		expect(store.getState().title).toBe('saving…');
		requests[1].resolve({ title: 'server title' });
		await second.promise;

		expect(request).toHaveBeenCalledTimes(2);
		expect(store.getState().title).toBe('server title');
		expect(store.activeTransactions()).toEqual([]);
	});

	it('keeps ordinary store.action Promise return behavior compatible', async () => {
		const store = createStore({ count: 0 });
		const inc = store.action((state, step) => ({ count: state.count + step }));

		// Synchronous action returns undefined and applies immediately.
		const syncResult = inc(1);
		expect(syncResult).toBeUndefined();
		expect(store.getState().count).toBe(1);

		const asyncAction = store.action(state => new Promise(resolve => setTimeout(() => resolve({ count: state.count + 10 }), 5)));
		const returned = asyncAction();
		expect(returned).toBeInstanceOf(Promise);
		expect(store.getState().count).toBe(1); // promise not resolved yet
		await returned;
		expect(store.getState().count).toBe(11);

		// An action that returns a transaction handle returns the handle and
		// does not let store.action merge the handle into state.
		const d = deferred();
		const txAction = store.action(() => store.transaction({ optimistic: { count: 99 }, promise: d.promise }));
		const ret = txAction();
		expect(isTransaction(ret)).toBe(true);
		expect(store.getState().count).toBe(99);
		d.resolve({ count: 100 });
		await ret.promise;
		expect(store.getState().count).toBe(100);
	});

	it('applies confirmation-only fields that were untouched since start even after earlier settled txs', async () => {
		const store = createStore({ id: 0, name: 'a' });

		// A previous transaction settles and writes `id`.
		const d0 = deferred();
		const previous = store.transaction({ optimistic: { id: 1 }, promise: d0.promise });
		d0.resolve({ id: 1 });
		await previous.promise;
		expect(store.getState().id).toBe(1);

		// New transaction optimistically owns only `name`; its confirmation
		// also carries the server-assigned `id`.
		const d = deferred();
		const tx = store.transaction({ optimistic: { name: 'name-tmp' }, promise: d.promise });
		d.resolve({ id: 42, name: 'name-confirmed' });
		await tx.promise;

		expect(store.getState()).toEqual({ id: 42, name: 'name-confirmed' });
	});

	it('skips confirmation-only fields a concurrent newer transaction touched after start', async () => {
		const store = createStore({ a: 0, b: 0 });
		const d1 = deferred();
		const d2 = deferred();

		const tx1 = store.transaction({ key: 'k1', optimistic: { a: 1 }, promise: d1.promise });
		// tx2 starts after tx1 and touches `b` (not part of tx1's optimistic set).
		const tx2 = store.transaction({ key: 'k2', optimistic: { b: 2 }, promise: d2.promise });

		// tx1's confirmation tries to write both fields.
		d1.resolve({ a: 10, b: 20 });
		await tx1.promise;

		// `a` still owned by tx1 -> confirmed; `b` was written by tx2 after
		// tx1 started -> preserved at tx2's optimistic value.
		expect(store.getState()).toEqual({ a: 10, b: 2 });

		d2.resolve({ b: 200 });
		await tx2.promise;
		expect(store.getState()).toEqual({ a: 10, b: 200 });
	});

	it('notifies subscribers with the transaction phase descriptor as second arg', async () => {
		const store = createStore({ a: 0 });
		const calls = [];
		store.subscribe((state, action) => calls.push(action));
		const d = deferred();
		const tx = store.transaction({ key: 'k', optimistic: { a: 1 }, promise: d.promise });
		d.resolve({ a: 2 });
		await tx.promise;

		expect(calls).toHaveLength(2);
		expect(calls[0]).toMatchObject({ type: 'unistore/transaction', key: 'k', id: tx.id, seq: 1, phase: 'optimistic' });
		expect(calls[1]).toMatchObject({ phase: 'committed' });
	});
});
