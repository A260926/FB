'use strict';

const assert = require('node:assert/strict');
const { createRouter, transitionPath } = require('../.build/node_modules/router5');
const { shouldUpdateNode } = require('../.build/node_modules/router5-transition-path');
const browserPlugin = require('../.build/node_modules/router5-plugin-browser').default;

/**
 * A recordable in-memory browser adapter. States are structured-cloned on the
 * way into history, exactly like a real History API implementation would.
 */
function createBrowser(startPath) {
  let location = startPath;
  let historyState = null;
  let popstate;
  const records = [];

  return {
    records,
    getLocation: () => location,
    setLocation: path => {
      location = path;
    },
    getState: () => historyState,
    getHash: () => '',
    getBase: () => '',
    addPopstateListener(fn) {
      popstate = fn;
      return () => {
        popstate = null;
      };
    },
    replaceState(state, title, url) {
      location = url;
      historyState = structuredClone(state);
      records.push({ op: 'replace', url, state: historyState });
    },
    pushState(state, title, url) {
      location = url;
      historyState = structuredClone(state);
      records.push({ op: 'push', url, state: historyState });
    },
    // Simulate the browser restoring a historical entry.
    popstateWith(state, url) {
      location = url;
      historyState = state ? structuredClone(state) : null;
      popstate({ state: historyState });
    },
    cloneRecord(index) {
      return structuredClone(records[index].state);
    }
  };
}

const workspaceType = {
  encode: value => String(value.value),
  decode: value => ({ value: Number(value) }),
  equals: (a, b) => a.value === b.value
};

const tagsType = {
  encode: value => Array.from(value).sort(),
  decode: value => new Set(
    Array.isArray(value) ? value : value === undefined ? [] : [value]
  ),
  equals: (a, b) => {
    if (!(a instanceof Set) || !(b instanceof Set)) return false;
    if (a.size !== b.size) return false;
    for (const tag of a) {
      if (!b.has(tag)) return false;
    }
    return true;
  }
};

