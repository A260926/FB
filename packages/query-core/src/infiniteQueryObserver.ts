import { hasNextPage, hasPreviousPage } from './infiniteQueryBehavior'
import { assertRefreshPageIndex } from './pageRefresh'
import type { PageRefreshOptions } from './pageRefresh'
import { QueryObserver } from './queryObserver'
import type { Query } from './query'
import type { QueryClient } from './queryClient'
import type { Subscribable } from './subscribable'
import type {
  DefaultError,
  DefaultedInfiniteQueryObserverOptions,
  FetchNextPageOptions,
  FetchPreviousPageOptions,
  InfiniteData,
  InfiniteQueryObserverBaseResult,
  InfiniteQueryObserverOptions,
  InfiniteQueryObserverResult,
  QueryKey,
  RefreshPageResult,
} from './types'

type InfiniteQueryObserverListener<TData, TError> = (
  result: InfiniteQueryObserverResult<TData, TError>,
) => void

/**
 * An `InfiniteQueryObserver` extends `QueryObserver` to observe and switch
 * between infinite queries. It augments the base `QueryObserverResult` with
 * infinite-query-specific fields and methods, such as `hasNextPage` and
 * `fetchNextPage`, and is the primitive that framework adapters (e.g.
 * `useInfiniteQuery`) build their hooks on top of.
 * @example
 * ```ts
 * const observer = new InfiniteQueryObserver(queryClient, {
 *   queryKey: ['projects'],
 *   queryFn: ({ pageParam }) => fetchProjects(pageParam),
 *   initialPageParam: 0,
 *   getNextPageParam: (lastPage) => lastPage.nextCursor,
 * })
 *
 * const unsubscribe = observer.subscribe((result) => console.log(result))
 * ```
 */
export class InfiniteQueryObserver<
  TQueryFnData = unknown,
  TError = DefaultError,
  TData = InfiniteData<TQueryFnData>,
  TQueryKey extends QueryKey = QueryKey,
  TPageParam = unknown,
> extends QueryObserver<
  TQueryFnData,
  TError,
  TData,
  InfiniteData<TQueryFnData, TPageParam>,
  TQueryKey
