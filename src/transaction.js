/**
 * Sentinel used as a patch value to delete a key from state.
 *
 * ```js
 * store.transaction({
 *   optimistic: { draft: REMOVE },   // `draft` is removed immediately
 *   promise: api.save()
 * });
 * ```
 *
 * A failed/cancelled transaction restores keys that were absent before its
 * optimistic write by removing them again.
 * @type {Symbol}
 */
export const REMOVE = Symbol('unistore/REMOVE');

/**
 * Brand stamped on every transaction handle so `store.action()` can tell a
 * transaction handle apart from a plain state patch / Promise return value.
 * @type {String}
 */
export const TRANSACTION_BRAND = '@@unistore/transaction';

/**
 * Writer token used for ordinary {@link store.setState} / bound-action commits.
 * Every commit stamps the fields it touches with its writer token; a
 * transaction only rolls back fields whose current writer is still itself.
 */
export const MANUAL_WRITER = { kind: 'manual' };

let transactionSerial = 0;

/**
 * Returns `true` when `value` is a transaction handle created by
 * {@link createTransactionEngine}.
 * @param {*} value
 * @returns {Boolean}
 */
export function isTransaction(value) {
	return !!value && typeof value === 'object' && value[TRANSACTION_BRAND] === true;
}

function hasOwnProperty(object, key) {
	return Object.prototype.hasOwnProperty.call(object, key);
}

function isThenable(value) {
	return !!value && (typeof value === 'object' || typeof value === 'function') && typeof value.then === 'function';
}

/**
 * Normalize the two supported call shapes:
 *
 *   transaction({ optimistic, promise, key, ... })
 *   transaction(optimisticPatch, completionPromise, options?)
 *
 * @param {*} input
 * @param {*} second
 * @param {Object} [third]
 * @returns {Object} normalized options
 */
function normalizeOptions(input, second, third) {
	if (input != null && typeof input === 'object' && !isTransaction(input) && !isThenable(input)) {
		let looksLikeOptions =
			'optimistic' in input || 'optimisticUpdate' in input ||
			'patch' in input || 'update' in input ||
			'promise' in input || 'completion' in input ||
			'request' in input || 'run' in input;
		if (looksLikeOptions) {
			let options = {};
			for (let key in input) options[key] = input[key];
			if (third && typeof third === 'object') {
				for (let key in third) options[key] = third[key];
			}
			return options;
		}
	}
	let options = { optimistic: input, promise: second };
	if (third && typeof third === 'object') {
		for (let key in third) options[key] = third[key];
	}
	return options;
}

function toPatch(patch, state) {
	if (typeof patch === 'function') patch = patch(state);
	if (!patch || typeof patch !== 'object') return {};
	return patch;
}

/**
 * Create the optimistic-transaction engine attached to a store.
 *
 * The engine owns field-level write provenance (`owners`): for every key a
 * commit touches it records the writer token of that commit (a transaction
 * handle or {@link MANUAL_WRITER}). Rollback and late confirmation only touch
 * fields whose current owner is the settling transaction, so concurrent
 * edits and newer transaction instances are never clobbered.
 *
 * @param {Object} deps
 * @param {() => Object} deps.getState
 * @param {(patch: Object, meta: Object) => void} deps.commit
 *        Single logical commit: merge patch (REMOVE-aware), swap state and
 *        notify subscribers exactly once.
 * @returns {{ transaction: Function, recordPatch: Function, replaceOwners: Function, activeTransactions: Function, cancelTransactions: Function }}
 */
