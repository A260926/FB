import test from 'node:test'
import assert from 'node:assert/strict'
import { QueryClient } from '../packages/query-core/src/queryClient.ts'
import { InfiniteQueryObserver } from '../packages/query-core/src/infiniteQueryObserver.ts'
import { CancelledError } from '../packages/query-core/src/retryer.ts'
import { onlineManager } from '../packages/query-core/src/onlineManager.ts'

const tick = (ms = 0) => new Promise((resolve) => setTimeout(resolve, ms))

function deferred() {
  let resolve
  let reject
  const promise = new Promise((res, rej) => {
    resolve = res
    reject = rej
  })
  return { promise, resolve, reject }
}

function pageObject(param, rev = 0) {
  return { cursor: param, text: `row-${param}`, rev }
}

/**
 * Deterministic infinite-feed harness. `calls` records every real queryFn pageParam,
 * `contexts` records the queryFn contexts, and while `controlled` is armed every queryFn
 * call receives a fresh manually resolved gate (collected in `gates`).
 */
function createHarness({ maxPages = 2, makePage = (param) => pageObject(param) } = {}) {
  const calls = []
  const contexts = []
  const gates = []
  let controlled = false
  let handler = null

  const queryFn = async (context) => {
    calls.push(context.pageParam)
    contexts.push(context)
    if (controlled) {
      const d = deferred()
      gates.push({ d, pageParam: context.pageParam, context })
      return d.promise
    }
    if (handler) {
      return handler(context)
    }
    return makePage(context.pageParam)
  }

  return {
    calls,
    contexts,
    gates,
    queryFn,
    maxPages,
    setControlled(value) {
      controlled = value
    },
    setHandler(fn) {
      handler = fn
    },
    lastGate() {
      return gates[gates.length - 1]
    },
  }
}

function makeOptions(key, harness, extra = {}) {
  return {
    queryKey: [key],
    enabled: false,
    retry: false,
    gcTime: Infinity,
    maxPages: harness.maxPages,
    initialPageParam: 0,
    getNextPageParam: (_last, _pages, lastParam) => lastParam + 1,
    getPreviousPageParam: (_first, _pages, firstParam) =>
      firstParam > 0 ? firstParam - 1 : undefined,
    queryFn: harness.queryFn,
    ...extra,
  }
}

function snapshot(result) {
  return {
    status: result.status,
    isFetching: result.isFetching,
    isRefreshingPage: result.isRefreshingPage,
    isFetchingNextPage: result.isFetchingNextPage,
    isFetchingPreviousPage: result.isFetchingPreviousPage,
    isError: result.isError,
    errorMessage: result.error ? result.error.message : null,
    pageParams: result.data?.pageParams,
    texts: result.data?.pages?.map((page) =>
      page !== null && typeof page === 'object' ? page.text : page,
    ),
    // Present when the observer uses `select` to map the infinite data.
    titles: Array.isArray(result.data?.titles) ? result.data.titles : undefined,
  }
}

function subscribeRecorder(observer) {
  const records = []
  const unsubscribe = observer.subscribe((result) => {
    records.push({ ...snapshot(result), key: observer.getCurrentQuery().queryKey })
  })
  return { records, unsubscribe }
}

async function loadWindow(observer) {
  await observer.refetch() // initial page 0 (refetch replays from oldPageParams[0]/initialPageParam)
  await observer.fetchNextPage() // page 1 -> window [0, 1] with maxPages=2
}

/** Arms the manual gate queue and starts a refresh; queryFn is invoked synchronously. */
function startRefresh(observer, index, harness) {
  harness.setControlled(true)
  const promise = observer.refreshPage(index)
  const gateEntry = harness.lastGate()
  harness.setControlled(false)
  return { promise, gate: gateEntry.d, gateEntry }
}

function cacheData(client, key) {
  return client.getQueryData([key])
}

function assertPaired(data, label) {
  assert.ok(data, `${label}: cache data exists`)
  assert.equal(data.pages.length, data.pageParams.length, `${label}: pages/pageParams paired`)
}

test('refreshPage validates index against the call-time pages array with RangeError and no queryFn call', async () => {
  const client = new QueryClient()
  const harness = createHarness()
  const observer = new InfiniteQueryObserver(client, makeOptions('validate', harness))
  const off = observer.subscribe(() => {})

  try {
    // No cache at all.
    await assert.rejects(() => observer.refreshPage(0), RangeError)
    assert.deepEqual(harness.calls, [])

    await loadWindow(observer)
    assert.deepEqual(harness.calls, [0, 1])

    const badIndexes = [-1, 2, 3, 1.5, -0.5, Number.NaN, Number.POSITIVE_INFINITY, '1', 1n, null, undefined, true, {}]
    for (const index of badIndexes) {
      const before = harness.calls.length
      await assert.rejects(
        () => observer.refreshPage(index),
        (error) => error instanceof RangeError,
        `index ${String(index)} must reject with RangeError`,
      )
      assert.equal(harness.calls.length, before, `invalid index ${String(index)} must not call queryFn`)
    }

    // The result object exposes the bound method and the flag starts false.
    const result = observer.getCurrentResult()
    assert.equal(typeof result.refreshPage, 'function')
    assert.equal(result.refreshPage, observer.refreshPage)
    assert.equal(result.isRefreshingPage, false)
    assert.equal(result.isFetching, false)

    // A valid call uses the captured pageParam and reports updated.
    const outcome = await observer.refreshPage(1)
    assert.deepEqual(outcome, { status: 'updated', pageParam: 1 })
    assert.equal(harness.calls.at(-1), 1)
    assert.deepEqual(cacheData(client, 'validate').pageParams, [0, 1])
    console.log('REFRESH_VALIDATION range_errors=14 queryFn_untouched=true updated=pageParam1')
  } finally {
    off()
    client.clear()
  }
})