async function run() {
  const lifecycle = [];
  const routes = [
    {
      name: 'work',
      path: '/work/:workspace',
      paramTypes: { workspace: workspaceType },
      canActivate: () => () => {
        lifecycle.push('enter:work');
        return true;
      },
      children: [
        {
          name: 'search',
          path: '/search?tags',
          // The leaf page inherits `workspace` from `work`; `tags` is owned
          // here and applies to this node and its descendants.
          paramTypes: { tags: tagsType },
          canActivate: () => () => {
            lifecycle.push('enter:search');
            return true;
          },
          children: [
            {
              name: 'detail',
              path: '/detail',
              canActivate: () => () => {
                lifecycle.push('enter:detail');
                return true;
              }
            }
          ]
        }
      ]
    },
    // Existing string params and a leaf-level encodeParams/decodeParams
    // keep working as a control.
    {
      name: 'legacy',
      path: '/legacy/:number',
      children: [
        {
          name: 'leaf',
          path: '/leaf?q',
          encodeParams: params => ({
            number: String(params.count),
            q: String(params.query)
          }),
          decodeParams: params => ({
            count: Number(params.number),
            query: Number(params.q)
          })
        }
      ]
    },
    // Both mechanisms on one route: matching decodes the typed `flag`
    // first and hands the result to decodeParams; building calls
    // encodeParams first and then type-encodes `flag`.
    {
      name: 'combo',
      path: '/combo/:code?flag',
      paramTypes: {
        flag: {
          encode: value => Array.from(value).sort(),
          decode: value => new Set(Array.isArray(value) ? value : [value]),
          equals: tagsType.equals
        }
      },
      encodeParams: params => ({ ...params, code: String(params.amount) }),
      decodeParams: params => ({ ...params, amount: Number(params.code) })
    }
  ];

  const browser = createBrowser('/work/1/search?tags=x');
  const router = createRouter(routes);
  router.usePlugin(browserPlugin({}, browser));

  const start = () => new Promise((resolve, reject) => {
    router.start((err, state) => (err ? reject(err) : resolve(state)));
  });
  const navigate = (name, params) => new Promise((resolve, reject) => {
    router.navigate(name, params, (err, state) => (err ? reject(err) : resolve(state)));
  });

  // --- URL round trip -----------------------------------------------------
  const startState = await start();
  assert.equal(startState.name, 'work.search');
  assert.deepEqual(startState.params.workspace, { value: 1 });

  // Direct matching decodes both the parent and child typed params.
  const direct = router.matchPath('/work/7/search?tags=b&tags=a');
  assert.deepEqual(direct.params.workspace, { value: 7 });
  assert.deepEqual(Array.from(direct.params.tags).sort(), ['a', 'b']);

  // buildPath / buildUrl take business values and produce the same meaning.
  assert.equal(
    router.buildPath('work.search', {
      workspace: { value: 7 },
      tags: new Set(['b', 'a'])
    }),
    '/work/7/search?tags=a&tags=b'
  );
  assert.equal(
    router.buildUrl('work.search', {
      workspace: { value: 7 },
      tags: new Set(['b', 'a'])
    }),
    '/work/7/search?tags=a&tags=b'
  );

  // Navigating with business values reaches the same business state as the
  // directly matched path above.
  const byNavigate = await navigate('work.search', {
    workspace: { value: 7 },
    tags: new Set(['b', 'a'])
  });
  assert.deepEqual(byNavigate.params.workspace, { value: 7 });
  assert.equal(byNavigate.path, '/work/7/search?tags=a&tags=b');
  assert.deepEqual(
    new Set(byNavigate.params.tags),
    new Set(direct.params.tags)
  );

  // --- typed equality matters --------------------------------------------
  // New object identity for workspace, reordered Set for tags: same page.
  const left = router.matchPath('/work/7/search?tags=b&tags=a');
  const right = router.matchPath('/work/7/search?tags=a&tags=b');
  assert.equal(router.areStatesEqual(left, right, false), true);
  assert.equal(router.areStatesEqual(left, right, true), true);

  // The typed rules are what make them equal: with no comparison context the
  // raw object / array identities differ.
  assert.equal(router.areStatesEqual(left, right, false, {}), false);

  // isActive uses the same semantics.
  assert.equal(router.isActive('work', { workspace: { value: 7 } }), true);
  assert.equal(router.isActive('work', { workspace: { value: 8 } }), false);
  assert.equal(router.isActive('work.search', { workspace: { value: 7 }, tags: new Set(['b', 'a']) }, true, false), true);

  // Equal navigation (fresh objects) must not re-enter the page.
  const enterCountBefore = lifecycle.filter(x => x === 'enter:search').length;
  let sameErr = null;
  try {
    await navigate('work.search', {
      workspace: { value: 7 },
      tags: new Set(['a', 'b'])
    });
  } catch (err) {
    sameErr = err;
  }
  assert.equal(sameErr && sameErr.code, 'SAME_STATES');
  assert.equal(
    lifecycle.filter(x => x === 'enter:search').length,
    enterCountBefore
  );

  // --- transitionPath / shouldUpdateNode consistency ---------------------
  const sameTagsStates = [router.matchPath('/work/7/search?tags=b&tags=a'), router.matchPath('/work/7/search?tags=a&tags=b')];
  const sameTagsPath = transitionPath(sameTagsStates[1], sameTagsStates[0], router.getParamComparisonContext());
  assert.equal(sameTagsPath.intersection, 'work.search');
  assert.deepEqual(sameTagsPath.toActivate, []);
  assert.deepEqual(sameTagsPath.toDeactivate, []);

  const tagsChangedFrom = router.matchPath('/work/7/search?tags=b&tags=a');
  const tagsChangedTo = router.matchPath('/work/7/search?tags=c');
  const tagsPath = transitionPath(tagsChangedTo, tagsChangedFrom, router.getParamComparisonContext());
  assert.equal(tagsPath.intersection, 'work');
  assert.deepEqual(tagsPath.toDeactivate, ['work.search']);
  assert.deepEqual(tagsPath.toActivate, ['work.search']);

  const workspaceChangedFrom = router.matchPath('/work/7/search?tags=c');
  const workspaceChangedTo = router.matchPath('/work/8/search?tags=c');
  const workspacePath = transitionPath(workspaceChangedTo, workspaceChangedFrom, router.getParamComparisonContext());
  assert.equal(workspacePath.intersection, '');
  assert.deepEqual(workspacePath.toDeactivate, ['work.search', 'work']);
  assert.deepEqual(workspacePath.toActivate, ['work', 'work.search']);

  // The standalone helper gives the same answers when given the router's
  // comparison context.
  assert.equal(shouldUpdateNode('work.search', router.getParamComparisonContext())(tagsChangedTo, tagsChangedFrom), true);
  assert.equal(shouldUpdateNode('work.search.detail', router.getParamComparisonContext())(tagsChangedTo, tagsChangedFrom), false);
  assert.equal(shouldUpdateNode('work', router.getParamComparisonContext())(workspaceChangedTo, workspaceChangedFrom), true);
  assert.equal(shouldUpdateNode('work.search', router.getParamComparisonContext())(workspaceChangedTo, workspaceChangedFrom), true);

  // Issue a real navigation that only changes tags: the parent lifecycle is
  // untouched, the child re-enters.
  lifecycle.length = 0;
  const tagsNav = await navigate('work.search', {
    workspace: { value: 7 },
    tags: new Set(['c'])
  });
  assert.deepEqual(lifecycle, ['enter:search']);
  assert.deepEqual(Array.from(tagsNav.params.tags), ['c']);
  assert.equal(tagsNav.params.workspace.value, 7);

  // Changing workspace restarts from the parent segment.
  lifecycle.length = 0;
  const wsNav = await navigate('work.search', {
    workspace: { value: 8 },
    tags: new Set(['c'])
  });
  assert.deepEqual(lifecycle, ['enter:work', 'enter:search']);
  assert.equal(wsNav.path, '/work/8/search?tags=c');

  // --- browser history wire format ---------------------------------------
  const lastRecord = browser.records[browser.records.length - 1];
  assert.equal(lastRecord.op, 'push');
  assert.equal(typeof lastRecord.state.params.workspace, 'string');
  assert.ok(Array.isArray(lastRecord.state.params.tags));
  assert.equal(lastRecord.state.params.workspace, '8');
  assert.deepEqual(lastRecord.state.params.tags, ['c']);
  // No functions are stored in the snapshot.
  const serialized = JSON.stringify(lastRecord.state);
  assert.equal(serialized.includes('function'), false);

  // Restore the earlier typed entry through popstate after structured clone.
  const restoredSnapshot = browser.cloneRecord(browser.records.length - 2);
  assert.deepEqual(restoredSnapshot.params.tags, ['c']);
  assert.equal(restoredSnapshot.params.workspace, '7');
  lifecycle.length = 0;
  browser.popstateWith(restoredSnapshot, '/work/7/search?tags=c');
  await settled();
  const restoredState = router.getState();
  assert.deepEqual(restoredState.params.workspace, { value: 7 });
  assert.ok(restoredState.params.tags instanceof Set);
  assert.deepEqual(Array.from(restoredState.params.tags), ['c']);
  assert.deepEqual(lifecycle, ['enter:work', 'enter:search']);
  // Restored comparison semantics: a fresh-object equal navigation is a no-op.
  let sameAfterRestore = null;
  try {
    await navigate('work.search', {
      workspace: { value: 7 },
      tags: new Set(['c'])
    });
  } catch (err) {
    sameAfterRestore = err;
  }
  assert.equal(sameAfterRestore && sameAfterRestore.code, 'SAME_STATES');

  // Starting from an address with no router state runs the same matching
  // rules. Point the adapter at a path with no history state and reload.
  const freshBrowser = createBrowser('/work/9/search?tags=z&tags=y');
  const freshRouter = createRouter(routes);
  freshRouter.usePlugin(browserPlugin({}, freshBrowser));
  const freshStart = await new Promise((resolve, reject) => {
    freshRouter.start((err, state) => (err ? reject(err) : resolve(state)));
  });
  assert.deepEqual(freshStart.params.workspace, { value: 9 });
  assert.ok(freshStart.params.tags instanceof Set);
  assert.deepEqual(Array.from(freshStart.params.tags).sort(), ['y', 'z']);
  assert.equal(
    freshRouter.buildUrl('work.search', freshStart.params),
    '/work/9/search?tags=y&tags=z'
  );

  // Legacy history entries with no typed marker keep their params as-is.
  const legacyState = {
    name: 'work.search',
    params: { workspace: { value: 7 }, tags: new Set(['a']) },
    path: '/work/7/search?tags=a',
    meta: { params: { work: { workspace: 'url' }, 'work.search': { tags: 'query' } }, id: 99 }
  };
  const legacyDecoded = freshRouter.deserializeState(legacyState);
  assert.deepEqual(legacyDecoded.params.workspace, { value: 7 });
  assert.ok(legacyDecoded.params.tags instanceof Set);

  // --- legacy untyped controls -------------------------------------------
  assert.equal(router.buildPath('legacy', { number: '42' }), '/legacy/42');
  assert.equal(router.matchPath('/legacy/42').params.number, '42');
  assert.equal(
    router.buildPath('legacy.leaf', { count: 12, query: 5 }),
    '/legacy/12/leaf?q=5'
  );
  const legacyMatch = router.matchPath('/legacy/12/leaf?q=5');
  assert.deepEqual(legacyMatch.params, { count: 12, query: 5 });

  // paramTypes together with encodeParams/decodeParams: matching runs the
  // typed decode before decodeParams, building runs encodeParams before the
  // typed encode.
  const comboMatched = router.matchPath('/combo/9?flag=b&flag=a');
  assert.equal(comboMatched.params.amount, 9);
  assert.ok(comboMatched.params.flag instanceof Set);
  assert.deepEqual(Array.from(comboMatched.params.flag).sort(), ['a', 'b']);
  assert.equal(
    router.buildPath('combo', { amount: 9, flag: new Set(['b', 'a']) }),
    '/combo/9?flag=a&flag=b'
  );

  // Leaf-level param types on a route whose parent declares nothing.
  const leafRouter = createRouter([
    {
      name: 'leafOnly',
      path: '/leaf-only/:id',
      paramTypes: { id: { encode: v => String(v.n), decode: v => ({ n: Number(v) }), equals: sameId } }
    }
  ]);  assert.deepEqual(leafRouter.matchPath('/leaf-only/3').params.id, { n: 3 });
  assert.equal(leafRouter.buildPath('leafOnly', { id: { n: 3 } }), '/leaf-only/3');

  // --- registration validation ------------------------------------------
  assert.throws(
    () => createRouter([
      {
        name: 'parent',
        path: '/parent/:p',
        paramTypes: { p: workspaceType },
        children: [
          {
            name: 'child',
            path: '/child/:p',
            paramTypes: { p: workspaceType }
          }
        ]
      }
    ]),
    /already declared/
  );

  assert.throws(
    () => createRouter([
      {
        name: 'a',
        path: '/a/:a',
        paramTypes: { other: workspaceType }
      }
    ]),
    /not declared by the path/
  );

  console.log('typed_params_url_roundtrip=ok');
  console.log('typed_params_equal_nav=no_reenter');
  console.log('typed_params_tags_change=child_only');
  console.log('typed_params_workspace_change=from_parent');
  console.log('typed_params_history=wire_format_restored');
  console.log('legacy_string_params=ok leaf_codec=ok');
}

function sameId(a, b) {
  return a.n === b.n;
}

function settled() {
  return new Promise(resolve => setTimeout(resolve, 30));
}

module.exports = { run };

if (require.main === module) {
  run().catch(err => {
    console.error(err);
    process.exitCode = 1;
  });
}