> {
  // Type override
  override subscribe!: Subscribable<
    InfiniteQueryObserverListener<TData, TError>
  >['subscribe']

  // Type override
  override getCurrentResult!: ReplaceReturnType<
    QueryObserver<
      TQueryFnData,
      TError,
      TData,
      InfiniteData<TQueryFnData, TPageParam>,
      TQueryKey
    >['getCurrentResult'],
    InfiniteQueryObserverResult<TData, TError>
  >

  // Type override
  protected override fetch!: ReplaceReturnType<
    QueryObserver<
      TQueryFnData,
      TError,
      TData,
      InfiniteData<TQueryFnData, TPageParam>,
      TQueryKey
    >['fetch'],
    Promise<InfiniteQueryObserverResult<TData, TError>>
  >

  constructor(
    client: QueryClient,
    options: InfiniteQueryObserverOptions<
      TQueryFnData,
      TError,
      TData,
      TQueryKey,
      TPageParam
    >,
  ) {
    super(client, options)
  }

  protected override bindMethods(): void {
    super.bindMethods()
    this.fetchNextPage = this.fetchNextPage.bind(this)
    this.fetchPreviousPage = this.fetchPreviousPage.bind(this)
    this.refreshPage = this.refreshPage.bind(this)
  }

  /**
   * Updates the observer's options. Behaves the same as
   * `QueryObserver.setOptions`, additionally marking the options as
   * belonging to an infinite query before delegating to the base
   * implementation.
   * @param options - The new infinite query observer options.
   */
  override setOptions(
    options: InfiniteQueryObserverOptions<
      TQueryFnData,
      TError,
      TData,
      TQueryKey,
      TPageParam
    >,
  ): void {
    options._type = 'infinite'
    super.setOptions(options)
  }

  /**
   * The infinite-query counterpart of {@link QueryObserver#getOptimisticResult}, marking the
   * options as an infinite query before delegating to it. Called by framework adapters (e.g.
   * `useInfiniteQuery`) ahead of subscribing, to compute the current `InfiniteQueryObserverResult`
   * synchronously.
   * @param options - The defaulted infinite query observer options to compute the result for.
   * @returns The result for the given options.
   */
  override getOptimisticResult(
    options: DefaultedInfiniteQueryObserverOptions<
      TQueryFnData,
      TError,
      TData,
      TQueryKey,
      TPageParam
    >,
  ): InfiniteQueryObserverResult<TData, TError> {
    options._type = 'infinite'
    return super.getOptimisticResult(options) as InfiniteQueryObserverResult<
      TData,
      TError
    >
  }

  /**
   * Fetches the next page of the infinite query and returns a promise that
   * resolves with the resulting `InfiniteQueryObserverResult`. The page
   * param used for the fetch is determined by `getNextPageParam`, which
   * receives the current pages/page params and whose result also determines
   * `hasNextPage`.
   * @param options - Set `cancelRefetch` to `false` to ignore the call while a fetch is running,
   * and `throwOnError` to `true` to reject when the fetch fails.
   * @returns A promise that resolves with the result after the next page is fetched. With
   * `cancelRefetch: false`, a running fetch is reused instead, so the next page may not be fetched.
   * @see {@link InfiniteQueryObserver#fetchPreviousPage}
   * @example
   * ```ts
   * const { hasNextPage } = observer.getCurrentResult()
   *
   * if (hasNextPage) {
   *   await observer.fetchNextPage()
   * }
   * ```
   */
  fetchNextPage(
    options?: FetchNextPageOptions,
  ): Promise<InfiniteQueryObserverResult<TData, TError>> {
    return this.fetch({
      ...options,
      meta: {
        fetchMore: { direction: 'forward' },
      },
    })
  }

  /**
   * Fetches the previous page of the infinite query and returns a promise
   * that resolves with the resulting `InfiniteQueryObserverResult`. The page
   * param used for the fetch is determined by `getPreviousPageParam`, which
   * receives the current pages/page params and whose result also determines
   * `hasPreviousPage`.
   * @param options - Set `cancelRefetch` to `false` to ignore the call while a fetch is running,
   * and `throwOnError` to `true` to reject when the fetch fails.
   * @returns A promise that resolves with the result after the previous page is fetched. With
   * `cancelRefetch: false`, a running fetch is reused instead, so the previous page may not be fetched.
   * @see {@link InfiniteQueryObserver#fetchNextPage}
   * @example
   * ```ts
   * const { hasPreviousPage } = observer.getCurrentResult()
   *
   * if (hasPreviousPage) {
   *   await observer.fetchPreviousPage()
   * }
   * ```
   */
  fetchPreviousPage(
    options?: FetchPreviousPageOptions,
  ): Promise<InfiniteQueryObserverResult<TData, TError>> {
    return this.fetch({
      ...options,
      meta: {
        fetchMore: { direction: 'backward' },
      },
    })
  }

  /**
   * Re-requests the single page currently at `index` in the cached `pages` array and replaces
   * only that page, leaving every other loaded page (and their order) untouched.
   *
   * The `pageParam` used for the request is the one paired with `pages[index]` at call time
   * and is captured for the whole refresh. The request uses the observer's current `queryFn`
   * and its retry/retryDelay/networkMode configuration; retries only hit that one page. The
   * refresh runs independently of the query's paging/refetch slot, so `fetchNextPage` and
   * `fetchPreviousPage` keep working while it is in flight and the operations never cancel
   * each other.
   *
   * Write admission is identity-based: if the targeted page residency is still the same one
   * (index shifts due to windowing are followed by relocating the param), the fresh page is
   * written atomically with its paired `pageParam` and the call resolves with
   * `{ status: 'updated', pageParam }`. If the page was evicted and later reloaded under a new
   * residency, or a newer refresh of the same page was started, the response is dropped and
   * the call resolves with `{ status: 'discarded', pageParam }` without writing.
   *
   * With no cached list, or when `index` is not an integer inside the current pages range, the
   * returned promise rejects with a `RangeError` and `queryFn` is never called. When the
   * request (including retries) ultimately fails, the promise rejects with the original error
   * and the existing list and paging state are preserved; cancellation (via
   * `cancelQueries`, `removeQueries`, `clear`, or query destruction) rejects with the
   * cancellation error and late responses cannot write.
   *
   * This entry point is intended for APIs whose page cursors permanently identify a page range
   * and whose refresh never changes adjacent page boundaries; it deliberately does not refetch
   * neighboring pages.
   * @param index - The index into the cached pages array at the time of the call.
   * @returns A promise settling with the refresh outcome, or rejecting with `RangeError` / the
   * final fetch or cancellation error.
   * @example
   * ```ts
   * const result = observer.getCurrentResult()
   * const outcome = await observer.refreshPage(1)
   * if (outcome.status === 'updated') {
   *   // the page at (possibly shifted) index of outcome.pageParam was replaced
   * }
   * ```
   */
  async refreshPage(
    index: number,
  ): Promise<RefreshPageResult<TPageParam>> {
    const query = this.getCurrentQuery()

    assertRefreshPageIndex(
      query.state.data as
        | InfiniteData<TQueryFnData, TPageParam>
        | undefined,
      index,
    )

    const refreshPromise = query.startPageRefresh(
      index,
      this.options as PageRefreshOptions<
        TQueryFnData,
        TError,
        TQueryKey,
        TPageParam
      >,
    )

    // Reflect the new shared registry state on this observer immediately (subscribed
    // observers are also notified by the registry itself; this is a no-op for them after
    // the shallow-equality check, but keeps a non-subscribed initiator's result current).
    this.updateResult()

    try {
      return (await refreshPromise) as RefreshPageResult<TPageParam>
    } finally {
      // Keep this observer's derived result (and any non-subscribed caller of the bound
      // result method) in sync with the shared registry's flag transitions.
      this.updateResult()
    }
  }

  protected override createResult(
    query: Query<
      TQueryFnData,
      TError,
      InfiniteData<TQueryFnData, TPageParam>,
      TQueryKey
    >,
    options: InfiniteQueryObserverOptions<
      TQueryFnData,
      TError,
      TData,
      TQueryKey,
      TPageParam
    >,
  ): InfiniteQueryObserverResult<TData, TError> {
    const { state } = query
    const parentResult = super.createResult(query, options)

    const { isFetching, isRefetching, isError, isRefetchError } = parentResult
    const fetchDirection = state.fetchMeta?.fetchMore?.direction

    const isFetchNextPageError = isError && fetchDirection === 'forward'
    const isFetchingNextPage = isFetching && fetchDirection === 'forward'

    const isFetchPreviousPageError = isError && fetchDirection === 'backward'
    const isFetchingPreviousPage = isFetching && fetchDirection === 'backward'

    // Page refreshes run on their own retryer outside the query's main fetch slot, so their
    // activity is tracked on the shared Query registry and folded into the plain `isFetching`
    // flag here. The paging-specific flags above stay driven solely by `fetchMeta` and are
    // therefore unaffected by refreshes or by parallel operations.
    const isRefreshingPage = query.isPageRefreshing()

    const result: InfiniteQueryObserverBaseResult<TData, TError> = {
      ...parentResult,
      isFetching: isFetching || isRefreshingPage,
      fetchNextPage: this.fetchNextPage,
      fetchPreviousPage: this.fetchPreviousPage,
      refreshPage: this.refreshPage,
      isRefreshingPage,
      hasNextPage: hasNextPage(options, state.data),
      hasPreviousPage: hasPreviousPage(options, state.data),
      isFetchNextPageError,
      isFetchingNextPage,
      isFetchPreviousPageError,
      isFetchingPreviousPage,
      isRefetchError:
        isRefetchError && !isFetchNextPageError && !isFetchPreviousPageError,
      isRefetching:
        isRefetching && !isFetchingNextPage && !isFetchingPreviousPage,
    }

    return result as InfiniteQueryObserverResult<TData, TError>
  }
}

type ReplaceReturnType<
  TFunction extends (...args: Array<any>) => unknown,
  TReturn,
> = (...args: Parameters<TFunction>) => TReturn