test('headline interleaving: refresh index 1 survives append shift, writes at new index 0, keeps page 2; two observers agree', async () => {
  const key = 'headline'
  const client = new QueryClient()
  const harness = createHarness()
  const cfgA = makeOptions(key, harness)
  const cfgB = makeOptions(key, harness)
  const a = new InfiniteQueryObserver(client, cfgA)
  const b = new InfiniteQueryObserver(client, cfgB)
  const recA = subscribeRecorder(a)
  const recB = subscribeRecorder(b)

  const pairEvents = []
  const offCache = client.getQueryCache().subscribe((event) => {
    if (event.type === 'updated' && event.query.queryKey[0] === key && event.query.state.data) {
      const d = event.query.state.data
      pairEvents.push({ pages: d.pages.length, params: d.pageParams.length })
    }
  })

  try {
    await loadWindow(a)
    assert.deepEqual(cacheData(client, key).pageParams, [0, 1])
    assert.deepEqual(cacheData(client, key).pages.map((p) => p.text), ['row-0', 'row-1'])
    assert.deepEqual(harness.calls, [0, 1])

    // Start refreshing the page at index 1 (captured pageParam = 1), keep its response gated.
    const refresh = startRefresh(a, 1, harness)
    assert.deepEqual(harness.calls, [0, 1, 1], 'refresh requests the captured pageParam 1')

    // Flag/loading state is immediately visible on BOTH same-key observers.
    assert.equal(a.getCurrentResult().isRefreshingPage, true)
    assert.equal(b.getCurrentResult().isRefreshingPage, true)
    assert.equal(a.getCurrentResult().isFetching, true)
    assert.equal(b.getCurrentResult().isFetching, true)
    assert.equal(a.getCurrentResult().isFetchingNextPage, false)
    assert.equal(b.getCurrentResult().isFetchingPreviousPage, false)
    assert.equal(a.getCurrentResult().isRefetching, false)

    // While the refresh waits, append page 2. With maxPages=2 the window shifts to [1, 2].
    const nextPagePromise = a.fetchNextPage()
    // The paging fetch dispatched synchronously: its专属 flag is on while refresh also runs.
    assert.equal(a.getCurrentResult().isFetchingNextPage, true)
    assert.equal(a.getCurrentResult().isRefreshingPage, true)
    assert.equal(a.getCurrentResult().isFetching, true)
    assert.ok(recA.records.some((r) => r.isFetchingNextPage && r.isRefreshingPage),
      'recorder saw parallel paging+refresh flags')

    await nextPagePromise
    const windowAfterAppend = cacheData(client, key)
    assertPaired(windowAfterAppend, 'after append')
    assert.deepEqual(windowAfterAppend.pageParams, [1, 2])
    assert.deepEqual(windowAfterAppend.pages.map((p) => p.text), ['row-1', 'row-2'],
      'old page 1 still shows pre-refresh content at its new index 0')

    // Paging ended; the refresh is still in flight, so plain isFetching stays true and the
    // next-page专属 flag is false again.
    for (const observer of [a, b]) {
      const r = observer.getCurrentResult()
      assert.equal(r.isFetchingNextPage, false)
      assert.equal(r.isFetching, true)
      assert.equal(r.isRefreshingPage, true)
      assert.deepEqual(r.data, windowAfterAppend, 'both observers see the shifted window')
    }
    assert.deepEqual(b.getCurrentResult().data, a.getCurrentResult().data)

    // Resolve the old refresh response now; it must replace the CURRENT index 0 (pageParam 1)
    // and leave page 2 (now index 1) untouched.
    refresh.gate.resolve(pageObject(1, 1))
    const outcome = await refresh.promise
    assert.deepEqual(outcome, { status: 'updated', pageParam: 1 })

    const finalData = cacheData(client, key)
    assertPaired(finalData, 'after refresh write')
    assert.deepEqual(finalData.pageParams, [1, 2])
    assert.deepEqual(finalData.pages.map((p) => [p.cursor, p.text, p.rev]), [
      [1, 'row-1', 1],
      [2, 'row-2', 0],
    ])

    for (const observer of [a, b]) {
      const r = observer.getCurrentResult()
      assert.equal(r.isRefreshingPage, false)
      assert.equal(r.isFetching, false)
      assert.equal(r.isFetchingNextPage, false)
      assert.equal(r.isFetchingPreviousPage, false)
      assert.deepEqual(r.data, finalData, 'both observers agree on final cached list')
      const lastRecord = observer === a ? recA.records.at(-1) : recB.records.at(-1)
      assert.equal(lastRecord.isRefreshingPage, false)
      assert.deepEqual(lastRecord.texts, ['row-1', 'row-2'])
    }
    assert.ok(recA.records.length > 0 && recB.records.length > 0)
    assert.ok(recA.records.some((r) => r.isRefreshingPage && r.isFetching))
    assert.ok(recB.records.some((r) => r.isRefreshingPage && r.isFetching))

    // Every cache update during the interleaving kept pages/pageParams equal-length.
    assert.ok(pairEvents.length > 0)
    for (const event of pairEvents) {
      assert.equal(event.pages, event.params, 'pages and pageParams never half-updated')
    }

    // The refresh context carried the standard infinite-query context shape.
    const refreshContext = refresh.gateEntry.context
    assert.equal(refreshContext.pageParam, 1)
    assert.equal(refreshContext.queryKey[0], key)
    assert.ok(refreshContext.client, 'context.client present')
    assert.ok(refreshContext.signal instanceof AbortSignal, 'context.signal is an AbortSignal')

    console.log('REFRESH_SHIFT_RELOCATE window=[0,1]->[1,2] refresh1 writes index0 keeps page2; observers=2 agree=true')
  } finally {
    offCache()
    recA.unsubscribe()
    recB.unsubscribe()
    client.clear()
  }
})

