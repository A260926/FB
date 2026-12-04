import { addDisposableListener } from '../events';
import { CompositeDisposable, Disposable, IDisposable } from '../lifecycle';
import { PopoutWindow } from '../popoutWindow';
import { getGridLocation } from '../gridview/gridview';
import { sequenceEquals } from '../array';
import type { DockviewComponent } from './dockviewComponent';
import type { DockviewGroupPanel } from './dockviewGroupPanel';
import type { DockviewPanel } from './dockviewPanel';
import type {
    AddPopoutGroupsOptions,
    DockviewPopoutGroupOptions,
} from './dockviewComponent';

/**
 * Default maximum time to wait for every popout window of a batch to finish
 * loading before the batch is cancelled.
 */
export const DEFAULT_POPOUT_GROUPS_TIMEOUT_MS = 5000;

/**
 * Handle returned by {@link DockviewComponent.createPopoutGroupWindow}.
 *
 * The window has already been opened (synchronously) but the group has not
 * yet been migrated into it. Migration is performed later by
 * {@link DockviewComponent.commitPopoutGroupWindow} once every window of the
 * batch has loaded successfully.
 */
export interface PopoutGroupWindowHandle {
    readonly groupId: string;
    readonly popoutWindow: PopoutWindow;
    readonly popoutWindowDisposable: CompositeDisposable;
    readonly openPromise: Promise<HTMLElement | null>;
}

export interface CommitPopoutGroupParams {
    readonly itemToPopout: DockviewPanel | DockviewGroupPanel;
    readonly options?: DockviewPopoutGroupOptions;
    readonly groupId: string;
    readonly popoutWindow: PopoutWindow;
    readonly popoutWindowDisposable: CompositeDisposable;
    readonly popoutContainer: HTMLElement | null;
}

type PopoutBatchFailureReason =
    | 'blocked'
    | 'load-error'
    | 'closed'
    | 'timeout'
    | 'aborted'
    | 'mutation'
    | 'disposed';

type EntryOutcome =
    | { status: 'loaded'; container: HTMLElement }
    | { status: 'blocked'; reason: 'blocked' }
    | { status: 'error'; reason: 'load-error'; error: unknown }
    | { status: 'closed'; reason: 'closed' };

interface BatchEntry {
    readonly group: DockviewGroupPanel;
    readonly handle: PopoutGroupWindowHandle;
    /** The loaded popout container, set once the load promise resolves. */
    container: HTMLElement | null;
    readonly closedPromise: Promise<void>;
    readonly resolveClosed: () => void;
    /** Grid location of the group when the batch started, used to detect moves. */
    readonly gridLocationAtStart: number[] | null;
}

/**
 * Coordinates a single {@link DockviewComponent.addPopoutGroups} call.
 *
 * Every window is opened in the synchronous phase of the call. The coordinator
 * then waits for all windows to load (racing cancellation, timeout, early
 * close and editor mutations) and only invokes the component migration once,
 * synchronously for every group, so layout subscribers observe the complete new
 * layout rather than a sequence of partial migrations.
 *
 * On any failure all windows opened by the batch are closed and no group is
 * migrated.
 */
export class PopoutGroupsBatchCoordinator implements IDisposable {
    readonly promise: Promise<boolean>;

    private resolvePromise: (result: boolean) => void = () => undefined;
    private _settled = false;

    get isSettled(): boolean {
        return this._settled;
    }

    private readonly listeners = new CompositeDisposable();
    private readonly entries: BatchEntry[] = [];
    private timeoutId: ReturnType<typeof setTimeout> | undefined;

    constructor(
        private readonly component: DockviewComponent,
        private readonly groups: readonly DockviewGroupPanel[],
        private readonly options: AddPopoutGroupsOptions
    ) {
        this.promise = new Promise<boolean>((resolve) => {
            this.resolvePromise = resolve;
        });
    }

