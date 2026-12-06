'use strict';

/**
 * Example/regression demo for optional keep-alive branches.
 *
 * Run with:
 *   node tools/build.cjs && node tools/run-demo.cjs examples/keep-alive.cjs
 *
 * This demo wires keep-alive into the normal Transition / PathNode / ResolveContext / ViewService
 * pipeline (no separate router, no resolve-only cache).  It uses an in-memory location and a
 * lightweight ViewConfig factory that records config identity and load counts.
 */

const assert = require('node:assert/strict');
const { UIRouter } = require('../.build/src/router');
const { servicesPlugin, memoryLocationPlugin } = require('../.build/src/vanilla/plugins');
const { ResolveContext } = require('../.build/src/resolve/resolveContext');

function makeHarness() {
  const router = new UIRouter();
  router.plugin(servicesPlugin);
  router.plugin(memoryLocationPlugin);
  router.urlMatcherFactory.$get();
  router.stateService.defaultErrorHandler(() => {});

  const events = [];
  const createdConfigs = [];
  const configByState = {};
  let configSequence = 0;

  // Every registered state that declares `render: true` gets one demo ViewConfig.
  router.stateRegistry.decorator('views', (state) =>
    state.self.render
      ? {
          $default: {
            $type: 'demo',
            $context: state,
            $uiViewName: '$default',
            $uiViewContextAnchor: '',
          },
        }
      : {}
  );

  router.viewService._pluginapi._viewConfigFactory('demo', (path, viewDecl) => {
    const stateName = viewDecl.$context.name;
    const config = {
      $id: ++configSequence,
      stateName,
      viewDecl,
      loads: 0,
      load() {
        this.loads++;
        return Promise.resolve(this);
      },
    };
    createdConfigs.push(config);
    configByState[stateName] = config;
    return config;
  });

  // A single ui-view; track the ViewConfig currently bound to it.
  let shownConfig;
  router.viewService.registerUIView({
    $type: 'demo',
    id: 1,
    name: '$default',
    fqn: '$default',
    creationContext: router.stateRegistry.root(),
    configUpdated(config) {
      shownConfig = config;
    },
  });

  const lifecycle = (name) => ({
    onEnter: () => events.push('enter:' + name),
    onExit: () => events.push('exit:' + name),
    onRetain: () => events.push('retain:' + name),
    onInactivate: () => events.push('inactivate:' + name),
    onReactivate: () => events.push('reactivate:' + name),
  });

  return {
    router,
    events,
    createdConfigs,
    configByState,
    activeConfigs: () => router.viewService._pluginapi._activeViewConfigs(),
    shownConfig: () => shownConfig,
    lifecycle,
  };
}