test('discarded: page evicted then reloaded under a new residency rejects the old response', async () => {
  const key = 'discard'
  const client = new QueryClient()
  const harness = createHarness()
  const observer = new InfiniteQueryObserver(client, makeOptions(key, harness))
  const rec = subscribeRecorder(observer)
  const pairLengths = []
  const offCache = client.getQueryCache().subscribe((event) => {
    if (event.type === 'updated' && event.query.queryKey[0] === key && event.query.state.data) {
      pairLengths.push([event.query.state.data.pages.length, event.query.state.data.pageParams.length])
    }
  })

  try {
    await loadWindow(observer) // [0,1]

    const refresh = startRefresh(observer, 1, harness)
    assert.deepEqual(harness.calls, [0, 1, 1])

    await observer.fetchNextPage() // append 2 -> [1,2]
    assert.deepEqual(cacheData(client, key).pageParams, [1, 2])

    await observer.fetchNextPage() // append 3 -> [2,3], page 1 evicted
    assert.deepEqual(cacheData(client, key).pageParams, [2, 3])

    // Same pageParam 1 is loaded again via backward paging (new residency).
    await observer.fetchPreviousPage() // prepend 1, maxPages=2 -> [1,2]
    const reentered = cacheData(client, key)
    assertPaired(reentered, 're-entry')
    assert.deepEqual(reentered.pageParams, [1, 2])
    assert.deepEqual(reentered.pages.map((p) => p.text), ['row-1', 'row-2'])
    assert.deepEqual(harness.calls, [0, 1, 1, 2, 3, 1], 'real pageParams of every call')

    // The old refresh response finally arrives with stale content.
    refresh.gate.resolve(pageObject(1, 9))
    const outcome = await refresh.promise
    assert.deepEqual(outcome, { status: 'discarded', pageParam: 1 })

    const after = cacheData(client, key)
    assertPaired(after, 'after discarded response')
    assert.deepEqual(after.pageParams, [1, 2])
    assert.deepEqual(after.pages.map((p) => [p.cursor, p.text, p.rev]), [
      [1, 'row-1', 0], // the reloaded page, NOT the stale rev-9 payload
      [2, 'row-2', 0],
    ])
    assert.equal(observer.getCurrentResult().isRefreshingPage, false)
    assert.equal(observer.getCurrentResult().isFetching, false)
    assert.deepEqual(rec.records.at(-1).pageParams, [1, 2])
    assert.deepEqual(rec.records.at(-1).texts, ['row-1', 'row-2'])

    for (const [pages, params] of pairLengths) {
      assert.equal(pages, params)
    }
    console.log('REFRESH_DISCARDED evict[1] then reentry[1,2]; old response dropped no write=true')
  } finally {
    offCache()
    rec.unsubscribe()
    client.clear()
  }
})