    /**
     * Opens all windows synchronously and starts waiting for their loads.
     * Returns the batch result promise.
     */
    start(): Promise<boolean> {
        if (this.options.signal?.aborted) {
            this.fail('aborted');
            return this.promise;
        }

        // Open every window within the synchronous execution phase of the
        // calling addPopoutGroups invocation; never wait for one page to load
        // before opening the next window.
        for (const group of this.groups) {
            this.entries.push(this.createEntry(group));
        }

        const timeoutMs =
            this.options.timeoutMs ?? DEFAULT_POPOUT_GROUPS_TIMEOUT_MS;

        if (Number.isFinite(timeoutMs) && timeoutMs > 0) {
            this.timeoutId = setTimeout(() => {
                this.fail('timeout');
            }, timeoutMs);
        }

        const signal = this.options.signal;
        if (signal) {
            const abortHandler = () => {
                this.fail('aborted');
            };
            signal.addEventListener('abort', abortHandler);
            this.listeners.addDisposables(
                Disposable.from(() => {
                    signal.removeEventListener('abort', abortHandler);
                })
            );
        }

        this.listeners.addDisposables(
            this.component.onDidLayoutChange(() => {
                this.handleLayoutChange();
            })
        );

        void this.waitForAll();

        return this.promise;
    }

    /**
     * Called when the owning DockviewComponent is disposed while the batch is
     * still pending. Ends the wait, releases every listener and closes the
     * windows opened by this batch so the returned promise never hangs.
     */
    dispose(): void {
        this.fail('disposed');
    }

    private createEntry(group: DockviewGroupPanel): BatchEntry {
        const handle = this.component.createPopoutGroupWindow(group);

        let resolveClosed!: () => void;
        const closedPromise = new Promise<void>((resolve) => {
            resolveClosed = resolve;
        });

        const entry: BatchEntry = {
            group,
            handle,
            container: null,
            closedPromise,
            resolveClosed,
            gridLocationAtStart:
                group.api.location.type === 'grid'
                    ? getGridLocation(group.element)
                    : null,
        };

        const externalWindow = handle.popoutWindow.window;

        if (externalWindow) {
            // The popup may be closed before its load event completes.
            this.listeners.addDisposables(
                addDisposableListener(externalWindow, 'unload', () => {
                    if (entry.container === null) {
                        this.markEntryClosed(entry);
                    }
                })
            );
        }

        this.listeners.addDisposables(
            handle.popoutWindow.onDidClose(() => {
                if (entry.container === null) {
                    this.markEntryClosed(entry);
                }
            })
        );

        // While the batch is waiting the editor remains fully interactive.
        // Any change to the members, active tab or location of one of the
        // selected groups invalidates the requested batch and cancels it;
        // listeners are scoped per group so operations on other groups do
        // not cancel the batch and are never rolled back.
        this.listeners.addDisposables(
            group.model.onDidAddPanel(() => {
                this.fail('mutation');
            }),
            group.model.onDidRemovePanel(() => {
                this.fail('mutation');
            }),
            group.model.onDidActivePanelChange(() => {
                this.fail('mutation');
            }),
            group.api.onDidLocationChange(() => {
                this.fail('mutation');
            })
        );

        return entry;
    }

    private markEntryClosed(entry: BatchEntry): void {
        entry.resolveClosed();
        this.fail('closed');
    }

    private handleLayoutChange(): void {
        if (this._settled) {
            return;
        }

        // Grid-internal moves do not change `location.type`; compare the grid
        // location captured when the batch started.
        for (const entry of this.entries) {
            const startLocation = entry.gridLocationAtStart;
            if (
                startLocation !== null &&
                !sequenceEquals(
                    startLocation,
                    getGridLocation(entry.group.element)
                )
            ) {
                this.fail('mutation');
                return;
            }
        }
    }

