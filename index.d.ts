// T - Wrapped component props
// S - Wrapped component state
// K - Store state
// I - Injected props to wrapped component

export type Listener<K> = (state: K, action?: Action<K> | TransactionActionMeta<K>) => void;
export type Unsubscribe = () => void;
export type Action<K> = (state: K, ...args: any[]) => void;
export type BoundAction = (...args: any[]) => void;

/**
 * Sentinel value placed in a patch to delete a key from state.
 * Imported as `import { REMOVE } from 'unistore'`.
 */
export declare const REMOVE: unique symbol;

export type TransactionStatus = 'pending' | 'committed' | 'rolled-back' | 'cancelled';

/** Descriptor passed to subscribers as the second argument for transaction commits. */
export interface TransactionActionMeta<K = any> {
	type: 'unistore/transaction';
	transaction: Transaction<K>;
	key: string;
	id: number;
	seq: number;
	phase: 'optimistic' | 'committed' | 'rollback' | 'cancelled';
}

/** Result descriptor resolved by {@link Transaction.promise} / `await tx`. */
export interface TransactionResult<K = any, T = any> {
	status: Exclude<TransactionStatus, 'pending'>;
	tx: Transaction<K>;
	value?: T;
	error?: unknown;
	reason?: unknown;
}

/**
 * Handle returned by {@link Store.transaction}. It is thenable: `await tx`
 * resolves with a {@link TransactionResult} and never rejects (the caller
 * supplied completion promise owns failure).
 */
export interface Transaction<K = any, T = any> extends PromiseLike<TransactionResult<K, T>> {
	readonly '@@unistore/transaction': true;
	readonly id: number;
	readonly key: string;
	readonly seq: number;
	status: TransactionStatus;
	cancelled: boolean;
	/** State keys optimistically owned by this instance. */
	fields: Array<keyof K & string>;
	error?: unknown;
	result?: T;
	/** Aborted when {@link cancel} is called (when AbortController is available). */
	readonly signal?: AbortSignal;
	/** Lifecycle promise resolving with the terminal result descriptor. */
	promise: Promise<TransactionResult<K, T>>;
	done: Promise<TransactionResult<K, T>>;
	/** Roll back still-owned fields and release the transaction. */
	cancel(reason?: unknown): Transaction<K, T>;
}

/** Context handed to a promise-thunk completion source. */
export interface TransactionContext<K = any> {
	state: K;
	tx: Transaction<K>;
	signal?: AbortSignal;
	key: string;
}

export interface TransactionOptions<K = any, T = any> {
	/** Stable action identity. Instances sharing a key are sequenced; a stale
	 *  older instance cannot overwrite a newer instance's values. Defaults to
	 *  a unique id per transaction. */
	key?: string;
	/** Patch committed immediately when the transaction starts. Values may
	 *  be the {@link REMOVE} sentinel to delete a key. May be a function of
	 *  the current state returning the patch. */
	optimistic?: Partial<K> | ((state: K) => Partial<K> | void);
	/** Alias for `optimistic`. */
	optimisticUpdate?: Partial<K> | ((state: K) => Partial<K> | void);
	/** Alias for `optimistic`. */
	patch?: Partial<K> | ((state: K) => Partial<K> | void);
	/** Completion promise resolving to a confirmation patch (or any result
	 *  mapped via `confirm`), or rejecting to trigger the field-scoped rollback. */
	promise?: Promise<T> | ((ctx: TransactionContext<K>) => Promise<T> | T);
	/** Alias for `promise`. */
	completion?: Promise<T> | ((ctx: TransactionContext<K>) => Promise<T> | T);
	/** Alias for `promise`. */
	request?: Promise<T> | ((ctx: TransactionContext<K>) => Promise<T> | T);
	/** Alias for `promise`. */
	run?: Promise<T> | ((ctx: TransactionContext<K>) => Promise<T> | T);
	/** Map the fulfillment value to the state patch applied on confirmation. */
	confirm?: (result: T, tx: Transaction<K, T>) => Partial<K> | void;
	onSuccess?: (result: T, tx: Transaction<K, T>) => void;
	onError?: (error: unknown, tx: Transaction<K, T>) => void;
	onCancel?: (tx: Transaction<K, T>, reason?: unknown) => void;
}

export interface Store<K> {
	action(action: Action<K>): BoundAction;
	/**
	 * Start an optimistic action transaction.
	 *
	 * `store.transaction({ optimistic, promise })` commits the optimistic
	 * patch immediately; on rejection it restores only the fields this
	 * transaction still owns (fields touched by manual setState or newer
	 * transactions are preserved), in a single rollback commit.
	 */
	transaction<T = any>(options: TransactionOptions<K, T>): Transaction<K, T>;
	/** Positional form: `transaction(optimisticPatch, completionPromise, options?)`. */
	transaction<T = any>(
		optimistic: Partial<K> | ((state: K) => Partial<K> | void),
		promise: Promise<T> | ((ctx: TransactionContext<K>) => Promise<T> | T),
		options?: Omit<TransactionOptions<K, T>, 'optimistic' | 'promise'>
	): Transaction<K, T>;
	/** Alias for {@link Store.transaction}. */
	optimistic<T = any>(options: TransactionOptions<K, T>): Transaction<K, T>;
	/** Alias for {@link Store.transaction}. */
	optimisticAction<T = any>(options: TransactionOptions<K, T>): Transaction<K, T>;
	/** Pending transaction handles (registry released on settle/cancel). */
	activeTransactions(): Array<Transaction<K>>;
	/** Cancel pending transactions, optionally restricted to one action key. */
	cancelTransactions(key?: string): Array<Transaction<K>>;
	/** Sentinel for deleting a key inside a patch. */
	readonly REMOVE: typeof REMOVE;
	setState<U extends keyof K>(update: Pick<K, U>, overwrite?: boolean, action?: Action<K>): void;
	subscribe(f: Listener<K>): Unsubscribe;
	unsubscribe(f: Listener<K>): void;
	getState(): K;
}

export default function createStore<K>(state?: K): Store<K>;

export type ActionFn<K> = (state: K, ...args: any[]) => Promise<Partial<K>> | Partial<K> | void;

export interface ActionMap<K> {
	[actionName: string]: ActionFn<K>;
}

export type ActionCreator<K> = (store: Store<K>) => ActionMap<K>;

export type StateMapper<T, K, I> = (state: K, props: T) => I;