test('same resident page: only the latest refresh may write; later failure does not let the earlier response backfill', async () => {
  const key = 'same-page-race'
  const client = new QueryClient()
  const harness = createHarness()
  const observer = new InfiniteQueryObserver(client, makeOptions(key, harness))
  const off = observer.subscribe(() => {})

  try {
    await loadWindow(observer) // [0,1]

    // Two refreshes of the same resident page, A first then B.
    harness.setControlled(true)
    const pA = observer.refreshPage(1)
    const gateA = harness.lastGate().d
    const pB = observer.refreshPage(1)
    const gateB = harness.lastGate().d
    harness.setControlled(false)

    assert.deepEqual(harness.calls, [0, 1, 1, 1])
    assert.equal(observer.getCurrentResult().isRefreshingPage, true)

    // The later refresh B fails first (after no retries).
    gateB.reject(new Error('later-boom'))
    await assert.rejects(pB, /later-boom/)
    assert.equal(observer.getCurrentResult().isRefreshingPage, true, 'A still pending')

    // The earlier A response then succeeds but must not write.
    gateA.resolve(pageObject(1, 7))
    const outcomeA = await pA
    assert.deepEqual(outcomeA, { status: 'discarded', pageParam: 1 })

    const data = cacheData(client, key)
    assert.deepEqual(data.pageParams, [0, 1])
    assert.deepEqual(data.pages.map((p) => [p.text, p.rev]), [['row-0', 0], ['row-1', 0]],
      'neither B failure nor A late success wrote the page')
    assert.equal(observer.getCurrentResult().isRefreshingPage, false)
    assert.equal(observer.getCurrentResult().isFetching, false)

    // Ordering variant: A resolves first but is already superseded; B (latest) writes later.
    const harness2 = createHarness()
    const client2 = new QueryClient()
    const o2 = new InfiniteQueryObserver(client2, makeOptions(key + '-2', harness2))
    const off2 = o2.subscribe(() => {})
    try {
      await loadWindow(o2)
      harness2.setControlled(true)
      const qA = o2.refreshPage(1)
      const gA = harness2.lastGate().d
      const qB = o2.refreshPage(1)
      const gB = harness2.lastGate().d
      harness2.setControlled(false)

      gA.resolve(pageObject(1, 11))
      const outcomeA2 = await qA
      assert.deepEqual(outcomeA2, { status: 'discarded', pageParam: 1 })
      assert.deepEqual(cacheData(client2, key + '-2').pages.map((p) => p.rev), [0, 0],
        'earlier response arriving first still cannot write')

      gB.resolve(pageObject(1, 12))
      const outcomeB = await qB
      assert.deepEqual(outcomeB, { status: 'updated', pageParam: 1 })
      const final2 = cacheData(client2, key + '-2')
      assert.deepEqual(final2.pages.map((p) => [p.text, p.rev]), [['row-0', 0], ['row-1', 12]])
      assert.equal(o2.getCurrentResult().isRefreshingPage, false)
      console.log('REFRESH_SAME_PAGE last-writer-wins; late/earlier responses discarded; failure no backfill=true')
    } finally {
      off2()
      client2.clear()
    }
  } finally {
    off()
    client.clear()
  }
})

test('refreshes of different pages never overwrite each other and write aligned slots', async () => {
  const key = 'different-pages'
  const client = new QueryClient()
  const harness = createHarness()
  const observer = new InfiniteQueryObserver(client, makeOptions(key, harness))
  const off = observer.subscribe(() => {})

  try {
    await loadWindow(observer) // [0,1]

    harness.setControlled(true)
    const p0 = observer.refreshPage(0)
    const gate0 = harness.lastGate().d
    const p1 = observer.refreshPage(1)
    const gate1 = harness.lastGate().d
    harness.setControlled(false)

    assert.deepEqual(harness.calls.slice(-2), [0, 1])

    // Resolve page 1 first, then page 0 (reverse order).
    gate1.resolve(pageObject(1, 21))
    assert.deepEqual(await p1, { status: 'updated', pageParam: 1 })
    let data = cacheData(client, key)
    assert.deepEqual(data.pages.map((p) => [p.cursor, p.rev]), [[0, 0], [1, 21]])

    gate0.resolve(pageObject(0, 20))
    assert.deepEqual(await p0, { status: 'updated', pageParam: 0 })
    data = cacheData(client, key)
    assertPaired(data, 'different pages')
    assert.deepEqual(data.pageParams, [0, 1])
    assert.deepEqual(data.pages.map((p) => [p.cursor, p.rev]), [[0, 20], [1, 21]])
    assert.equal(observer.getCurrentResult().isRefreshingPage, false)
    console.log('REFRESH_DIFFERENT_PAGES independent writes aligned slots reverse-resolution=true')
  } finally {
    off()
    client.clear()
  }
})