async function run() {
  const h = makeHarness();
  const router = h.router;
  const $state = router.stateService;
  const $url = router.urlService;
  const $keepAlive = router.keepAliveService;

  let boardSerial = 0;
  let canvasSerial = 0;
  let inspectorSerial = 0;

  const resolveValue = (transition, token) =>
    new ResolveContext(transition.treeChanges('to')).getResolvable(token).data;

  // Awaits a navigation, returning the Transition object.
  const go = async (to, params) => {
    const promise = $state.go(to, params);
    const transition = promise.transition;
    await promise;
    return transition;
  };
  const reload = async (stateName) => {
    const promise = $state.reload(stateName);
    const transition = promise.transition;
    await promise;
    return transition;
  };
  // Returns the events since the last call and clears the buffer.
  const takeEvents = () => {
    const captured = h.events.slice();
    h.events.length = 0;
    return captured;
  };
  const suspendedRootNames = () => $keepAlive.branches().map((b) => b.rootState.name).sort();
  const configsCreatedFor = (stateName) => h.createdConfigs.filter((c) => c.stateName === stateName).length;

  // ---- state tree: keep-alive workspaces nested under a shared "work" parent ----
  router.stateRegistry.register({ name: 'work', url: '/work/:id' });

  router.stateRegistry.register(
    Object.assign(
      {
        name: 'work.board',
        url: '/board?tab',
        keepAlive: true,
        render: true,
        // `tab` is dynamic: changing it must update the kept branch in place, not rebuild it.
        params: { tab: { value: 'overview', dynamic: true } },
        resolve: { boardData: () => ({ who: 'board', serial: ++boardSerial }) },
      },
      h.lifecycle('work.board')
    )
  );

  router.stateRegistry.register(
    Object.assign(
      {
        name: 'work.board.canvas',
        url: '/canvas',
        render: true,
        resolve: { canvasData: () => ({ who: 'canvas', serial: ++canvasSerial }) },
      },
      h.lifecycle('work.board.canvas')
    )
  );

  router.stateRegistry.register(
    Object.assign(
      {
        name: 'work.inspector',
        url: '/inspect',
        keepAlive: true,
        render: true,
        resolve: { inspectorData: () => ({ who: 'inspector', serial: ++inspectorSerial }) },
      },
      h.lifecycle('work.inspector')
    )
  );

  // A normal (non keep-alive) branch: control case; must keep exiting/re-entering.
  router.stateRegistry.register(
    Object.assign(
      {
        name: 'work.report',
        url: '/report',
        render: true,
      },
      h.lifecycle('work.report')
    )
  );

  // A second normal (non keep-alive) branch: control case; must keep exiting/re-entering.
  router.stateRegistry.register(
    Object.assign({ name: 'work.plain', url: '/plain', render: true }, h.lifecycle('work.plain'))
  );

  // A transition whose resolve always fails (for the failed-navigation recovery check).
  router.stateRegistry.register({
    name: 'work.broken',
    url: '/broken',
    render: true,
    resolve: { brokenData: () => Promise.reject(new Error('broken resolve')) },
  });

  // ---------------------------------------------------------------------------------------------
  // 1) First entry executes resolve, onEnter and view load.
  // ---------------------------------------------------------------------------------------------
  const first = await go('work.board.canvas', { id: '7' });
  const boardData1 = resolveValue(first, 'boardData');
  const canvasData1 = resolveValue(first, 'canvasData');
  const boardConfig1 = h.configByState['work.board'];
  const canvasConfig1 = h.configByState['work.board.canvas'];

  assert.deepEqual(takeEvents(), ['enter:work.board', 'enter:work.board.canvas']);
  assert.equal(boardSerial, 1);
  assert.equal(canvasSerial, 1);
  assert.equal(boardConfig1.loads, 1);
  assert.equal(canvasConfig1.loads, 1);
  assert.equal(h.shownConfig(), canvasConfig1);
  assert.deepEqual(suspendedRootNames(), []);

  // ---------------------------------------------------------------------------------------------
  // 2) Leaving the keep-alive branch suspends it: onInactivate child-first, no onExit.
  // ---------------------------------------------------------------------------------------------
  await go('work.inspector');
  assert.deepEqual(takeEvents(), [
    'inactivate:work.board.canvas',
    'inactivate:work.board',
    'enter:work.inspector',
  ]);
  assert.equal($state.current.name, 'work.inspector');
  assert.equal($url.url(), '/work/7/inspect');
  assert.equal(boardConfig1.loads, 1);
  assert.deepEqual(h.activeConfigs().map((c) => c.stateName), ['work.inspector']);
  assert.deepEqual(suspendedRootNames(), ['work.board']);

  // ---------------------------------------------------------------------------------------------
  // 3) Going back restores the branch: onReactivate parent-first; resolve and ViewConfig identities
  //    are reused, with no re-resolve / re-enter / re-load.  Dynamic params update in place.
  // ---------------------------------------------------------------------------------------------
  const back = await go('work.board.canvas', { id: '7', tab: 'focus' });
  const boardData2 = resolveValue(back, 'boardData');
  const canvasData2 = resolveValue(back, 'canvasData');
  const boardConfig2 = h.configByState['work.board'];
  const canvasConfig2 = h.configByState['work.board.canvas'];

  // The visible inspector is also a keep-alive branch, so it is suspended (not exited).
  assert.deepEqual(takeEvents(), [
    'inactivate:work.inspector',
    'reactivate:work.board',
    'reactivate:work.board.canvas',
  ]);
  assert.equal(boardSerial, 1);
  assert.equal(canvasSerial, 1);
  assert.equal(boardConfig1.loads, 1, 'board ViewConfig.load is not called again');
  assert.equal(canvasConfig1.loads, 1, 'canvas ViewConfig.load is not called again');
  assert.equal(configsCreatedFor('work.board'), 1);
  assert.equal(configsCreatedFor('work.board.canvas'), 1);
  assert.equal(boardData1, boardData2, 'board resolve object identity is reused');
  assert.equal(canvasData1, canvasData2, 'canvas resolve object identity is reused');
  assert.equal(boardConfig1, boardConfig2, 'board ViewConfig identity is reused');
  assert.equal(canvasConfig1, canvasConfig2, 'canvas ViewConfig identity is reused');
  assert.equal(h.shownConfig(), canvasConfig1);
  assert.equal($state.params.tab, 'focus');
  assert.equal($state.href('work.board.canvas', { id: '7', tab: 'focus' }), '#/work/7/board/canvas?tab=focus');
  assert.equal($url.url(), '/work/7/board/canvas?tab=focus');
  assert.deepEqual(suspendedRootNames(), ['work.inspector']);

  // ---------------------------------------------------------------------------------------------
  // 4) A blocked transition and a failing resolve must not replace the shown view / url, and the
  //    suspended branch must still be restorable afterwards.
  // ---------------------------------------------------------------------------------------------
  await go('work.report'); // board suspended, inspector still suspended
  assert.deepEqual(takeEvents(), [
    'inactivate:work.board.canvas',
    'inactivate:work.board',
    'enter:work.report',
  ]);
  assert.deepEqual(suspendedRootNames(), ['work.board', 'work.inspector']);

  const beforeBlockedUrl = $url.url();
  const beforeBlockedConfig = h.shownConfig();
  const unhook = router.transitionService.onBefore({ to: 'work.board.**' }, () => false);
  await assert.rejects($state.go('work.board.canvas', { id: '7' }));
  assert.equal($url.url(), beforeBlockedUrl);
  assert.equal(h.shownConfig(), beforeBlockedConfig);
  assert.deepEqual(suspendedRootNames(), ['work.board', 'work.inspector']);
  assert.deepEqual(takeEvents(), [], 'a blocked transition does not inactivate anything');
  unhook();

  await assert.rejects($state.go('work.broken'));
  const afterFailedResolve = takeEvents();
  assert.equal($url.url(), beforeBlockedUrl);
  assert.equal(h.shownConfig(), beforeBlockedConfig);
  assert.deepEqual(suspendedRootNames(), ['work.board', 'work.inspector']);
  // Only the normal exit of the displayed (non keep-alive) branch happens; the suspended workspaces
  // are untouched and remain restorable.
  assert.ok(!afterFailedResolve.some((e) => e.startsWith('inactivate:') || e.startsWith('reactivate:')));
  assert.equal($state.current.name, 'work.report');

  // A hook failing after the transition has been created (onStart) must also leave the suspended
  // branch intact and not commit a partial suspension plan.
  let failNextStart = true;
  const offStart = router.transitionService.onStart({ to: 'work.board.**' }, () => {
    if (failNextStart) throw new Error('start hook failure');
    return undefined;
  });
  await assert.rejects($state.go('work.board.canvas', { id: '7' }));
  failNextStart = false;
  offStart();
  assert.equal($url.url(), beforeBlockedUrl);
  assert.equal(h.shownConfig(), beforeBlockedConfig);
  assert.deepEqual(suspendedRootNames(), ['work.board', 'work.inspector']);

  const recovered = await go('work.board.canvas', { id: '7', tab: 'focus' });
  assert.deepEqual(takeEvents(), [
    'exit:work.report',
    'reactivate:work.board',
    'reactivate:work.board.canvas',
  ]);
  assert.equal(resolveValue(recovered, 'boardData'), boardData1);
  assert.equal(resolveValue(recovered, 'canvasData'), canvasData1);
  assert.deepEqual(suspendedRootNames(), ['work.inspector']);

  // ---------------------------------------------------------------------------------------------
  // 5) A non-dynamic parameter change of an ancestor (here `work.id`) truly exits the suspended
  //    branch, children before parents, and does not reuse the old instance.
  // ---------------------------------------------------------------------------------------------
  await go('work.report'); // suspend board again
  assert.deepEqual(takeEvents(), [
    'inactivate:work.board.canvas',
    'inactivate:work.board',
    'enter:work.report',
  ]);

  const changedAncestor = await go('work.board.canvas', { id: '9', tab: 'focus' });
  const boardAfterAncestor = resolveValue(changedAncestor, 'boardData');
  const canvasAfterAncestor = resolveValue(changedAncestor, 'canvasData');
  const ancestorEvents = takeEvents();

  assert.notEqual(boardAfterAncestor, boardData1);
  assert.notEqual(canvasAfterAncestor, canvasData1);
  const canvasExit = ancestorEvents.indexOf('exit:work.board.canvas');
  const boardExit = ancestorEvents.indexOf('exit:work.board');
  assert.ok(canvasExit !== -1 && boardExit !== -1, 'the stale branch is truly exited');
  assert.ok(canvasExit < boardExit, 'suspended descendants exit child-before-parent');
  assert.ok(ancestorEvents.includes('enter:work.board'));
  assert.ok(ancestorEvents.includes('enter:work.board.canvas'));
  assert.equal($url.url(), '/work/9/board/canvas?tab=focus');

  // ---------------------------------------------------------------------------------------------
  // 6) Reloading an ancestor truly exits the suspended descendants (child to parent).  Reloading
  //    an unrelated sibling keep-alive branch must leave the suspended branch alone.
  // ---------------------------------------------------------------------------------------------
  await go('work.inspector'); // suspend board (child-first)
  takeEvents();
  await reload('work');
  const reloadEvents = takeEvents();
  assert.deepEqual(suspendedRootNames(), [], 'ancestor reload clears the suspended branch');
  const reloadCanvasExit = reloadEvents.indexOf('exit:work.board.canvas');
  const reloadBoardExit = reloadEvents.indexOf('exit:work.board');
  assert.ok(reloadCanvasExit !== -1 && reloadBoardExit !== -1);
  assert.ok(reloadCanvasExit < reloadBoardExit, 'ancestor reload exits suspended branch child-before-parent');

  // Re-establish a suspended board, then reload only the unrelated active keep-alive sibling.
  await go('work.board.canvas', { id: '11' });
  await go('work.inspector'); // board suspended
  takeEvents();
  await reload('work.inspector');
  const siblingReloadEvents = takeEvents();
  assert.deepEqual(suspendedRootNames(), ['work.board'], 'reloading a sibling branch keeps the suspended board');
  assert.ok(siblingReloadEvents.includes('exit:work.inspector'));
  assert.ok(siblingReloadEvents.includes('enter:work.inspector'));

  const boardRestored = await go('work.board.canvas', { id: '11' });
  assert.deepEqual(takeEvents(), [
    'inactivate:work.inspector',
    'reactivate:work.board',
    'reactivate:work.board.canvas',
  ]);
  const boardData11 = resolveValue(boardRestored, 'boardData');
  assert.ok(boardData11 !== boardData1, 're-entry after ancestor reload fetched a new resolve');

  // ---------------------------------------------------------------------------------------------
  // 7) Two workspaces in one router do not share keep-alive data.
  // ---------------------------------------------------------------------------------------------
  // At this point `work.board` is active (id 11) and `work.inspector` is suspended.
  const inspectorSuspended = $keepAlive.findBranch(router.stateRegistry.matcher.find('work.inspector'));
  assert.ok(inspectorSuspended, 'the inspector branch is suspended independently of the board branch');
  const boardActiveData = boardData11;

  // Move to the normal report branch, then bring the inspector branch back.
  await go('work.report');
  takeEvents();
  const inspectorEntry2 = await go('work.inspector');
  const inspectorData2 = resolveValue(inspectorEntry2, 'inspectorData');

  assert.deepEqual(suspendedRootNames(), ['work.board']);
  assert.equal(inspectorSuspended.nodes[0].resolvables.filter((r) => r.token === 'inspectorData')[0].data, inspectorData2,
    'inspector reuses its own suspended resolve object');
  assert.notEqual(inspectorData2, boardActiveData, 'workspaces never share the same kept data object');

  // Restore the board branch and verify it still holds its own kept object, unchanged by the inspector.
  await go('work.report');
  takeEvents();
  const boardRestoredAgain = await go('work.board.canvas', { id: '11' });
  assert.equal(resolveValue(boardRestoredAgain, 'boardData'), boardActiveData, 'board keeps its own data');
  assert.notEqual(resolveValue(boardRestoredAgain, 'boardData'), inspectorData2);

  // ---------------------------------------------------------------------------------------------
  // 8) Control: an unmarked branch still exits and re-enters (fresh resolve and view load).
  // ---------------------------------------------------------------------------------------------
  await go('work.board.canvas', { id: '11' });
  takeEvents();
  const plainEntry1 = await go('work.plain');
  assert.equal(plainEntry1.success, true);
  takeEvents();
  await go('work.board.canvas', { id: '11' }); // leaves plain branch: true exit
  const leavePlainEvents = takeEvents();
  assert.ok(leavePlainEvents.includes('exit:work.plain'), 'unmarked branch exits normally');
  const plainConfig1 = h.configByState['work.plain'];

  // Re-enter the plain branch from the board; it must execute onEnter again with a new ViewConfig.
  await go('work.plain');
  assert.deepEqual(takeEvents(), ['inactivate:work.board.canvas', 'inactivate:work.board', 'enter:work.plain']);
  const plainConfig2 = h.configByState['work.plain'];
  assert.notEqual(plainConfig2, plainConfig1, 'an unmarked branch gets a new ViewConfig on re-entry');
  assert.equal(plainConfig2.loads, 1, 'the new ViewConfig was loaded');
  assert.ok(configsCreatedFor('work.plain') >= 2);
  assert.equal(plainConfig1.loads, 1);

  // ---------------------------------------------------------------------------------------------
  // 9) Global transitionService registration works the same as state declarations.
  // ---------------------------------------------------------------------------------------------
  const globalEvents = [];
  const offInact = router.transitionService.onInactivate(
    { suspended: (state) => state.keepAlive === true },
    (trans, state) => globalEvents.push('global:inactivate:' + state.name)
  );
  const offReact = router.transitionService.onReactivate(
    { reactivated: (state) => state.keepAlive === true },
    (trans, state) => globalEvents.push('global:reactivate:' + state.name)
  );

  await go('work.inspector'); // plain exits; inspector enters fresh
  takeEvents();
  await go('work.report'); // inspector (active keep-alive branch) is suspended
  takeEvents();
  await go('work.inspector'); // reactivates inspector; board stays suspended
  takeEvents();
  offInact();
  offReact();
  assert.ok(globalEvents.includes('global:inactivate:work.inspector'), 'global onInactivate fired for the suspended state');
  assert.ok(globalEvents.includes('global:reactivate:work.inspector'), 'global onReactivate fired for the restored state');
  assert.ok(!globalEvents.some((e) => e.includes('work.board')), 'unrelated suspended board is untouched');
  assert.ok(!globalEvents.some((e) => e.includes('work.report')), 'normal branches are not inactivated');

  // ---------------------------------------------------------------------------------------------
  // 10) Keep-alive hooks can read the branch's existing resolve values.
  // ---------------------------------------------------------------------------------------------
  await go('work.board.canvas', { id: '11' }); // make the board branch active
  takeEvents();
  const hookReads = [];
  const offRead = router.transitionService.onInactivate({ suspended: 'work.board' }, (trans, state) => {
    hookReads.push(['inactivate', state.name, trans.injector(state).get('boardData')]);
  });
  await go('work.inspector'); // board suspended; hook observes its own resolve
  offRead();
  takeEvents();

  const reactivateReads = [];
  const offReadReact = router.transitionService.onReactivate({ reactivated: 'work.board' }, (trans, state) => {
    reactivateReads.push(['reactivate', state.name, trans.injector(state).get('boardData')]);
  });
  await go('work.board.canvas', { id: '11' }); // restore
  offReadReact();
  takeEvents();

  assert.equal(hookReads.length, 1);
  assert.equal(reactivateReads.length, 1);
  const observedInact = hookReads[0][2];
  const observedReact = reactivateReads[0][2];
  assert.ok(observedInact && observedInact.who === 'board', 'onInactivate can read the suspended resolve');
  assert.equal(observedInact, observedReact, 'onReactivate reads the same retained resolve object');

  // ---------------------------------------------------------------------------------------------
  // Summary output
  // ---------------------------------------------------------------------------------------------
  console.log(
    'first_entry resolves=2 enters=2 view_loads=%d',
    boardConfig1.loads + canvasConfig1.loads
  );
  console.log('suspend inactivate_child_first=true exits=0 reuse_resolve=true reuse_view=true no_reload=true');
  console.log(
    'reactivate parent_first=true url=/work/7/board/canvas?tab=focus href=#/work/7/board/canvas?tab=focus'
  );
  console.log('ancestor_param_change exit_child_first=true ancestor_reload exits_suspended=true sibling_reload_kept=true');
  console.log('failed_navigation_preserved=true workspaces_isolated=true normal_branch_exit_enter=true');

  router.dispose();
}

module.exports = { run };
