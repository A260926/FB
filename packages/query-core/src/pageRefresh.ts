import { notifyManager } from './notifyManager'
import { createRetryer } from './retryer'
import { addConsumeAwareSignal, ensureQueryFn } from './utils'
import type { Query } from './query'
import type { Retryer, RetryDelayValue, RetryValue } from './retryer'
import type {
  DefaultError,
  InfiniteData,
  NetworkMode,
  QueryFunction,
  QueryKey,
  QueryMeta,
  RefreshPageResult,
  SkipToken,
} from './types'

/**
 * The subset of observer/query options a single-page refresh runs with. It is snapshotted
 * from the initiating observer's options at call time: the refresh keeps the same retry,
 * retry delay, network mode and `queryFn`/context as that fetch configuration, and its
 * retries only ever re-request the one targeted page param.
 */
export interface PageRefreshOptions<
  TQueryFnData = unknown,
  TError = DefaultError,
  TQueryKey extends QueryKey = QueryKey,
  TPageParam = unknown,
> {
  queryKey: TQueryKey
  queryFn?: QueryFunction<TQueryFnData, TQueryKey, TPageParam> | SkipToken
  meta?: QueryMeta
  retry?: RetryValue<TError>
  retryDelay?: RetryDelayValue<TError>
  networkMode?: NetworkMode
}

/**
 * Validates the `index` argument of {@link InfiniteQueryObserver.refreshPage} against the
 * cached pages array at call time.
 *
 * @param data - The query's current infinite data, if any.
 * @param index - The caller-supplied index into `data.pages`.
 * @throws {RangeError} When there is no cached pages array (or it is empty) or `index` is not
 * an integer in `[0, pages.length - 1]`. The caller must reject with this error without
 * invoking `queryFn`.
 */
export function assertRefreshPageIndex(
  data: InfiniteData<unknown> | undefined,
  index: unknown,
): asserts index is number {
  const pages = data?.pages

  if (
    !Array.isArray(pages) ||
    pages.length === 0 ||
    typeof index !== 'number' ||
    !Number.isInteger(index) ||
    index < 0 ||
    index >= pages.length
  ) {
    const maxIndex = Array.isArray(pages) ? pages.length - 1 : -1
    throw new RangeError(
      `refreshPage(index): index must be an integer within the cached pages range [0, ${maxIndex}], received ${String(
        index,
      )}`,
    )
  }
}

interface PageRefreshEntry {
  id: number
  /** The page param captured at call time — the permanent identifier of the page range. */
  pageParam: unknown
  /**
   * Token identifying the exact residency of `pageParam` this refresh was launched against.
   * It survives index shifts (other pages being evicted) but is replaced when the param
   * leaves the window and is later loaded again.
   */
  occupancy: object
  abortController: AbortController
  retryer: Retryer<unknown>
  settled: boolean
  resolve: (result: RefreshPageResult<unknown>) => void
  reject: (error: unknown) => void
}

/**
 * Owns all in-flight single-page refreshes of one {@link Query}.
 *
 * The registry is shared by every observer of the query, so `isRefreshingPage` and the
 * effective `isFetching` flag are consistent across observers. Each refresh runs on its own
 * {@link Retryer}, independent of the query's main fetch slot: paging and whole-list
 * refetches run in parallel and never cancel a page refresh or vice versa.
 *
 * Write admission is governed by two checks at completion time:
 * 1. The captured page param still occupies the same residency token (index shifts are fine;
 *    eviction followed by re-entry is not).
 * 2. This refresh is the latest one launched for that residency (a newer same-page refresh
 *    alone owns the write, even if it settles first/fails).
 *
 * All cache writes happen through a single paired `{ pages, pageParams }` replacement on the
 * owning query, so readers never observe a half-updated list.
 */
export class PageRefreshManager {
  #query: Query<any, any, any, any>
  #entries = new Map<number, PageRefreshEntry>()
  /** Residency token for every page param currently present in the cached window. */
  #occupancies = new Map<unknown, object>()
  /** Id of the most recently launched refresh per page residency. */
  #latestByOccupancy = new Map<object, number>()
  #nextId = 1

  constructor(query: Query<any, any, any, any>) {
    this.#query = query
  }

  /**
   * Whether at least one page refresh (including its retries and waits) is still active.
   */
  isRefreshing(): boolean {
    return this.#entries.size > 0
  }

  /**
   * Reconciles residency tokens with the page params currently in the cache. Params that
   * left the window lose their token (and their latest-refresh marker); a param that comes
   * back gets a freshly minted token, which invalidates any refresh still in flight against
   * the previous residency.
   * @param data - The query's current infinite data.
   */
  reconcile(data: InfiniteData<unknown> | undefined): void {
    const params = data?.pageParams

    if (!Array.isArray(params)) {
      this.#occupancies.clear()
      this.#latestByOccupancy.clear()
      return
    }

    const currentParams = new Set<unknown>()
    for (const pageParam of params) {
      currentParams.add(pageParam)
      if (!this.#occupancies.has(pageParam)) {
        this.#occupancies.set(pageParam, {})
      }
    }

    for (const [pageParam, token] of this.#occupancies) {
      if (!currentParams.has(pageParam)) {
        this.#occupancies.delete(pageParam)
        this.#latestByOccupancy.delete(token)
      }
    }
  }