test('refresh inherits retry/retryDelay and retries only the target page; final failure rejects original error and keeps paging', async () => {
  const key = 'retry'
  const client = new QueryClient()
  const calls = []
  let refreshAttempts = 0
  let failing = false
  const queryFn = async ({ pageParam }) => {
    calls.push(pageParam)
    if (failing && pageParam === 1) {
      refreshAttempts++
      if (refreshAttempts <= 1) {
        throw new Error('transient-refresh-failure')
      }
      return pageObject(1, 31)
    }
    return pageObject(pageParam)
  }
  const observer = new InfiniteQueryObserver(
    client,
    makeOptions(key, { queryFn, maxPages: 2 }, { retry: 2, retryDelay: () => 0 }),
  )
  const off = observer.subscribe(() => {})

  try {
    await loadWindow(observer)
    assert.deepEqual(calls, [0, 1])

    // Retry success path: the refresh for param 1 fails once then succeeds; retries hit only
    // param 1 and never touch other pages.
    failing = true
    const outcome = await observer.refreshPage(1)
    failing = false
    assert.deepEqual(outcome, { status: 'updated', pageParam: 1 })
    assert.equal(refreshAttempts, 2, 'refresh retried once')
    assert.deepEqual(calls, [0, 1, 1, 1], 'all refresh attempts requested only pageParam 1')
    assert.deepEqual(cacheData(client, key).pages.map((p) => p.rev), [0, 31])

    // Final failure path with retry:1 (two attempts total) rejects the original error and
    // leaves the list and observer paging state intact.
    const client2 = new QueryClient()
    const failCalls = []
    let failRefresh = false
    const failQueryFn = async ({ pageParam }) => {
      failCalls.push(pageParam)
      if (failRefresh && pageParam === 1) throw new Error('permanent-refresh-boom')
      return pageObject(pageParam)
    }
    const o2 = new InfiniteQueryObserver(
      client2,
      makeOptions('retry-fail', { queryFn: failQueryFn, maxPages: 2 }, { retry: 1, retryDelay: () => 0 }),
    )
    const off2 = o2.subscribe(() => {})
    try {
      await loadWindow(o2)
      assert.deepEqual(failCalls, [0, 1])

      failRefresh = true
      const error = await o2.refreshPage(1).catch((e) => e)
      failRefresh = false
      assert.ok(error instanceof Error)
      assert.equal(error.message, 'permanent-refresh-boom')
      assert.deepEqual(failCalls, [0, 1, 1, 1], 'retry only re-requested the target page')

      const result = o2.getCurrentResult()
      assert.equal(result.isRefreshingPage, false)
      assert.equal(result.isFetching, false)
      assert.equal(result.isError, false, 'refresh failure does not flip query error state')
      assert.equal(result.error, null)
      assert.deepEqual(cacheData(client2, 'retry-fail').pageParams, [0, 1], 'list preserved')
      assert.deepEqual(cacheData(client2, 'retry-fail').pages.map((p) => p.text), ['row-0', 'row-1'])

      // Normal paging still works after the failed refresh.
      await o2.fetchNextPage()
      assert.deepEqual(cacheData(client2, 'retry-fail').pageParams, [1, 2])
      assert.equal(o2.getCurrentResult().isFetchingNextPage, false)
      assert.equal(o2.getCurrentResult().isFetching, false)
      console.log('REFRESH_RETRY target-only retries; success writes; permanent failure rejects original and paging survives=true')
    } finally {
      off2()
      client2.clear()
    }
  } finally {
    off()
    client.clear()
  }
})

test('cancelQueries terminates a pending refresh and its retry wait; late response cannot write', async () => {
  const key = 'cancel-queries'
  const client = new QueryClient()
  const harness = createHarness()
  const observer = new InfiniteQueryObserver(client, makeOptions(key, harness))
  const off = observer.subscribe(() => {})

  try {
    await loadWindow(observer)

    // Pending manual response cancellation.
    const refresh = startRefresh(observer, 1, harness)
    const cancelDone = client.cancelQueries({ queryKey: [key], exact: true })
    await assert.rejects(refresh.promise, (error) => error instanceof CancelledError)
    await cancelDone
    assert.equal(observer.getCurrentResult().isRefreshingPage, false)

    refresh.gate.resolve(pageObject(1, 77))
    await tick(20)
    assert.deepEqual(cacheData(client, key).pages.map((p) => [p.text, p.rev]), [['row-0', 0], ['row-1', 0]],
      'late resolution after cancel never writes')

    // Cancellation during a retry delay must stop further attempts.
    const retryCalls = []
    let armRetryFailure = false
    const retryQueryFn = async ({ pageParam }) => {
      retryCalls.push(pageParam)
      if (armRetryFailure && pageParam === 1) throw new Error('will-retry-then-cancel')
      return pageObject(pageParam)
    }
    const client2 = new QueryClient()
    const o2 = new InfiniteQueryObserver(
      client2,
      makeOptions('cancel-retry', { queryFn: retryQueryFn, maxPages: 2 }, { retry: 3, retryDelay: 100 }),
    )
    const off2 = o2.subscribe(() => {})
    try {
      await loadWindow(o2)
      retryCalls.length = 0
      armRetryFailure = true
      const pending = o2.refreshPage(1)
      await tick(10) // let the first failure and the 100ms retry wait be scheduled
      await client2.cancelQueries({ queryKey: ['cancel-retry'], exact: true })
      await assert.rejects(pending, (error) => error instanceof CancelledError)
      armRetryFailure = false
      await tick(160) // past the retry delay
      assert.deepEqual(retryCalls, [1], 'no retry attempt may start after cancellation')
      assert.equal(o2.getCurrentResult().isRefreshingPage, false)
      console.log('REFRESH_CANCEL_QUERIES pending+retry-wait terminated; CancelledError; late write blocked=true')
    } finally {
      off2()
      client2.clear()
    }
  } finally {
    off()
    client.clear()
  }
})

