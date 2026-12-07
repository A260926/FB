import test from 'node:test';
import assert from 'node:assert/strict';
import { QueryClient } from '../packages/query-core/src/queryClient.ts';
import { InfiniteQueryObserver } from '../packages/query-core/src/infiniteQueryObserver.ts';

const options = (key, calls) => ({
  queryKey: [key], enabled: false, retry: false, gcTime: Infinity,
  initialPageParam: 0, maxPages: 2,
  getNextPageParam: (_last, _pages, lastParam) => lastParam + 1,
  getPreviousPageParam: (_first, _pages, firstParam) => firstParam > 0 ? firstParam - 1 : undefined,
  queryFn: async ({ pageParam }) => { calls.push(pageParam); return { cursor: pageParam, text: `row-${pageParam}` }; },
});

test('normal maxPages append and prepend keep pages paired with params', async () => {
  const client = new QueryClient(), calls = [], o = new InfiniteQueryObserver(client, options('feed', calls));
  const off = o.subscribe(() => {});
  try {
    await o.refetch(); await o.fetchNextPage(); await o.fetchNextPage();
    assert.deepEqual(client.getQueryData(['feed']).pageParams, [1,2]);
    assert.deepEqual(client.getQueryData(['feed']).pages.map(p=>p.cursor), [1,2]);
    await o.fetchPreviousPage();
    assert.deepEqual(client.getQueryData(['feed']).pageParams, [0,1]);
    assert.deepEqual(client.getQueryData(['feed']).pages.map(p=>p.cursor), [0,1]);
    assert.deepEqual(calls, [0,1,2,0]);
    console.log('NORMAL_PAGE_WINDOW append=1,2 prepend=0,1 paired=true');
  } finally { off(); client.clear(); }
});

test('normal full refetch replays all resident pages and shared observers agree', async () => {
  const client = new QueryClient(), calls = [], cfg = options('shared', calls);
  const a = new InfiniteQueryObserver(client, cfg), b = new InfiniteQueryObserver(client, cfg);
  const offA = a.subscribe(()=>{}), offB = b.subscribe(()=>{});
  try {
    await a.refetch(); await a.fetchNextPage();
    calls.length = 0;
    await b.refetch();
    assert.deepEqual(calls, [0,1]);
    assert.deepEqual(a.getCurrentResult().data, b.getCurrentResult().data);
    assert.deepEqual(a.getCurrentResult().data.pageParams, [0,1]);
    assert.equal(a.getCurrentResult().isFetching, false);
    console.log('NORMAL_FULL_REFETCH calls=0,1 observers_agree=true');
  } finally { offA(); offB(); client.clear(); }
});

test('normal query key switch keeps old cached list separate', async () => {
  const client = new QueryClient(), calls = [], o = new InfiniteQueryObserver(client, options('A', calls));
  const off = o.subscribe(()=>{});
  try {
    await o.refetch(); await o.fetchNextPage();
    o.setOptions(options('B', calls)); await o.refetch();
    assert.deepEqual(client.getQueryData(['A']).pageParams,[0,1]);
    assert.deepEqual(client.getQueryData(['B']).pageParams,[0]);
    assert.deepEqual(o.getCurrentQuery().queryKey,['B']);
    console.log('NORMAL_QUERY_SWITCH old=0,1 current=0 isolated=true');
  } finally { off(); client.clear(); }
});
