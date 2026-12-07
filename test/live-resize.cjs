// numeric behavior tests for the opt-in liveResize option.
// run via: node task_support/run.cjs target
module.exports = async function liveResizeTest({ check, group, env }) {
  const { Flickity, document, box, event, frame, frames } = env;

  // ----- shared helpers ----- //

  function makeCarousel( hostWidth, cellWidths, options = {} ) {
    const host = box( document.createElement('div'), hostWidth );
    document.body.append( host );
    const cellElems = cellWidths
      .map( ( w ) => box( document.createElement('div'), w, 80 ) );
    host.append( ...cellElems );
    const flkty = new Flickity( host, {
      percentPosition: false,
      resize: false,
      liveResize: true,
      ...options,
    } );
    return { host, flkty };
  }

  // full pointer press -> drag sequence, mirroring Unidragger mouse events
  function drag( flkty, startX, endX ) {
    flkty.viewport.dispatchEvent(
      event( 'mousedown', { pageX: startX, pageY: 10, button: 0, target: flkty.viewport } ) );
    frame( 0 );
    document.dispatchEvent( event( 'mousemove', { pageX: startX + 5, pageY: 10 } ) );
    document.dispatchEvent( event( 'mousemove', { pageX: endX, pageY: 10 } ) );
    frame( 16 );
  }

  function release( flkty, pageX ) {
    document.dispatchEvent( event( 'mouseup', { pageX, pageY: 10 } ) );
  }

  // viewport-relative screen x of a rendered cell point, matching the
  // production slider/cell transforms for LTR and RTL
  function screenOf( flkty, cell, ratio, shift = 0 ) {
    const R = cell.x + ( flkty.isWrapping ? shift * flkty.slideableWidth : 0 );
    const slider = flkty.options.rightToLeft ?
      -( flkty.x + flkty.cursorPosition ) : flkty.x + flkty.cursorPosition;
    const cellPx = flkty.options.rightToLeft ? -R : R;
    return flkty.options.rightToLeft ?
      flkty.size.innerWidth + slider + cellPx - ( 1 - ratio ) * cell.size.width :
      slider + cellPx + ratio * cell.size.width;
  }

  function trackEvents( flkty ) {
    const counts = { select: 0, change: 0, uiChange: 0, resize: 0 };
    for ( const name of Object.keys( counts ) ) {
      flkty.on( name, () => counts[ name ]++ );
    }
    return counts;
  }

  // ----- normal layout ----- //

  await group( 'normal', async () => {
    // liveResize is opt-in and off by default
    check.equal( Flickity.defaults.liveResize, false );

    const { host, flkty } = makeCarousel( 400, [100, 130, 160, 110], { groupCells: true } );
    check.equal( flkty.cells.length, 4 );
    check.equal( flkty.slides.length, 2 );
    check.equal( flkty.slideableWidth, 500 );

    // idle resize keeps the original, settle-based behavior
    box( host, 250 );
    flkty.resize();
    check.equal( flkty.size.innerWidth, 250 );
    check.equal( flkty.slides.length, 3 );
    check.equal( flkty.pageDots.dots.length, 3 );

    // an empty carousel stays safe through the live path
    const emptyHost = box( document.createElement('div'), 300 );
    document.body.append( emptyHost );
    const empty = new Flickity( emptyHost, { liveResize: true, resize: false } );
    check.equal( empty.cells.length, 0 );
    empty.liveResize();
    check.equal( empty.slides.length, 0 );
    check.equal( empty.isActive, true );

    // opt-out: moving resize is still ignored entirely
    const off = makeCarousel( 400, [100, 100], { liveResize: false } ).flkty;
    off.isAnimating = true;
    box( off.element, 300 );
    off.resize();
    check.equal( off.size.innerWidth, 400 );
  } );

  // ----- continuous resize while dragging ----- //

  await group( 'drag', async () => {
    const { host, flkty } = makeCarousel( 400, [100, 130, 160, 110] );
    // press lands on cell0 at ratio 0.25 (screen 175), then drag 30px left
    drag( flkty, 175, 145 );
    check.equal( flkty.dragMoveCell, flkty.cells[0] );
    check.near( flkty.dragStartRatio, 0.25 );

    const { dragMoveCell: cell, dragStartRatio: ratio, dragMoveCellShift: shift } = flkty;
    const screenBefore = screenOf( flkty, cell, ratio, shift );
    const xBefore = flkty.x;

    box( host, 300 );
    flkty.resize();

    // the grabbed point stays at the same screen x
    check.near( screenOf( flkty, cell, ratio, shift ), screenBefore );
    // geometry was really re-measured and the track moved, no jump back
    check.notEqual( flkty.x, xBefore );
    check.equal( flkty.size.innerWidth, 300 );

    // repeating the same cumulative displacement must not snap content back
    const anchoredX = flkty.x;
    document.dispatchEvent( event( 'mousemove', { pageX: 145, pageY: 10 } ) );
    frame( 32 );
    check.near( flkty.x, anchoredX );

    // ten more pointer pixels move the content by ten pixels
    document.dispatchEvent( event( 'mousemove', { pageX: 135, pageY: 10 } ) );
    frame( 48 );
    check.near( flkty.x - anchoredX, -10 );
  } );

  // ----- inertia and free scroll ----- //

  await group( 'inertia', async () => {
    const { host, flkty } = makeCarousel( 400, [100, 100, 100, 100, 100] );
    drag( flkty, 200, 150 );
    release( flkty, 150 );
    check.equal( flkty.isAnimating, true );

    const velocityBefore = flkty.velocity;
    const centerHit = flkty._getLiveResizeCellAtScreen( flkty.size.innerWidth / 2 );
    const contentBefore = screenOf( flkty, centerHit.cell, centerHit.ratio, centerHit.shift );
    const queuedFrames = frames.size;

    box( host, 300 );
    flkty.resize();

    // pixel velocity and the running loop are preserved, no extra rAF
    check.near( flkty.velocity, velocityBefore );
    check.equal( flkty.isAnimating, true );
    check.equal( frames.size, queuedFrames );
    // the point under the viewport center stays visually put
    check.near(
      screenOf( flkty, centerHit.cell, centerHit.ratio, centerHit.shift ),
      contentBefore );

    // freeScroll keeps gliding on the post-resize geometry
    const free = makeCarousel( 400, [90, 90, 90, 90, 90, 90], { freeScroll: true } );
    const { host: freeHost, flkty: freeFlkty } = free;
    drag( freeFlkty, 200, 170 );
    release( freeFlkty, 170 );
    const freeScrolling = freeFlkty.isFreeScrolling;
    const freeVelocity = freeFlkty.velocity;
    box( freeHost, 320 );
    freeFlkty.resize();
    check.equal( freeFlkty.isFreeScrolling, freeScrolling );
    check.near( freeFlkty.velocity, freeVelocity );
    const predictedX = freeFlkty.x + freeFlkty.velocity;
    frame( 64 );
    check.near( freeFlkty.x, predictedX );
  } );

  // ----- wrap around first/last ----- //

  await group( 'wrap', async () => {
    const { host, flkty } = makeCarousel( 300, [100, 100, 100], { wrapAround: true } );
    check.equal( flkty.isWrapping, true );

    drag( flkty, 150, 100 );
    const anchor = flkty._getLiveResizeAnchor();
    const screenBefore = anchor.screenX;
    const xBefore = flkty.x;

    box( host, 240 );
    flkty.resize();

    // same visible copy stays under the pointer
    check.near( screenOf( flkty, anchor.cell, anchor.ratio, anchor.shift ), screenBefore );
    // no whole-loop jump: x changes by less than one loop width
    check.ok( Math.abs( flkty.x - xBefore ) < flkty.slideableWidth );

    // dragging across a boundary stays continuous, no full-circle jump
    document.dispatchEvent( event( 'mousemove', { pageX: -100, pageY: 10 } ) );
    frame( 80 );
    check.near( flkty.dragX, flkty.x );
    const farAnchor = flkty._getLiveResizeAnchor();
    check.near(
      screenOf( flkty, farAnchor.cell, farAnchor.ratio, farAnchor.shift ),
      farAnchor.screenX );
    check.ok( Math.abs( flkty.x ) < flkty.slideableWidth * 2 );
  } );

  // ----- right to left ----- //

  await group( 'rtl', async () => {
    const { host, flkty } = makeCarousel( 400, [100, 130, 160, 110], { rightToLeft: true } );
    // press on whatever cell is rendered at screen 100 in the RTL rest layout
    drag( flkty, 100, 130 );
    check.ok( Boolean( flkty.dragMoveCell ) );

    const { dragMoveCell: cell, dragStartRatio: ratio } = flkty;
    const screenBefore = screenOf( flkty, cell, ratio );

    box( host, 300 );
    flkty.resize();
    check.near( screenOf( flkty, cell, ratio ), screenBefore );

    // pointer moving right (RTL forward) keeps following 1:1 in the free region
    const anchoredX = flkty.x;
    document.dispatchEvent( event( 'mousemove', { pageX: 140, pageY: 10 } ) );
    frame( 48 );
    check.near( flkty.x - anchoredX, -10 );

    // RTL + wrapAround keeps the same visible copy without a full loop
    const wrap = makeCarousel( 300, [100, 120, 140],
      { rightToLeft: true, wrapAround: true } );
    const { host: wrapHost, flkty: wrapFlkty } = wrap;
    drag( wrapFlkty, 150, 190 );
    const wrapAnchor = wrapFlkty._getLiveResizeAnchor();
    const wrapScreenBefore = wrapAnchor.screenX;
    const wrapXBefore = wrapFlkty.x;
    box( wrapHost, 240 );
    wrapFlkty.resize();
    check.near(
      screenOf( wrapFlkty, wrapAnchor.cell, wrapAnchor.ratio, wrapAnchor.shift ),
      wrapScreenBefore );
    check.ok( Math.abs( wrapFlkty.x - wrapXBefore ) < wrapFlkty.slideableWidth );
  } );

  // ----- grouping and control sync ----- //

  await group( 'grouping', async () => {
    const { host, flkty } = makeCarousel( 400, [100, 130, 160, 110], { groupCells: true } );
    flkty.select( 1, false, true );
    const firstCell = flkty.selectedCell;
    check.equal( flkty.slides.length, 2 );

    const counts = trackEvents( flkty );
    flkty.isAnimating = true; // force the live resize path
    box( host, 250 );
    flkty.resize();

    // original first selected cell still belongs to the selected slide
    check.ok( flkty.selectedSlide.cells.includes( firstCell ) );
    check.equal( flkty.slides.length, 3 );
    // dots and buttons follow the new slide set
    check.equal( flkty.pageDots.dots.length, 3 );
    check.equal( flkty.pageDots.dots.indexOf( flkty.pageDots.selectedDot ), flkty.selectedIndex );
    check.equal( flkty.nextButton.element.hasAttribute( 'disabled' ), true );
    // select syncs controls; change fires once for the index move; no uiChange
    check.equal( counts.select, 1 );
    check.equal( counts.change, 1 );
    check.equal( counts.uiChange, 0 );
    check.equal( counts.resize, 1 );

    // a further resize that keeps the logical index emits select but not change
    const second = trackEvents( flkty );
    box( host, 240 );
    flkty.resize();
    check.equal( second.change, 0 );
    check.ok( second.select >= 1 );
    check.equal( second.uiChange, 0 );
  } );
};