test('remove and clear destroy the owning Query; old refresh cannot write and same-key rebuild is isolated', async () => {
  const key = 'remove-rebuild'
  const client = new QueryClient()
  const harness = createHarness()
  const observer = new InfiniteQueryObserver(client, makeOptions(key, harness))
  const off = observer.subscribe(() => {})

  try {
    await loadWindow(observer)
    const oldQuery = observer.getCurrentQuery()
    const refresh = startRefresh(observer, 1, harness)

    client.removeQueries({ queryKey: [key], exact: true })
    await assert.rejects(refresh.promise, (error) => error instanceof CancelledError)
    assert.equal(client.getQueryData([key]), undefined)

    // The old response arrives after removal; it can only touch the dead Query instance.
    refresh.gate.resolve(pageObject(1, 88))
    await tick(20)
    assert.deepEqual(oldQuery.state.data.pageParams, [0, 1], 'removed Query keeps its old list')
    assert.deepEqual(oldQuery.state.data.pages.map((p) => p.rev), [0, 0], 'old refresh never wrote to old Query')

    // Rebuild the same key with a fresh harness/query; the old refresh must not reach it.
    const harness2 = createHarness()
    const rebuilt = new InfiniteQueryObserver(client, makeOptions(key, harness2))
    const offRebuilt = rebuilt.subscribe(() => {})
    try {
      await rebuilt.refetch()
      assert.deepEqual(cacheData(client, key).pageParams, [0])
      await tick(10)
      const rebuiltData = cacheData(client, key)
      assert.deepEqual(rebuiltData.pages.map((p) => p.text), ['row-0'])
      assert.ok(!rebuiltData.pages.some((p) => p.rev === 88), 'old refresh payload never reaches rebuilt Query')
      assert.equal(rebuilt.getCurrentResult().isRefreshingPage, false)
    } finally {
      offRebuilt()
    }

    // clear() also terminates an active refresh.
    const harness3 = createHarness()
    const o3 = new InfiniteQueryObserver(client, makeOptions('clear-me', harness3))
    const off3 = o3.subscribe(() => {})
    try {
      await loadWindow(o3)
      const r3 = startRefresh(o3, 0, harness3)
      client.clear()
      await assert.rejects(r3.promise, (error) => error instanceof CancelledError)
      r3.gate.resolve(pageObject(0, 99))
      await tick(10)
      assert.equal(client.getQueryData(['clear-me']), undefined)
      console.log('REFRESH_REMOVE_CLEAR destroyed Query cancels refresh; rebuild isolated; late write blocked=true')
    } finally {
      off3()
    }
  } finally {
    off()
    client.clear()
  }
})

test('observer switching keys leaves the old refresh bound to the original Query and its cache', async () => {
  const client = new QueryClient()
  const harnessA = createHarness()
  const harnessB = createHarness()
  const observer = new InfiniteQueryObserver(client, makeOptions('A', harnessA))
  const rec = subscribeRecorder(observer)

  try {
    await loadWindow(observer) // A: [0,1]
    const refreshA = startRefresh(observer, 1, harnessA)
    assert.equal(observer.getCurrentResult().isRefreshingPage, true)

    // Switch the same observer to key B.
    observer.setOptions(makeOptions('B', harnessB))
    assert.deepEqual(observer.getCurrentQuery().queryKey, ['B'])
    assert.equal(observer.getCurrentResult().data, undefined)
    assert.equal(observer.getCurrentResult().isRefreshingPage, false, 'new key has no refresh')
    assert.equal(observer.getCurrentResult().isFetching, false)

    await observer.refetch() // B loads [0]
    assert.deepEqual(cacheData(client, 'B').pageParams, [0])
    assert.deepEqual(harnessB.calls, [0])

    // The old A refresh resolves and writes ONLY into A's Query/cache.
    refreshA.gate.resolve(pageObject(1, 55))
    const outcome = await refreshA.promise
    assert.deepEqual(outcome, { status: 'updated', pageParam: 1 })

    const dataA = cacheData(client, 'A')
    assertPaired(dataA, 'A after switch')
    assert.deepEqual(dataA.pageParams, [0, 1])
    assert.deepEqual(dataA.pages.map((p) => [p.text, p.rev]), [['row-0', 0], ['row-1', 55]])

    const dataB = cacheData(client, 'B')
    assert.deepEqual(dataB.pageParams, [0])
    assert.deepEqual(dataB.pages.map((p) => p.text), ['row-0'])

    // The observer now renders B and never showed A's refresh flag after the switch.
    assert.deepEqual(observer.getCurrentQuery().queryKey, ['B'])
    assert.deepEqual(observer.getCurrentResult().data, dataB)
    assert.equal(observer.getCurrentResult().isRefreshingPage, false)
    const postSwitchRecords = rec.records.filter((r) => r.key[0] === 'B')
    assert.ok(postSwitchRecords.length > 0)
    assert.ok(postSwitchRecords.every((r) => !r.isRefreshingPage))

    // A's query instance still owns the settled refresh result.
    const queryA = client.getQueryCache().find({ queryKey: ['A'], exact: true })
    assert.ok(queryA)
    assert.deepEqual(queryA.state.data.pages[1].rev, 55)
    console.log('REFRESH_KEY_SWITCH old refresh stays on Query A; observer shows B; caches isolated=true')
  } finally {
    rec.unsubscribe()
    client.clear()
  }
})

