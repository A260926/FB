/*
 * Real-browser linked SplitHandleGroup suite.
 *
 * Runs under task_support/run.cjs target inside a real headless Chrome.
 * Every geometric comparison goes through getBoundingClientRect() /
 * offset* on the real DOM; no geometry API is replaced or mocked.
 */
async function runLinkedSplitTests(L, check) {
  const { SplitPanel, Widget, MessageLoop, SplitHandleGroup } = L;

  const flush = () => MessageLoop.flush();
  const raf2 = () => new Promise(resolve =>
    requestAnimationFrame(() => requestAnimationFrame(resolve)));
  // Settle the frame pipeline without hanging if a headless frame pump is
  // slow: double rAF normally, a short timer as the fallback.
  const frameTick = () => Promise.race([raf2(), wait(150)]);
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const close = (a, b, tol = 0.5) => Math.abs(a - b) <= tol;
  const rectOf = node => node.getBoundingClientRect();

  // Neutral page shell: zero body margin so the explicit host offsets are
  // the real client coordinates used by the assertions.
  const shellStyle = document.createElement('style');
  shellStyle.textContent = [
    'html,body{margin:0!important;padding:0!important;background:#fff}',
    'body{font:13px -apple-system,BlinkMacSystemFont,sans-serif}',
    '.lst-row{position:absolute;background:#f4f6fb}',
    '.lst-pane{box-sizing:border-box;border:1px solid #8a93b8;padding:6px;',
    '  background:#dde6f7;overflow:hidden;color:#1d2742}',
    '.lst-pane.lst-b{background:#e6f1dc;border-color:#7c9a66;color:#24351a}',
    '.lst-readout{position:fixed;right:8px;top:8px;z-index:99;font:12px monospace;',
    '  background:#fff8;border:1px solid #999;padding:4px 6px;max-width:46%}'
  ].join('\n');
  document.head.appendChild(shellStyle);

  let suiteSeq = 0;

  /**
   * Build a real two-child SplitPanel inside an absolutely positioned host.
   * `x/y` are the host's real client origin; `mins/maxs` are outer-box
   * constraints set as inline px styles (the same source LayoutItem reads).
   */
  function buildRow(options) {
    const o = Object.assign({
      id: 'row' + (++suiteSeq), x: 0, y: 0, w: 600, h: 110,
      orientation: 'horizontal', spacing: 4,
      mins: [120, 140], maxs: [null, null],
      boxBorder: null, boxPadding: null, paneVariant: ''
    }, options);

    const host = document.createElement('div');
    host.className = 'lst-row';
    host.id = o.id;
    host.style.left = o.x + 'px';
    host.style.top = o.y + 'px';
    host.style.width = o.w + 'px';
    host.style.height = o.h + 'px';
    document.body.appendChild(host);

    const panel = new SplitPanel({ orientation: o.orientation, spacing: o.spacing });
    if (o.boxBorder) {
      panel.node.style.border = o.boxBorder;
    }
    if (o.boxPadding) {
      panel.node.style.padding = o.boxPadding;
    }

    const axisMin = o.orientation === 'horizontal' ? 'minWidth' : 'minHeight';
    const axisMax = o.orientation === 'horizontal' ? 'maxWidth' : 'maxHeight';

    const panes = o.mins.map((min, i) => {
      const pane = new Widget();
      pane.addClass('lst-pane');
      if (o.paneVariant === 'b') {
        pane.addClass('lst-b');
      }
      pane.node.textContent = o.id + ' pane ' + i + ' min=' + min;
      pane.node.style[axisMin] = min + 'px';
      if (o.maxs[i] !== null && o.maxs[i] !== undefined) {
        pane.node.style[axisMax] = o.maxs[i] + 'px';
      }
      panel.addWidget(pane);
      return pane;
    });

    Widget.attach(panel, host);
    panel.node.style.width = o.w + 'px';
    panel.node.style.height = o.h + 'px';
    panel.setRelativeSizes([1, 1]);
    panel.fit();
    flush();

    return { id: o.id, host, panel, panes, options: o };
  }

  /** The shared guide coordinate: handle[0] left (horizontal) / top (vertical). */
  function guideClient(row) {
    const r = row.panel.handles[0].getBoundingClientRect();
    return row.panel.orientation === 'horizontal' ? r.left : r.top;
  }

  /** Real rendered outer size of a pane along the layout axis. */
  function paneSize(row, index) {
    const r = row.panes[index].node.getBoundingClientRect();
    return row.panel.orientation === 'horizontal' ? r.width : r.height;
  }

  function makePointer(type, cx, cy, buttons) {
    return new PointerEvent(type, {
      bubbles: true, cancelable: true, composed: true,
      button: 0, buttons, pointerId: 1, isPrimary: true, pointerType: 'mouse',
      clientX: cx, clientY: cy
    });
  }

  /**
   * Dispatch a real pointer drag on a row's separator handle. The press
   * uses the handle centre, so the grab offset is the handle half-width;
   * `dx/dy` is the pointer displacement along the layout axis.
   */
  async function realDrag(row, delta, axis = row.panel.orientation, awaitFrame = true) {
    const handle = row.panel.handles[0];
    const hr = handle.getBoundingClientRect();
    const horizontal = axis === 'horizontal';
    const downX = hr.left + hr.width / 2;
    const downY = hr.top + hr.height / 2;
    const moveX = downX + (horizontal ? delta : 0);
    const moveY = downY + (horizontal ? 0 : delta);

    handle.dispatchEvent(makePointer('pointerdown', downX, downY, 1));
    document.dispatchEvent(makePointer('pointermove', moveX, moveY, 1));
    if (awaitFrame) {
      await frameTick();
    }
    document.dispatchEvent(makePointer('pointerup', moveX, moveY, 0));
    flush();
    await frameTick();
    return { downX, downY, moveX, moveY };
  }

  function connectPositions(group) {
    const positions = [];
    const slot = (_sender, value) => positions.push(value);
    group.changed.connect(slot);
    return positions;
  }

  // =========================================================================
  // common_bounds: the fixture numeric contract, finite maxima, validation.
  // =========================================================================
  {
    const A = buildRow({ id: 'cb-a', x: 0, y: 0, mins: [120, 140] });
    const B = buildRow({ id: 'cb-b', x: 50, y: 0, mins: [220, 180], paneVariant: 'b' });
    const group = new SplitHandleGroup();
    const signals = connectPositions(group);

    check('common_bounds', group.add(A.panel) === true, 'add first member succeeds');
    check('common_bounds', group.add(B.panel) === true, 'add offset second member succeeds');
    check('common_bounds', close(group.position, guideClient(A), 0.5),
      'first member uses its own current separator line');
    check('common_bounds', close(guideClient(A), guideClient(B), 0.5),
      'both handle boundaries share one client coordinate after add');

    const bounds = group.commonBounds;
    check('common_bounds', !!bounds && close(bounds.min, 270) && close(bounds.max, 456),
      'common range is [270,456] from real constraints, got ' + JSON.stringify(bounds));

    signals.length = 0;
    check('common_bounds', group.moveTo(150) === true, 'moveTo(150) reports feasible');
    check('common_bounds', close(group.position, 270), 'request 150 clamps to 270 (got ' + group.position + ')');
    check('common_bounds', close(paneSize(A, 0), 270) && close(paneSize(A, 1), 326),
      'A panes are 270/326, got ' + [paneSize(A, 0), paneSize(A, 1)]);
    check('common_bounds', close(paneSize(B, 0), 220) && close(paneSize(B, 1), 376),
      'B panes are 220/376, got ' + [paneSize(B, 0), paneSize(B, 1)]);
    check('common_bounds', close(guideClient(A), 270) && close(guideClient(B), 270),
      'real handle rects both sit at client 270');
    check('common_bounds', signals.length === 1 && signals[0] === 270,
      'changed emits once with committed position 270, got ' + JSON.stringify(signals));

    check('common_bounds', group.moveTo(150) === true, 'duplicate clamped request feasible');
    check('common_bounds', signals.length === 1, 'repeated unchanged request emits nothing');

    check('common_bounds', group.moveTo(500) === true, 'moveTo(500) feasible');
    check('common_bounds', close(group.position, 456), 'request 500 clamps to 456 (got ' + group.position + ')');
    check('common_bounds', close(paneSize(A, 0), 456) && close(paneSize(A, 1), 140),
      'A panes are 456/140, got ' + [paneSize(A, 0), paneSize(A, 1)]);
    check('common_bounds', close(paneSize(B, 0), 406) && close(paneSize(B, 1), 190),
      'B panes are 406/190, got ' + [paneSize(B, 0), paneSize(B, 1)]);
    check('common_bounds', signals[signals.length - 1] === 456, 'last signal payload is 456');

    // Fractional pixels are retained.
    check('common_bounds', group.moveTo(300.25), 'fractional request accepted');
    check('common_bounds', close(group.position, 300.25, 1e-6), 'fractional group position kept');
    check('common_bounds', close(paneSize(A, 0), 300.25, 0.5) && close(paneSize(A, 1), 295.75, 0.5),
      'fractional pane sizes kept within 0.5px');
    group.dispose();

    // Finite maxima are honored exactly like the min constraints.
    const E = buildRow({ id: 'cb-e', x: 0, y: 140, mins: [120, 140], maxs: [400, null] });
    const F = buildRow({ id: 'cb-f', x: 0, y: 140, mins: [100, 100] });
    const gMax = new SplitHandleGroup();
    check('common_bounds', gMax.add(E.panel) && gMax.add(F.panel), 'finite-max pair joins');
    const mb = gMax.commonBounds;
    check('common_bounds', !!mb && close(mb.min, 120) && close(mb.max, 400),
      'finite-max intersection [120,400], got ' + JSON.stringify(mb));
    check('common_bounds', gMax.moveTo(999), 'move beyond finite max');
    check('common_bounds', close(gMax.position, 400), 'clamped to finite max 400');
    check('common_bounds', paneSize(E, 0) <= 400.5 && close(paneSize(E, 0), 400),
      'first child respects finite max, got ' + paneSize(E, 0));
    check('common_bounds', close(paneSize(E, 1), 196), 'second child takes remainder 196');
    gMax.dispose();

    // Border + padding on the panel are read from the real box: the same
    // fixture numbers shift by the real border/padding origin and track.
    const D1 = buildRow({
      id: 'cb-d1', x: 0, y: 300, mins: [120, 140],
      boxBorder: '2px solid #333', boxPadding: '4px'
    });
    const D2 = buildRow({
      id: 'cb-d2', x: 50, y: 300, mins: [220, 180], paneVariant: 'b',
      boxBorder: '2px solid #333', boxPadding: '4px'
    });
    const gBox = new SplitHandleGroup();
    check('common_bounds', gBox.add(D1.panel) && gBox.add(D2.panel), 'boxed pair joins');
    // Expected from the real box model: origin 6 / 56, available 584;
    // common interval [276,450].
    const bb = gBox.commonBounds;
    check('common_bounds', !!bb && close(bb.min, 276) && close(bb.max, 450),
      'boxed common range [276,450] from real border/padding, got ' + JSON.stringify(bb));
    check('common_bounds', gBox.moveTo(150), 'boxed move clamps');
    check('common_bounds', close(guideClient(D1), 276, 0.5) && close(guideClient(D2), 276, 0.5),
      'boxed handles align at real client 276');
    check('common_bounds', close(paneSize(D1, 0), 270) && close(paneSize(D1, 1), 314),
      'boxed D1 sizes 270/314 (border/padding aware), got ' + [paneSize(D1, 0), paneSize(D1, 1)]);
    check('common_bounds', close(paneSize(D2, 0), 220) && close(paneSize(D2, 1), 364),
      'boxed D2 sizes 220/364, got ' + [paneSize(D2, 0), paneSize(D2, 1)]);
    gBox.dispose();

    // Validation: TypeError for invalid add / move input.
    const gValid = new SplitHandleGroup();
    let typeError = false;
    try { gValid.add({}); } catch (e) { typeError = e instanceof TypeError; }
    check('common_bounds', typeError, 'add(non-SplitPanel) throws TypeError');

    const unattached = new SplitPanel();
    typeError = false;
    try { gValid.add(unattached); } catch (e) { typeError = e instanceof TypeError; }
    check('common_bounds', typeError, 'add(unattached) throws TypeError');

    const oneChild = buildRow({ id: 'cb-one', x: 0, y: 470, mins: [100, 100] });
    oneChild.panes[1].parent = null;
    flush();
    typeError = false;
    try { gValid.add(oneChild.panel); } catch (e) { typeError = e instanceof TypeError; }
    check('common_bounds', typeError, 'add(panel without two visible children) throws TypeError');

    const hMember = buildRow({ id: 'cb-h', x: 0, y: 620, mins: [120, 140] });
    check('common_bounds', gValid.add(hMember.panel), 'horizontal member establishes direction');
    const vMember = buildRow({ id: 'cb-v', x: 0, y: 620, w: 160, h: 600, orientation: 'vertical', mins: [120, 140] });
    typeError = false;
    try { gValid.add(vMember.panel); } catch (e) { typeError = e instanceof TypeError; }
    check('common_bounds', typeError, 'orientation mismatch throws TypeError');

    const other = new SplitHandleGroup();
    const claimed = buildRow({ id: 'cb-claimed', x: 0, y: 700, mins: [120, 140] });
    check('common_bounds', other.add(claimed.panel), 'panel joins first group');
    typeError = false;
    try { gValid.add(claimed.panel); } catch (e) { typeError = e instanceof TypeError; }
    check('common_bounds', typeError, 'panel already in another group throws TypeError');
    other.dispose();
    gValid.dispose();

    // Infeasible add rolls back without linking or moving anyone.
    const gRoll = new SplitHandleGroup();
    const base = buildRow({ id: 'cb-roll-base', x: 0, y: 820, mins: [120, 140] });
    check('common_bounds', gRoll.add(base.panel), 'rollback group has base');
    const huge = buildRow({ id: 'cb-roll-huge', x: 0, y: 820, mins: [400, 400] });
    const baseFirstBefore = paneSize(base, 0);
    check('common_bounds', gRoll.add(huge.panel) === false, 'infeasible add returns false');
    check('common_bounds', huge.panel._groupLink === null, 'rejected panel stays unlinked');
    check('common_bounds', close(paneSize(base, 0), baseFirstBefore), 'existing member geometry unchanged by failed add');
    check('common_bounds', gRoll.moveTo(200) === true, 'existing group still answers after rollback');
    gRoll.dispose();
  }

  // =========================================================================
  // offset_drag: real PointerEvents, both orientations, parent offsets.
  // =========================================================================
  {
    const A = buildRow({ id: 'od-ha', x: 0, y: 0, mins: [120, 140] });
    const B = buildRow({ id: 'od-hb', x: 50, y: 0, mins: [220, 180], paneVariant: 'b' });
    const group = new SplitHandleGroup();
    const signals = connectPositions(group);
    let handleMoved = 0;
    A.panel.handleMoved.connect(() => { handleMoved++; });
    check('offset_drag', group.add(A.panel) && group.add(B.panel), 'horizontal offset pair joined');
    check('offset_drag', close(rectOf(B.panel.node).left - rectOf(A.panel.node).left, 50),
      'real parent offset is 50px');
    check('offset_drag', group.moveTo(150), 'normalize horizontal pair to 270');
    signals.length = 0;
    handleMoved = 0;

    // Real pointer drag on A's handle: +30px along X with the grab offset
    // preserved by the panel's own delta math.
    const beforeA0 = paneSize(A, 0);
    await realDrag(A, 30);
    check('offset_drag', handleMoved === 1, 'the dragged panel emits handleMoved once on release');
    check('offset_drag', signals.length >= 1, 'group emitted during the real drag, count=' + signals.length);
    check('offset_drag', close(group.position, 300, 0.5),
      'drag +30 moves shared line 270 -> 300 (got ' + group.position + ')');
    check('offset_drag', close(guideClient(A), 300, 0.5) && close(guideClient(B), 300, 0.5),
      'both real handle left boundaries align at clientX 300 after PointerEvents');
    check('offset_drag', close(paneSize(A, 0), beforeA0 + 30, 0.6),
      'dragged row first pane grew by the pointer displacement');
    check('offset_drag', close(paneSize(A, 0), 300) && close(paneSize(A, 1), 296),
      'A sizes at 300 are 300/296, got ' + [paneSize(A, 0), paneSize(A, 1)]);
    check('offset_drag', close(paneSize(B, 0), 250) && close(paneSize(B, 1), 346),
      'offset B follows the same client line: 250/346, got ' + [paneSize(B, 0), paneSize(B, 1)]);
    // Every signal payload, when read, already sees laid-out members.
    for (const p of signals) {
      check('offset_drag', typeof p === 'number' && close(guideClient(A), p, 0.5),
        'signal payload ' + p + ' matches committed handle geometry');
    }
    group.dispose();

    // Vertical pair with a real Y parent offset.
    const V1 = buildRow({ id: 'od-va', x: 0, y: 220, w: 170, h: 600, orientation: 'vertical', mins: [120, 140] });
    const V2 = buildRow({ id: 'od-vb', x: 0, y: 270, w: 170, h: 600, orientation: 'vertical', mins: [220, 180], paneVariant: 'b' });
    const gV = new SplitHandleGroup();
    const vSignals = connectPositions(gV);
    check('offset_drag', gV.add(V1.panel) && gV.add(V2.panel), 'vertical offset pair joined');
    check('offset_drag', close(rectOf(V2.panel.node).top - rectOf(V1.panel.node).top, 50),
      'vertical parent offset is 50px in real client Y');
    check('offset_drag', gV.moveTo(150), 'normalize vertical pair to 270');
    vSignals.length = 0;

    await realDrag(V1, 20);
    check('offset_drag', close(gV.position, 290, 0.5),
      'vertical drag +20 moves shared Y line 270 -> 290 (got ' + gV.position + ')');
    check('offset_drag', close(guideClient(V1), 290, 0.5) && close(guideClient(V2), 290, 0.5),
      'both real handle top boundaries align at clientY 290');
    check('offset_drag', close(paneSize(V1, 0), 290) && close(paneSize(V1, 1), 306),
      'V1 heights 290/306, got ' + [paneSize(V1, 0), paneSize(V1, 1)]);
    check('offset_drag', close(paneSize(V2, 0), 240) && close(paneSize(V2, 1), 356),
      'offset V2 heights 240/356 (origin Y=50), got ' + [paneSize(V2, 0), paneSize(V2, 1)]);
    check('offset_drag', vSignals.length >= 1, 'vertical real drag emitted changed');

    // Drag against the lower clamp: pointer keeps moving but the line stays.
    const h0 = guideClient(V1);
    await realDrag(V1, -400);
    check('offset_drag', close(gV.position, 270, 0.5), 'vertical drag clamps at common lower bound 270');
    check('offset_drag', close(guideClient(V1), 270, 0.5) && close(guideClient(V2), 270, 0.5),
      'both vertical handles remain aligned at the clamp');
    gV.dispose();

    // An ungrouped ordinary panel still drags independently via the same path.
    const solo = buildRow({ id: 'od-solo', x: 220, y: 220, mins: [120, 140] });
    let soloMoved = 0;
    solo.panel.handleMoved.connect(() => { soloMoved++; });
    const soloBefore = paneSize(solo, 0);
    await realDrag(solo, 40);
    check('offset_drag', soloMoved === 1, 'ungrouped panel handleMoved once');
    check('offset_drag', close(paneSize(solo, 0), soloBefore + 40, 0.6),
      'ungrouped panel still resizes from real PointerEvents');
  }

  // =========================================================================
  // collapse_restore: hide/preserve state, drag while collapsed, restore at
  // the current group line, hostile constraints block restore.
  // =========================================================================
  {
    const A = buildRow({ id: 'cr-a', x: 0, y: 0, mins: [120, 140] });
    const B = buildRow({ id: 'cr-b', x: 50, y: 0, mins: [220, 180], paneVariant: 'b' });

    // Real internal input state inside B's first pane.
    const input = document.createElement('input');
    input.type = 'text';
    input.value = 'cr-input-state';
    B.panes[0].node.appendChild(input);

    const group = new SplitHandleGroup();
    const signals = connectPositions(group);
    group.add(A.panel);
    group.add(B.panel);
    check('collapse_restore', group.moveTo(150), 'start narrative at clamped 270');
    check('collapse_restore', close(group.position, 270), 'narrative line is 270');
    const signalsAtStart = signals.length;

    check('collapse_restore', group.setCollapsed(B.panel, 'first') === true, 'collapse B first succeeds');
    check('collapse_restore', B.panes[0] === B.panel.widgets[0], 'Widget object identity preserved');
    check('collapse_restore', B.panes[0].isHidden === true, 'first child marked hidden');
    check('collapse_restore', getComputedStyle(B.panes[0].node).display === 'none',
      'hidden child is display:none from real CSS');
    check('collapse_restore', B.panes[0].node.isConnected === true, 'collapsed Widget node remains in the DOM');
    check('collapse_restore', B.panes[0].node.querySelector('input') === input && input.value === 'cr-input-state',
      'internal input element and value preserved');
    check('collapse_restore', close(paneSize(B, 1), 600, 0.6),
      'surviving B pane is laid out by the real SplitLayout (~600), got ' + paneSize(B, 1));
    check('collapse_restore', signals.length === signalsAtStart + 1 && signals[signals.length - 1] === 270,
      'collapse emits one changed signal at the saved line');

    const sigAfterCollapse = signals.length;
    check('collapse_restore', group.setCollapsed(B.panel, 'first') === true, 'repeated same collapse returns true');
    check('collapse_restore', signals.length === sigAfterCollapse, 'repeated collapse emits nothing');

    // With B out of the common interval, A can reach 150.
    check('collapse_restore', group.moveTo(150) === true, 'A-only move to 150 feasible');
    check('collapse_restore', close(group.position, 150), 'saved group line becomes 150');
    check('collapse_restore', close(paneSize(A, 0), 150) && close(paneSize(A, 1), 446),
      'A alone is 150/446, got ' + [paneSize(A, 0), paneSize(A, 1)]);
    check('collapse_restore', close(paneSize(B, 1), 600, 0.6), 'collapsed B keeps its own full layout');
    check('collapse_restore', signals[signals.length - 1] === 150, 'drag while collapsed signalled 150');

    // Restore uses the current group line (150) clamped into the re-solved
    // intersection [270,456] -> 270, moving both rows together.
    check('collapse_restore', group.setCollapsed(B.panel, null) === true, 'restore B succeeds');
    check('collapse_restore', B.panes[0].isHidden === false, 'B first child shown again');
    check('collapse_restore', getComputedStyle(B.panes[0].node).display !== 'none', 'B first visible in real CSS');
    check('collapse_restore', B.panes[0].node.querySelector('input') === input && input.value === 'cr-input-state',
      'input state survives restore');
    check('collapse_restore', close(group.position, 270), 'restore clamps saved 150 to common 270');
    check('collapse_restore', close(paneSize(A, 0), 270) && close(paneSize(A, 1), 326),
      'A moved together to 270/326 after restore');
    check('collapse_restore', close(paneSize(B, 0), 220) && close(paneSize(B, 1), 376),
      'B restored at 220/376');
    check('collapse_restore', close(guideClient(A), 270, 0.5) && close(guideClient(B), 270, 0.5),
      'both handle boundaries realign at 270 on restore');
    check('collapse_restore', signals[signals.length - 1] === 270, 'restore signalled 270 once');
    const sigAtRestored = signals.length;
    check('collapse_restore', group.setCollapsed(B.panel, null) === true, 'repeat restore is idempotent');
    check('collapse_restore', signals.length === sigAtRestored, 'repeat restore emits nothing');
    group.dispose();

    // Collapse the second side as well.
    const C = buildRow({ id: 'cr-c', x: 0, y: 120, mins: [120, 140] });
    const gSide = new SplitHandleGroup();
    gSide.add(C.panel);
    check('collapse_restore', gSide.setCollapsed(C.panel, 'second') === true, 'collapse second side');
    check('collapse_restore', C.panes[1].isHidden === true && C.panes[0].isHidden === false,
      'second child hidden, first remains');
    check('collapse_restore', close(paneSize(C, 0), 600, 0.6), 'remaining first pane fills track');
    check('collapse_restore', gSide.setCollapsed(C.panel, null) === true, 'restore second-side member');
    check('collapse_restore', !C.panes[0].isHidden && !C.panes[1].isHidden, 'both children visible after restore');
    gSide.dispose();

    // Hostile constraints after collapse: each panel still lays out alone,
    // but the common intersection is empty -> restore fails and changes
    // nothing on the displayed members.
    const H = buildRow({ id: 'cr-h', x: 0, y: 260, mins: [120, 140] });
    const K = buildRow({ id: 'cr-k', x: 50, y: 260, mins: [220, 180], paneVariant: 'b' });
    const gHostile = new SplitHandleGroup();
    const hSignals = connectPositions(gHostile);
    gHostile.add(H.panel);
    gHostile.add(K.panel);
    gHostile.moveTo(150); // -> 270
    gHostile.setCollapsed(K.panel, 'first');
    gHostile.moveTo(150); // H-only -> 150
    check('collapse_restore', close(gHostile.position, 150), 'hostile scenario parked at 150');

    // Change constraints through the real inline styles + fit path.
    K.panes[0].node.style.minWidth = '400px';
    H.panes[1].node.style.minWidth = '200px';
    H.panel.fit();
    K.panel.fit();
    flush();

    const hSizesBefore = H.panel.layout.absoluteSizes().slice();
    const hHintsBefore = H.panel.layout._sizers.map(s => s.sizeHint);
    const kSecondBefore = paneSize(K, 1);
    const signalsBeforeFail = hSignals.length;
    const posBeforeFail = gHostile.position;

    const restored = gHostile.setCollapsed(K.panel, null);
    check('collapse_restore', restored === false, 'restore with no common intersection returns false');
    check('collapse_restore', K.panes[0].isHidden === true, 'K remains collapsed after failed restore');
    check('collapse_restore', hSignals.length === signalsBeforeFail, 'failed restore emits no signal');
    check('collapse_restore', close(gHostile.position, posBeforeFail), 'saved group position retained');
    check('collapse_restore', JSON.stringify(H.panel.layout.absoluteSizes()) === JSON.stringify(hSizesBefore),
      'displayed H sizes unchanged after failed restore');
    check('collapse_restore', JSON.stringify(H.panel.layout._sizers.map(s => s.sizeHint)) === JSON.stringify(hHintsBefore),
      'displayed H size hints unchanged after failed restore');
    check('collapse_restore', close(paneSize(K, 1), kSecondBefore), 'displayed K geometry unchanged');

    // Each panel alone is still layoutable under the new constraints.
    check('collapse_restore', gHostile.moveTo(120) === true, 'active H can still move after failure');
    check('collapse_restore', close(gHostile.position, 120), 'H clamps to its new lower bound 120');
    check('collapse_restore', K.panel.widgets.length === 2 && K.panes[0] === K.panel.widgets[0],
      'K Widget objects still intact');
    gHostile.dispose();
  }

  // =========================================================================
  // lifecycle: queued frames before remove, late callbacks, ordinary drag
  // afterwards, disposal and child-removal unlinking.
  // =========================================================================
  {
    const P = buildRow({ id: 'lc-p', x: 0, y: 0, mins: [120, 140] });
    const Q = buildRow({ id: 'lc-q', x: 50, y: 0, mins: [220, 180], paneVariant: 'b' });
    const group = new SplitHandleGroup();
    group.add(P.panel);
    group.add(Q.panel);
    check('lifecycle', group.moveTo(300), 'lifecycle pair at 300');
    const pWidthQueuedBefore = paneSize(P, 0);
    check('lifecycle', close(pWidthQueuedBefore, 300), 'P starts at first size 300');

    // Queue a drag frame on P via a real pointer sequence, then remove P
    // before the animation frame is served.
    const handleP = P.panel.handles[0];
    const hrP = handleP.getBoundingClientRect();
    const downX = hrP.left + hrP.width / 2;
    const downY = hrP.top + hrP.height / 2;
    handleP.dispatchEvent(makePointer('pointerdown', downX, downY, 1));
    document.dispatchEvent(makePointer('pointermove', downX + 60, downY, 1));
    // The panel now owns a pending requestAnimationFrame(_applyDrag).
    check('lifecycle', P.panel._pressData !== null, 'pointer press data exists with queued frame');

    group.remove(P.panel);
    check('lifecycle', P.panel._groupLink === null, 'remove unbinds the panel link');
    check('lifecycle', P.panel._pressData === null, 'remove releases the grab and cancels the frame');

    // Let any frame that was not cancelled run; the late callback must not
    // write the departed panel.
    await frameTick();
    await wait(30);
    check('lifecycle', close(paneSize(P, 0), pWidthQueuedBefore, 0.6),
      'queued frame never wrote the removed panel (size stayed ' + pWidthQueuedBefore + ', got ' + paneSize(P, 0) + ')');
    check('lifecycle', close(guideClient(Q), 300, 0.5), 'remaining Q keeps the committed group line 300');

    // The removed panel is an ordinary independent SplitPanel again and
    // its real pointer drag works.
    let pMoved = 0;
    P.panel.handleMoved.connect(() => { pMoved++; });
    const pBeforeOrdinary = paneSize(P, 0);
    await realDrag(P, 50);
    check('lifecycle', pMoved === 1, 'ordinary drag after remove emits handleMoved once');
    check('lifecycle', close(paneSize(P, 0), pBeforeOrdinary + 50, 0.6),
      'removed panel resizes via the ordinary path after unlink');
    check('lifecycle', close(guideClient(Q), 300, 0.5), 'Q untouched by P ordinary drag');
    group.dispose();

    // Panel disposal auto-removes it from the group.
    const R = buildRow({ id: 'lc-r', x: 0, y: 160, mins: [120, 140] });
    const S = buildRow({ id: 'lc-s', x: 50, y: 160, mins: [220, 180], paneVariant: 'b' });
    const gDispose = new SplitHandleGroup();
    gDispose.add(R.panel);
    gDispose.add(S.panel);
    gDispose.moveTo(300);
    R.panel.dispose();
    flush();
    check('lifecycle', R.panel._groupLink === null, 'panel dispose unlinks its group');
    check('lifecycle', gDispose.moveTo(200) === true, 'group still operates after member disposal');
    check('lifecycle', close(gDispose.position, 270, 0.5), 'surviving S clamps to its range 270');
    gDispose.dispose();

    // Removing a child widget unlinks the panel through the child-removed path.
    const T = buildRow({ id: 'lc-t', x: 0, y: 320, mins: [120, 140] });
    const U = buildRow({ id: 'lc-u', x: 50, y: 320, mins: [220, 180], paneVariant: 'b' });
    const gChild = new SplitHandleGroup();
    gChild.add(T.panel);
    gChild.add(U.panel);
    gChild.moveTo(300);
    T.panes[0].parent = null;
    flush();
    await frameTick();
    check('lifecycle', T.panel._groupLink === null, 'child removal unlinks the panel');
    check('lifecycle', gChild.moveTo(200) === true, 'group still operates after child removal');
    check('lifecycle', close(gChild.position, 270, 0.5), 'U realigns to 270 after T departure');
    gChild.dispose();

    // Group dispose detaches every link and stops serving.
    const gFinal = new SplitHandleGroup();
    const X = buildRow({ id: 'lc-x', x: 0, y: 480, mins: [120, 140] });
    gFinal.add(X.panel);
    gFinal.dispose();
    check('lifecycle', gFinal.isDisposed === true, 'group reports disposed');
    check('lifecycle', X.panel._groupLink === null, 'dispose clears member links');
    let threw = false;
    try { gFinal.add(X.panel); } catch (e) { threw = e instanceof TypeError; }
    check('lifecycle', threw, 'add to disposed group throws TypeError');
  }
}