    private async waitForAll(): Promise<void> {
        const outcomes = await Promise.all(
            this.entries.map((entry) => this.waitForEntry(entry))
        );

        // The batch may have been cancelled (abort/timeout/mutation/close/
        // dispose) while the load promises were settling; late loads must
        // never migrate the groups or emit layout notifications.
        if (this._settled) {
            return;
        }

        for (const outcome of outcomes) {
            if (outcome.status === 'blocked') {
                this.fail('blocked');
                return;
            }
            if (outcome.status === 'error') {
                this.fail('load-error');
                return;
            }
            if (outcome.status === 'closed') {
                this.fail('closed');
                return;
            }
        }

        this.commit();
    }

    private waitForEntry(entry: BatchEntry): Promise<EntryOutcome> {
        const loadOutcome: Promise<EntryOutcome> =
            entry.handle.openPromise.then(
                (container) => {
                    if (container === null) {
                        return { status: 'blocked', reason: 'blocked' };
                    }
                    entry.container = container;
                    return { status: 'loaded', container };
                },
                (error: unknown) => {
                    return { status: 'error', reason: 'load-error', error };
                }
            );

        const closedOutcome: Promise<EntryOutcome> =
            entry.closedPromise.then(() => {
                return { status: 'closed', reason: 'closed' };
            });

        return Promise.race([loadOutcome, closedOutcome]);
    }

    /**
     * Migrates every group into its loaded window in one synchronous pass.
     * The per-group migration is the same proven path used by
     * {@link DockviewComponent.addPopoutGroup}; because all migrations run in
     * the same microtask the coalesced `onDidLayoutChange` event fires once
     * after the complete new layout is in place.
     */
    private commit(): void {
        if (this._settled) {
            return;
        }

        this.clearTimeout();

        // Stop observing mutations and window closure before migrating: the
        // transfer itself removes/adds panels and changes active tabs as part
        // of the atomic commit.
        this.listeners.dispose();

        const committed: BatchEntry[] = [];

        try {
            for (const entry of this.entries) {
                const result = this.component.commitPopoutGroupWindow({
                    itemToPopout: entry.group,
                    groupId: entry.handle.groupId,
                    popoutWindow: entry.handle.popoutWindow,
                    popoutWindowDisposable: entry.handle
                        .popoutWindowDisposable,
                    popoutContainer: entry.container,
                });

                if (!result) {
                    throw new Error(
                        'dockview: popout group commit returned false'
                    );
                }

                committed.push(entry);
            }
        } catch (error) {
            console.error('dockview: failed to commit popout groups batch.', error);

            // Only clean up windows whose migration did not run; already
            // committed groups keep their standard popout lifecycle (closing
            // the window re-docks the group).
            for (const entry of this.entries) {
                if (!committed.includes(entry)) {
                    this.disposeEntry(entry);
                }
            }

            this._settled = true;
            this.component.notifyPopoutWindowOpenFailure();
            this.resolvePromise(false);
            return;
        }

        this._settled = true;
        this.resolvePromise(true);
    }

    private fail(reason: PopoutBatchFailureReason): void {
        if (this._settled) {
            return;
        }

        this._settled = true;
        this.clearTimeout();

        // Release every coordinator listener (abort signal, timer-adjacent
        // events, per-group mutations and window close detection).
        this.listeners.dispose();

        // Close every window opened by this batch; no migration has run so the
        // panels and their active state remain exactly where they were.
        for (const entry of this.entries) {
            this.disposeEntry(entry);
        }

        if (
            reason === 'blocked' ||
            reason === 'load-error' ||
            reason === 'closed'
        ) {
            this.component.notifyPopoutWindowOpenFailure();
        }

        this.resolvePromise(false);
    }

    private clearTimeout(): void {
        if (this.timeoutId !== undefined) {
            clearTimeout(this.timeoutId);
            this.timeoutId = undefined;
        }
    }

    private disposeEntry(entry: BatchEntry): void {
        try {
            entry.handle.popoutWindowDisposable.dispose();
        } catch (error) {
            console.error('dockview: failed to close batch popout window.', error);
        }
    }
}