test('refresh runs through observer select and supports primitive page values', async () => {
  // select behavior is preserved: the selected result updates after a page refresh.
  const client = new QueryClient()
  const harness = createHarness()
  const observer = new InfiniteQueryObserver(
    client,
    makeOptions('select', harness, {
      select: (data) => ({ titles: data.pages.map((page) => page.text), params: data.pageParams }),
    }),
  )
  const rec = subscribeRecorder(observer)
  const off = observer.subscribe(() => {})

  try {
    await loadWindow(observer)
    assert.deepEqual(observer.getCurrentResult().data, { titles: ['row-0', 'row-1'], params: [0, 1] })

    const refresh = startRefresh(observer, 1, harness)
    refresh.gate.resolve(pageObject(1, 61))
    const outcome = await refresh.promise
    assert.deepEqual(outcome, { status: 'updated', pageParam: 1 })

    assert.deepEqual(observer.getCurrentResult().data, {
      titles: ['row-0', 'row-1'],
      // structural sharing keeps the equal text? rev changed but text is identical; our payload
      // keeps text `row-1`; select maps text so titles are unchanged by rev-only payload.
      params: [0, 1],
    })
    // Use a text-changing payload to prove select re-ran on the new page.
    const refresh2 = startRefresh(observer, 1, harness)
    refresh2.gate.resolve({ cursor: 1, text: 'row-1-selected', rev: 62 })
    await refresh2.promise
    assert.deepEqual(observer.getCurrentResult().data, {
      titles: ['row-0', 'row-1-selected'],
      params: [0, 1],
    })
    assert.deepEqual(rec.records.at(-1).titles, ['row-0', 'row-1-selected'])
    console.log('REFRESH_SELECT select recomputes from refreshed page=true')
  } finally {
    rec.unsubscribe()
    off()
    client.clear()
  }

  // Primitive (string) pages work without object assumptions.
  const client2 = new QueryClient()
  const primitiveHarness = createHarness({ makePage: (param) => `item-${param}` })
  const o2 = new InfiniteQueryObserver(
    client2,
    makeOptions('primitive', primitiveHarness),
  )
  const off2 = o2.subscribe(() => {})
  try {
    await loadWindow(o2)
    assert.deepEqual(cacheData(client2, 'primitive').pages, ['item-0', 'item-1'])
    assert.deepEqual(primitiveHarness.calls, [0, 1])

    const refresh = startRefresh(o2, 1, primitiveHarness)
    assert.deepEqual(primitiveHarness.calls.at(-1), 1)
    refresh.gate.resolve('item-1-fresh')
    const outcome = await refresh.promise
    assert.deepEqual(outcome, { status: 'updated', pageParam: 1 })
    assert.deepEqual(cacheData(client2, 'primitive'), {
      pages: ['item-0', 'item-1-fresh'],
      pageParams: [0, 1],
    })
    assert.equal(o2.getCurrentResult().isRefreshingPage, false)
    console.log('REFRESH_PRIMITIVE pages as strings paired and replaceable=true')
  } finally {
    off2()
    client2.clear()
  }
})

test('destructured result.refreshPage stays bound to the observer and works standalone', async () => {
  const client = new QueryClient()
  const harness = createHarness()
  const observer = new InfiniteQueryObserver(client, makeOptions('destructure', harness))
  const off = observer.subscribe(() => {})

  try {
    await loadWindow(observer)
    const result = observer.getCurrentResult()
    const { refreshPage, isRefreshingPage } = result
    assert.equal(typeof refreshPage, 'function')
    assert.equal(isRefreshingPage, false)
    assert.equal(refreshPage, result.refreshPage)
    assert.equal(refreshPage, observer.refreshPage)

    // Arm the manual gate and invoke the DESTRUCTURED method (no observer receiver).
    harness.setControlled(true)
    const promise = refreshPage(1)
    const gate = harness.lastGate().d
    harness.setControlled(false)

    assert.deepEqual(harness.calls.at(-1), 1)
    assert.equal(observer.getCurrentResult().isRefreshingPage, true)
    assert.equal(observer.getCurrentResult().isFetching, true)

    gate.resolve(pageObject(1, 7))
    const outcome = await promise
    assert.deepEqual(outcome, { status: 'updated', pageParam: 1 })
    assert.deepEqual(cacheData(client, 'destructure').pages.map((p) => p.rev), [0, 7])
    assert.equal(observer.getCurrentResult().isRefreshingPage, false)
    assert.equal(observer.getCurrentResult().isFetching, false)
    console.log('REFRESH_DESTRUCTURE bound result method works standalone=true')
  } finally {
    off()
    client.clear()
  }
})