export function createTransactionEngine({ getState, commit }) {
	// key -> writer token of the most recent commit touching the key.
	let owners = Object.create(null);

	// Monotonic commit counter and per-key sequence of the last commit that
	// touched the key. Used to decide whether a confirmation-only field was
	// modified after a transaction started.
	let commitSeq = 0;
	let fieldSeq = Object.create(null);

	// Pending transaction handles by id (resource registry for cancellation).
	let active = new Map();

	// Monotonic per-action-key instance sequence, e.g. two clicks on the same
	// action create instances seq 1 and seq 2.
	let keySequences = Object.create(null);

	/**
	 * Record provenance for a merged patch applied by {@link commit}.
	 * @param {Object} patch
	 * @param {Object} writer
	 */
	function recordPatch(patch, writer) {
		if (!patch) return;
		commitSeq += 1;
		for (let key in patch) {
			owners[key] = writer;
			fieldSeq[key] = commitSeq;
		}
	}

	/**
	 * Rebuild provenance after an overwrite (`setState(next, true)`).
	 * @param {Object} nextState
	 * @param {Object} writer
	 */
	function replaceOwners(nextState, writer) {
		owners = Object.create(null);
		fieldSeq = Object.create(null);
		commitSeq += 1;
		if (nextState) {
			for (let key in nextState) {
				owners[key] = writer;
				fieldSeq[key] = commitSeq;
			}
		}
	}

	/**
	 * Snapshot of currently pending transactions (handles). After a
	 * transaction settles or is cancelled its handle leaves this set, which
	 * releases the engine's reference to its waiters/records.
	 * @returns {Array<Object>}
	 */
	function activeTransactions() {
		let out = [];
		active.forEach(tx => out.push(tx));
		return out;
	}

	/**
	 * Cancel every pending transaction for an action key (or all when omitted).
	 * Each cancelled transaction performs its field-scoped rollback.
	 * @param {String} [key]
	 * @returns {Array<Object>} cancelled handles
	 */
	function cancelTransactions(key) {
		let cancelled = [];
		active.forEach(tx => {
			if (key == null || tx.key === key) {
				tx.cancel();
				cancelled.push(tx);
			}
		});
		return cancelled;
	}

	function transaction(input, second, third) {
		const options = normalizeOptions(input, second, third);

		const id = ++transactionSerial;
		const key = options.key != null ? String(options.key) : 'transaction#' + id;
		const seq = (keySequences[key] || 0) + 1;
		keySequences[key] = seq;

		/** @type {Object} Transaction handle (also the writer token for its commits). */
		const tx = {
			[TRANSACTION_BRAND]: true,
			id,
			key,
			seq,
			// 'pending' | 'committed' | 'rolled-back' | 'cancelled'
			status: 'pending',
			cancelled: false,
			// Fields optimistically owned by this instance.
			fields: [],
			error: undefined,
			result: undefined,
			signal: undefined,
			promise: undefined,
			done: undefined,
			cancel: cancelTransaction
		};

		// The handle is thenable so `await store.transaction(...)` works, but
		// the lifecycle promise always resolves with a result descriptor (it
		// never rejects): the caller-supplied completion promise owns failure.
		let resolveDone;
		const done = new Promise(resolve => { resolveDone = resolve; });
		tx.promise = done;
		tx.done = done;
		tx.then = (onFulfilled, onRejected) => done.then(onFulfilled, onRejected);

		// AbortSignal for callers whose request thunk cooperates with it.
		let controller = null;
		if (typeof AbortController === 'function') {
			controller = new AbortController();
			tx.signal = controller.signal;
		}

		active.set(id, tx);

		// Commit counter value before this transaction's optimistic commit;
		// a confirmation-only key is eligible only if untouched since then.
		const startSeq = commitSeq;

		// Per-field baseline captured at the optimistic commit. `had` records
		// key absence so a deleted field can be restored to absent on rollback.
		const records = [];
		const recordKeys = Object.create(null);

		const initialState = getState();
		const optimisticPatch = toPatch(options.optimistic != null ? options.optimistic : options.update, initialState);

		for (let key in optimisticPatch) {
			records.push({ key, had: hasOwnProperty(initialState, key), value: initialState[key] });
			recordKeys[key] = true;
			tx.fields.push(key);
		}

		// One logical optimistic commit -> subscribers/connect render once.
		if (records.length) {
			commit(optimisticPatch, {
				writer: tx,
				action: actionMeta('optimistic')
			});
		}

		// Obtain the completion promise: a Promise directly, or a thunk that
		// receives a context (state, tx, signal) and returns one.
		let completion;
		const source = options.promise != null ? options.promise
			: options.completion != null ? options.completion
				: options.request != null ? options.request
					: options.run;
		try {
			completion = typeof source === 'function'
				? source({ state: getState(), tx, signal: tx.signal, key })
				: source;
		}
		catch (err) {
			completion = Promise.reject(err);
		}

		Promise.resolve(completion).then(
			result => handleFulfilled(result),
			error => handleRejected(error)
		);

		return tx;

		function actionMeta(phase) {
			return { type: 'unistore/transaction', transaction: tx, key, id, seq, phase };
		}

		function deactivate() {
			active.delete(id);
		}

		function finish(status, descriptor) {
			tx.status = status;
			deactivate();
			resolveDone(descriptor);
		}

		/**
		 * Confirmation: merge the server result only for fields this instance
		 * still owns. A newer instance or a manual edit that touched a key
		 * has replaced the owner, so the stale confirmation is skipped for
		 * that key instead of overwriting the newer value.
		 */
		function handleFulfilled(result) {
			if (tx.status !== 'pending') return;

			let patch = result;
			if (typeof options.confirm === 'function') patch = options.confirm(result, tx);
			patch = toPatch(patch, getState());

			const safePatch = {};
			for (let key in patch) {
				if (recordKeys[key]) {
					// Field this instance optimistically wrote: apply only if
					// it still owns the field (no newer writer took it).
					if (owners[key] === tx) safePatch[key] = patch[key];
				}
				// Confirmation-only field: apply unless a commit touched it
				// after this transaction started (manual edit / newer tx).
				else if (fieldSeq[key] === undefined || fieldSeq[key] <= startSeq) {
					safePatch[key] = patch[key];
				}
			}

			if (Object.keys(safePatch).length) {
				commit(safePatch, { writer: tx, action: actionMeta('committed') });
			}

			tx.result = result;
			finish('committed', { status: 'committed', tx, value: result });
			if (typeof options.onSuccess === 'function') options.onSuccess(result, tx);
		}

		/**
		 * Failure rollback: restore each baseline descriptor only for fields
		 * still owned by this transaction, all in a single commit. Fields
		 * touched meanwhile by manual setState or a newer transaction are
		 * left exactly as they are.
		 */
		function handleRejected(error) {
			if (tx.status !== 'pending') return;

			const rollbackPatch = buildRollbackPatch();
			if (Object.keys(rollbackPatch).length) {
				commit(rollbackPatch, { writer: tx, action: actionMeta('rollback') });
			}

			tx.error = error;
			finish('rolled-back', { status: 'rolled-back', tx, error });
			if (typeof options.onError === 'function') options.onError(error, tx);
		}

		function buildRollbackPatch() {
			const patch = {};
			for (let i = 0; i < records.length; i++) {
				const record = records[i];
				if (owners[record.key] !== tx) continue;
				if (!record.had) patch[record.key] = REMOVE;
				else patch[record.key] = record.value;
			}
			return patch;
		}

		/**
		 * Cancel a pending transaction: abort a cooperating request via
		 * `tx.signal`, release the engine's pending registry and resolve
		 * `tx.promise` so awaiters are never left hanging. Its optimistic
		 * fields are rolled back with the same ownership rules as a failure.
		 * The settled completion promise's later settlement is ignored.
		 * @param {*} [reason]
		 * @returns {Object} the transaction handle
		 */
		function cancelTransaction(reason) {
			if (tx.status !== 'pending') return tx;

			tx.cancelled = true;
			if (controller) {
				try { controller.abort(reason); }
				catch (err) { /* already aborted */ }
			}

			const rollbackPatch = buildRollbackPatch();
			if (Object.keys(rollbackPatch).length) {
				commit(rollbackPatch, { writer: tx, action: actionMeta('cancelled') });
			}

			finish('cancelled', { status: 'cancelled', tx, reason });
			if (typeof options.onCancel === 'function') options.onCancel(tx, reason);
			return tx;
		}
	}

	return {
		transaction,
		recordPatch,
		replaceOwners,
		activeTransactions,
		cancelTransactions
	};
}
