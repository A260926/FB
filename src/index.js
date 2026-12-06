import { assign } from './util';
import {
	REMOVE,
	MANUAL_WRITER,
	isTransaction,
	createTransactionEngine
} from './transaction';

export { REMOVE };

/**
 * Creates a new store, which is a tiny evented state container.
 * @name createStore
 * @param {Object} [state={}]		Optional initial state
 * @returns {store}
 * @example
 * let store = createStore();
 * store.subscribe( state => console.log(state) );
 * store.setState({ a: 'b' });   // logs { a: 'b' }
 * store.setState({ c: 'd' });   // logs { a: 'b', c: 'd' }
 */
export default function createStore(state) {
	let listeners = [];
	state = state || {};

	const engine = createTransactionEngine({
		getState: () => state,
		commit
	});

	function unsubscribe(listener) {
		let out = [];
		for (let i=0; i<listeners.length; i++) {
			if (listeners[i]===listener) {
				listener = null;
			}
			else {
				out.push(listeners[i]);
			}
		}
		listeners = out;
	}

	// Merge a patch into the current state in one pass. The REMOVE sentinel
	// deletes a key instead of assigning the sentinel as its value.
	function mergePatch(current, update) {
		let next = assign({}, current);
		for (let key in update) {
			if (update[key] === REMOVE) delete next[key];
			else next[key] = update[key];
		}
		return next;
	}

	/**
	 * Apply a state patch as a single logical commit and notify listeners once.
	 * Every commit records field ownership for the optimistic-transaction engine.
	 * @param {Object} update
	 * @param {Object} [meta]
	 * @param {Boolean} [meta.overwrite]
	 * @param {Object} [meta.writer]		Writer token stamped on touched fields
	 * @param {*} [meta.action]			Second argument passed to listeners
	 */
	function commit(update, meta) {
		meta = meta || {};
		const writer = meta.writer || MANUAL_WRITER;
		if (meta.overwrite) {
			state = update;
			engine.replaceOwners(state || {}, writer);
		}
		else {
			state = mergePatch(state, update);
			engine.recordPatch(update, writer);
		}
		let currentListeners = listeners;
		for (let i=0; i<currentListeners.length; i++) currentListeners[i](state, meta.action);
	}

	function setState(update, overwrite, action) {
		commit(update, { overwrite, action, writer: MANUAL_WRITER });
	}

	/**
	 * An observable state container, returned from {@link createStore}
	 * @name store
	 */

	return /** @lends store */ {

		/**
		 * Create a bound copy of the given action function.
		 * The bound returned function invokes action() and persists the result back to the store.
		 * If the return value of `action` is a Promise, the resolved value will be used as state.
		 * If the action returns a {@link store.transaction} handle, the transaction owns its
		 * optimistic/confirm/rollback commits and the handle is returned untouched.
		 * @param {Function} action	An action of the form `action(state, ...args) -> stateUpdate`
		 * @returns {Function} boundAction()
		 */
		action(action) {
			function apply(result) {
				setState(result, false, action);
			}

			// Note: perf tests verifying this implementation: https://esbench.com/bench/5a295e6299634800a0349500
			return function() {
				let args = [state];
				for (let i=0; i<arguments.length; i++) args.push(arguments[i]);
				let ret = action.apply(this, args);
				// Transaction handles perform their own commits; never merge
				// the handle (or its lifecycle result) into state here.
				if (isTransaction(ret)) return ret;
				if (ret!=null) {
					if (ret.then) return ret.then(apply);
					return apply(ret);
				}
			};
		},

		/**
		 * Start an optimistic action transaction.
		 *
		 * The optimistic patch is committed immediately (one notification),
		 * then `promise` settles:
		 *  - fulfilled with a patch: the confirmed values are merged, but only
		 *    for fields this instance still owns (a newer instance or a manual
		 *    setState that touched the field wins);
		 *  - rejected: the fields this instance still owns are restored to
		 *    their pre-transaction values in a single rollback commit.
		 *
		 * Multiple instances sharing the same `key` are sequenced; a stale
		 * older instance settling late can never overwrite a newer one's
		 * values. The returned handle is thenable (`await tx`), exposes
		 * `status`/`fields`/`signal` and a `cancel()` that rolls back and
		 * releases the transaction's pending registry.
		 *
		 * @param {Object} spec	Options object, or the optimistic patch (positional form below)
		 * @param {Object|Function|Promise} [spec.optimistic]	Patch applied immediately (values may be {@link REMOVE}); may be a `(state) => patch` function
		 * @param {Promise|Function} [spec.promise]	Completion promise, or `(ctx) => Promise` thunk (`ctx: { state, tx, signal, key }`)
		 * @param {String} [spec.key]		Action identity for instance ordering (defaults to a unique id)
		 * @param {Function} [spec.confirm]	`(result, tx) => patch` mapping the fulfillment value to a state patch
		 * @param {Function} [spec.onSuccess]	Called after the confirmation commit
		 * @param {Function} [spec.onError]	Called after the rollback commit with the rejection error
		 * @param {Function} [spec.onCancel]	Called after cancellation
		 * @param {Object} [completionPromise]	Positional form: `transaction(optimisticPatch, completionPromise, options?)`
		 * @returns {Transaction} transaction handle
		 * @example
		 * const tx = store.transaction({
		 *   key: 'saveTitle',
		 *   optimistic: { title: 'Saving…' },
		 *   promise: api.saveTitle('Saving…')
		 * });
		 * tx.promise.then(result => console.log(result.status)); // 'committed' | 'rolled-back' | 'cancelled'
		 * tx.cancel();
		 */
		transaction: engine.transaction,

		/** Alias for {@link store.transaction} emphasizing the optimistic-update intent. */
		optimistic: engine.transaction,

		/** Alias for {@link store.transaction} used by action-style callers. */
		optimisticAction: engine.transaction,

		/**
		 * Snapshot of transaction handles still pending. Useful for tests and
		 * for diagnostics; settling/cancelling removes the handle.
		 * @returns {Array<Transaction>}
		 */
		activeTransactions: engine.activeTransactions,

		/**
		 * Cancel pending transactions (all, or only those with the given key).
		 * Each cancelled transaction rolls back its still-owned fields.
		 * @param {String} [key]
		 * @returns {Array<Transaction>} cancelled handles
		 */
		cancelTransactions: engine.cancelTransactions,

		/** Sentinel for deleting a key inside an optimistic/confirmation patch. */
		REMOVE,

		/**
		 * Apply a partial state object to the current state, invoking registered listeners.
		 * @param {Object} update				An object with properties to be merged into state
		 * @param {Boolean} [overwrite=false]	If `true`, update will replace state instead of being merged into it
		 */
		setState,

		/**
		 * Register a listener function to be called whenever state is changed. Returns an `unsubscribe()` function.
		 * @param {Function} listener	A function to call when state changes. Gets passed the new state.
		 * @returns {Function} unsubscribe()
		 */
		subscribe(listener) {
			listeners.push(listener);
			return () => { unsubscribe(listener); };
		},

		/**
		 * Remove a previously-registered listener function.
		 * @param {Function} listener	The callback previously passed to `subscribe()` that should be removed.
		 * @function
		 */
		unsubscribe,

		/**
		 * Retrieve the current state object.
		 * @returns {Object} state
		 */
		getState() {
			return state;
		}
	};
}