test('a refresh started by the second same-key observer is shared; an unsubscribed observer reads the flag', async () => {
  const key = 'shared-init'
  const client = new QueryClient()
  const harness = createHarness()
  const a = new InfiniteQueryObserver(client, makeOptions(key, harness))
  const b = new InfiniteQueryObserver(client, makeOptions(key, harness))
  const offA = a.subscribe(() => {})
  // b is created but never subscribed: its getCurrentResult still derives from the shared Query.

  try {
    await a.refetch()
    await a.fetchNextPage() // [0,1]

    // Start the refresh from observer b (unsubscribed).
    harness.setControlled(true)
    const promiseB = b.refreshPage(1)
    const gate = harness.lastGate().d
    harness.setControlled(false)

    assert.equal(b.getCurrentQuery(), a.getCurrentQuery())
    assert.equal(b.getCurrentResult().isRefreshingPage, true, 'unsubscribed initiator sees flag immediately')
    assert.equal(a.getCurrentResult().isRefreshingPage, true, 'subscribed peer sees the shared refresh')
    assert.equal(b.getCurrentResult().isFetching, true)
    assert.equal(a.getCurrentResult().isFetching, true)

    gate.resolve(pageObject(1, 41))
    assert.deepEqual(await promiseB, { status: 'updated', pageParam: 1 })

    assert.equal(b.getCurrentResult().isRefreshingPage, false)
    assert.equal(a.getCurrentResult().isRefreshingPage, false)
    assert.deepEqual(a.getCurrentResult().data, b.getCurrentResult().data)
    assert.deepEqual(cacheData(client, key).pages.map((p) => p.rev), [0, 41])
    console.log('REFRESH_SHARED_INIT either observer initiates; shared registry flags consistent=true')
  } finally {
    offA()
    client.clear()
  }
})

test('refresh builds the standard queryFn context and passes through meta', async () => {
  const client = new QueryClient()
  const harness = createHarness()
  const observer = new InfiniteQueryObserver(
    client,
    makeOptions('network-context', harness, {
      meta: { source: 'page-refresh', page: 1 },
    }),
  )
  const off = observer.subscribe(() => {})

  try {
    await loadWindow(observer)
    assert.deepEqual(harness.calls, [0, 1])

    const refresh = startRefresh(observer, 1, harness)
    assert.deepEqual(harness.calls.at(-1), 1)

    const ctx = refresh.gateEntry.context
    assert.equal(ctx.pageParam, 1)
    assert.deepEqual(ctx.queryKey, ['network-context'])
    assert.deepEqual(ctx.meta, { source: 'page-refresh', page: 1 })
    assert.ok(ctx.client, 'context.client is the QueryClient')
    assert.ok(ctx.signal instanceof AbortSignal, 'context.signal is an AbortSignal')

    refresh.gate.resolve(pageObject(1, 51))
    assert.deepEqual(await refresh.promise, { status: 'updated', pageParam: 1 })
    assert.deepEqual(cacheData(client, 'network-context').pages.map((p) => p.rev), [0, 51])
    console.log('REFRESH_CONTEXT meta/client/queryKey/pageParam/signal shape inherited=true')
  } finally {
    off()
    client.clear()
  }
})

test('refresh honors networkMode: always runs offline; default online waits and resumes on reconnect', async () => {
  // Part 1: networkMode 'always' starts the refresh even when the global manager is offline.
  onlineManager.setOnline(false)
  const client = new QueryClient()
  const harnessAlways = createHarness()
  const alwaysObserver = new InfiniteQueryObserver(
    client,
    makeOptions('network-always', harnessAlways, { networkMode: 'always' }),
  )
  const offAlways = alwaysObserver.subscribe(() => {})

  try {
    await loadWindow(alwaysObserver) // main fetches also run under networkMode 'always'
    const refresh = startRefresh(alwaysObserver, 1, harnessAlways)
    assert.deepEqual(harnessAlways.calls.at(-1), 1, 'networkMode always starts while offline')
    refresh.gate.resolve(pageObject(1, 51))
    assert.deepEqual(await refresh.promise, { status: 'updated', pageParam: 1 })
  } finally {
    offAlways()
    client.clear()
  }

  // Restore connectivity before loading the default-online window in a fresh client.
  onlineManager.setOnline(true)

  // Part 2: default networkMode 'online' gates the refresh start until connectivity resumes.
  const client2 = new QueryClient()
  const harness2 = createHarness()
  const observer2 = new InfiniteQueryObserver(client2, makeOptions('network-online', harness2))
  const off2 = observer2.subscribe(() => {})
  try {
    await loadWindow(observer2) // online: window [0,1]
    assert.deepEqual(harness2.calls, [0, 1])

    onlineManager.setOnline(false)
    harness2.setControlled(true)
    const pending = observer2.refreshPage(1)
    await tick(5) // let the retryer reach its offline start-pause
    assert.equal(harness2.gates.length, 0, 'online-mode refresh does not call queryFn while offline')
    assert.equal(observer2.getCurrentResult().isRefreshingPage, true)

    onlineManager.setOnline(true)
    observer2.getCurrentQuery().onOnline() // mirror QueryClient mount -> cache.onOnline()
    await tick(5) // resume the paused start and invoke the queryFn
    assert.equal(harness2.gates.length, 1, 'refresh starts after the online continuation')
    const gate = harness2.lastGate().d
    harness2.setControlled(false)

    gate.resolve(pageObject(1, 52))
    assert.deepEqual(await pending, { status: 'updated', pageParam: 1 })
    assert.deepEqual(cacheData(client2, 'network-online').pages.map((p) => p.rev), [0, 52])
    assert.equal(observer2.getCurrentResult().isRefreshingPage, false)
    console.log('REFRESH_NETWORK_MODE always runs offline; online waits then resumes via onOnline=true')
  } finally {
    off2()
    client2.clear()
    onlineManager.setOnline(true)
  }
})