  /**
   * Starts a page refresh for the page currently at `index`. The index and page param are
   * captured synchronously before any request is made.
   * @param index - The validated index into the cached pages array at call time.
   * @param options - The initiating observer's options (retry/retryDelay/networkMode/queryFn).
   * @returns A promise settling with the refresh outcome, or rejecting with the final fetch
   * error / cancellation error.
   */
  start(
    index: number,
    options: PageRefreshOptions<any, any, any, any>,
  ): Promise<RefreshPageResult<unknown>> {
    const query = this.#query
    const data = query.state.data as InfiniteData<unknown> | undefined

    this.reconcile(data)

    // The caller validated the index against the same state; keep the lookup defensive.
    const pageParam = data?.pageParams[index]

    let occupancy = pageParam !== undefined
      ? this.#occupancies.get(pageParam)
      : undefined
    if (!occupancy) {
      occupancy = {}
      if (pageParam !== undefined) {
        this.#occupancies.set(pageParam, occupancy)
      }
    }

    const id = this.#nextId++
    const abortController = new AbortController()

    let resolveEntry!: (result: RefreshPageResult<unknown>) => void
    let rejectEntry!: (error: unknown) => void
    const resultPromise = new Promise<RefreshPageResult<unknown>>(
      (resolve, reject) => {
        resolveEntry = resolve
        rejectEntry = reject
      },
    )

    const entry: PageRefreshEntry = {
      id,
      pageParam,
      occupancy,
      abortController,
      retryer: undefined as unknown as Retryer<unknown>,
      settled: false,
      resolve: resolveEntry,
      reject: rejectEntry,
    }

    const fetchPage = (): Promise<unknown> => {
      const queryFn = ensureQueryFn(options as Parameters<typeof ensureQueryFn>[0])

      const queryFnContext: Record<string, unknown> = {
        client: query.queryClient,
        queryKey: query.queryKey,
        pageParam,
        meta: options.meta,
      }

      // Same consume-aware signal wiring as the infinite query behavior: the abort signal is
      // only exposed to queryFn code that actually reads it.
      addConsumeAwareSignal(
        queryFnContext,
        () => abortController.signal,
        () => {},
      )

      return Promise.resolve(
        queryFn(queryFnContext as Parameters<typeof queryFn>[0]),
      )
    }

    const retryer = createRetryer<unknown, unknown>({
      fn: fetchPage,
      onCancel: () => {
        abortController.abort()
      },
      retry: options.retry,
      retryDelay: options.retryDelay,
      networkMode: options.networkMode,
      canRun: () => true,
    })
    entry.retryer = retryer

    this.#entries.set(id, entry)
    this.#latestByOccupancy.set(occupancy, id)
    this.#notifyObservers()

    retryer.start()

    void retryer.promise.then(
      (page) => this.#handleSuccess(entry, page),
      (error) => this.#handleFailure(entry, error),
    )

    return resultPromise
  }

  /**
   * Resumes any page refresh retryer that is waiting for network/focus conditions (or a retry
   * pause), mirroring {@link Query} forwarding focus/online events to its main retryer.
   */
  continueAll(): void {
    for (const entry of this.#entries.values()) {
      if (!entry.settled) {
        entry.retryer.continue()
      }
    }
  }

  /**
   * Cancels every active page refresh (its current attempt, pending retries and retry waits)
   * with the given cancellation options. Called by `Query.cancel`, and therefore by
   * `cancelQueries`, `removeQueries`, `clear` and query destruction.
   */
  cancelAll(options?: { revert?: boolean; silent?: boolean }): void {
    for (const entry of this.#entries.values()) {
      if (!entry.settled) {
        entry.retryer.cancel(options)
      }
    }
  }

  #handleSuccess(entry: PageRefreshEntry, page: unknown): void {
    if (entry.settled) {
      return
    }
    entry.settled = true
    this.#entries.delete(entry.id)

    const data = this.#query.state.data as InfiniteData<unknown> | undefined
    const pageParams = data?.pageParams
    const pages = data?.pages

    const residencyMatches =
      Array.isArray(pageParams) &&
      Array.isArray(pages) &&
      this.#occupancies.get(entry.pageParam) === entry.occupancy &&
      pageParams.indexOf(entry.pageParam) !== -1

    const isLatestRefresh =
      this.#latestByOccupancy.get(entry.occupancy) === entry.id

    if (!residencyMatches || !isLatestRefresh) {
      // The targeted page was evicted/re-entered under a new residency, or a newer refresh
      // for the same resident page owns the write. Drop the response without touching data.
      this.#notifyObservers()
      entry.resolve({ status: 'discarded', pageParam: entry.pageParam })
      return
    }

    // The window may have shifted while the request was in flight (e.g. an append evicted the
    // head): relocate the captured param to its current aligned index.
    const currentIndex = pageParams!.indexOf(entry.pageParam)

    // Build the complete paired list in one object; the query applies structural sharing and
    // dispatches a single state update, so pages and pageParams are never observed half-updated.
    const nextData: InfiniteData<unknown> = {
      pages: [...pages!],
      pageParams: [...pageParams!],
    }
    nextData.pages[currentIndex] = page

    // The dispatch notifies observers with the refresh no longer active and the new data.
    this.#query.replacePageRefreshData(nextData)

    entry.resolve({ status: 'updated', pageParam: entry.pageParam })
  }

  #handleFailure(entry: PageRefreshEntry, error: unknown): void {
    if (entry.settled) {
      return
    }
    entry.settled = true
    this.#entries.delete(entry.id)

    this.#notifyObservers()

    // Propagate the final error (including a CancelledError from cancellation) to the caller;
    // no query state or cached list is modified by a page refresh failure.
    entry.reject(error)
  }

  #notifyObservers(): void {
    notifyManager.batch(() => {
      this.#query.observers.slice().forEach((observer) => {
        observer.onQueryUpdate()
      })
    })
  }
}
