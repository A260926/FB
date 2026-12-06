'use strict';

/**
 * Identity-restoration application suite for the Splide breakpoint
 * destroy / remount flow.
 *
 * Run against the built bundle (default, same loader as test/application-baseline.cjs):
 *   node test/identity-check.cjs
 *
 * Run directly against the TypeScript sources while iterating:
 *   SPLIDE_ENTRY=src/js/index.ts node test/identity-check.cjs
 */

const path = require( 'path' );
const assert = require( 'assert/strict' );

const BASE  = path.resolve( __dirname, '..' );
const TOOLS = path.join( BASE, '.runtime-baseline-tools/node_modules' );
const esbuild = require( path.join( TOOLS, 'esbuild' ) );
const { JSDOM } = require( path.join( TOOLS, 'jsdom' ) );

const ENTRY = process.env.SPLIDE_ENTRY || 'dist/js/splide.cjs.js';

/* ------------------------------------------------------------------ */
/* Bundle loading                                                      */
/* ------------------------------------------------------------------ */

let SplideClass;
let BundleExports;

function loadSplide() {
  if ( SplideClass ) return SplideClass;

  const code = esbuild.buildSync( {
    entryPoints : [ path.join( BASE, ENTRY ) ],
    bundle      : true,
    write       : false,
    platform    : 'node',
    format      : 'cjs',
    nodePaths   : [ TOOLS ],
    define      : {
      'process.env.NODE_ENV' : '"test"',
      '__VERSION__'           : '"4.1.4"',
      '__DATE__'              : '""',
    },
  } ).outputFiles[ 0 ].text;

  const mod = { exports: {} };
  // eslint-disable-next-line no-new-func
  new Function( 'require', 'module', 'exports', code )( require, mod, mod.exports );
  BundleExports = mod.exports;
  SplideClass = mod.exports.Splide || mod.exports.default;
  return SplideClass;
}

/* ------------------------------------------------------------------ */
/* Environment                                                         */
/* ------------------------------------------------------------------ */

const GLOBAL_KEYS = [
  'window', 'document', 'HTMLElement', 'Element', 'Node', 'MutationObserver',
  'Event', 'KeyboardEvent', 'MouseEvent', 'TouchEvent', 'PointerEvent',
  'CustomEvent', 'DOMParser', 'getComputedStyle', 'requestAnimationFrame',
  'cancelAnimationFrame',
];

const DOM_HTML = '<!doctype html><html><body><main id="root"></main></body></html>';

function createEnv( { reducedMotion = false, width = 1280 } = {} ) {
  const dom = new JSDOM( DOM_HTML, {
    url               : 'https://example.test/app/',
    pretendToBeVisual : true,
  } );
  const w = dom.window;

  for ( const k of GLOBAL_KEYS ) {
    if ( typeof w[ k ] === 'undefined' ) continue;
    global[ k ] = typeof w[ k ] === 'function'
      && [ 'getComputedStyle', 'requestAnimationFrame', 'cancelAnimationFrame' ].includes( k )
      ? w[ k ].bind( w )
      : w[ k ];
  }
  Object.defineProperty( global, 'navigator', { configurable: true, value: w.navigator } );

  /* Controllable matchMedia ------------------------------------------------ */
  const mqls = new Map();

  function makeMql( query ) {
    const listeners = new Set();
    const mql = {
      media     : query,
      matches   : /reduced-motion/.test( query ) ? reducedMotion : false,
      onchange  : null,
      addListener( cb ) { listeners.add( cb ); },
      removeListener( cb ) { listeners.delete( cb ); },
      addEventListener( type, cb ) { if ( type === 'change' ) listeners.add( cb ); },
      removeEventListener( type, cb ) { if ( type === 'change' ) listeners.delete( cb ); },
      _emit() {
        for ( const cb of [ ...listeners ] ) {
          cb.call( mql, { matches: mql.matches, media: query, target: mql, type: 'change' } );
        }
      },
    };
    return mql;
  }

  global.matchMedia = w.matchMedia = ( query ) => {
    if ( ! mqls.has( query ) ) mqls.set( query, makeMql( query ) );
    return mqls.get( query );
  };

  /* Timer-backed rAF so Autoplay's real loop can run under the suite ------- */
  let rafId = 0;
  const rafTimers = new Map();
  global.requestAnimationFrame = ( cb ) => {
    const id = ++rafId;
    const t = setTimeout( () => {
      rafTimers.delete( id );
      cb( Date.now() );
    }, 16 );
    rafTimers.set( id, t );
    return id;
  };
  global.cancelAnimationFrame = ( id ) => {
    const t = rafTimers.get( id );
    if ( t ) clearTimeout( t );
    rafTimers.delete( id );
  };
  w.requestAnimationFrame = global.requestAnimationFrame;
  w.cancelAnimationFrame = global.cancelAnimationFrame;

  function queryMatches( query, viewport ) {
    const max = query.match( /max-width:\s*(\d+)px/ );
    const min = query.match( /min-width:\s*(\d+)px/ );
    if ( max ) return viewport <= +max[ 1 ];
    if ( min ) return viewport >= +min[ 1 ];
    return false;
  }

  let viewport = width;

  function setViewport( next ) {
    viewport = next;
    for ( const [ query, mql ] of mqls ) {
      if ( /width:/.test( query ) ) {
        const nextMatches = queryMatches( query, next );
        if ( mql.matches !== nextMatches ) {
          mql.matches = nextMatches;
          mql._emit();
        }
      }
    }
  }

  function setReducedMotion( value ) {
    for ( const [ query, mql ] of mqls ) {
      if ( /reduced-motion/.test( query ) && mql.matches !== value ) {
        mql.matches = value;
        mql._emit();
      }
    }
  }

  function wait( ms ) {
    return new Promise( resolve => setTimeout( resolve, ms ) );
  }

  function fire( target, type, init = {} ) {
    const Ctor = init.Ctor || w.Event;
    const e = new Ctor( type, { bubbles: true, cancelable: true, ...init.eventInit } );
    if ( init.props ) Object.assign( e, init.props );
    target.dispatchEvent( e );
    return e;
  }

  function key( target, keyName ) {
    const e = new w.KeyboardEvent( 'keydown', {
      key: keyName, code: keyName, keyCode: 0, which: 0, bubbles: true, cancelable: true,
    } );
    target.dispatchEvent( e );
    return e;
  }

  function transitionEnd( list ) {
    return fire( list, 'transitionend' );
  }

  function mouse( target, type, x, y = 0 ) {
    const e = new w.MouseEvent( type, { bubbles: true, cancelable: true, button: 0, clientX: x, clientY: y } );
    Object.defineProperty( e, 'pageX', { value: x } );
    Object.defineProperty( e, 'pageY', { value: y } );
    target.dispatchEvent( e );
    return e;
  }

  function close() {
    for ( const t of rafTimers.values() ) clearTimeout( t );
    rafTimers.clear();
    try { w.close(); } catch ( e ) { /* noop */ }
  }

  return {
    dom, w, document: w.document, mqls,
    setViewport, setReducedMotion, wait, fire, key, transitionEnd, mouse, close,
    get viewport() { return viewport; },
  };
}

/* ------------------------------------------------------------------ */
/* Page / layout helpers                                               */
/* ------------------------------------------------------------------ */

function slideHtml( ids, { links = false } = {} ) {
  return ids.map( ( id, i ) => `
    <li class="splide__slide" data-slide-id="${ id }">
      <div class="slide-inner">${ id }</div>
      ${ links ? `<a href="#${ id }" data-link="${ id }" class="slide-link">link-${ id }</a>` : ''}
    </li>` ).join( '' );
}

function mountPage( env, {
  ids = [ 'p0', 'p1', 'p2', 'p3', 'p4', 'p5' ],
  options = {},
  html,
  width = 1280,
  slideWidth = 1000,
  withLayout = true,
} = {} ) {
  const { document } = env;
  document.getElementById( 'root' ).innerHTML = `
    <section class="splide" id="product-splide">
      <div class="splide__track">
        <ul class="splide__list">
          ${ html || slideHtml( ids, options.__links ? { links: true } : {} ) }
        </ul>
      </div>
    </section>`;

  const root  = document.getElementById( 'product-splide' );
  const track = root.querySelector( '.splide__track' );
  const list  = root.querySelector( '.splide__list' );

  if ( withLayout ) mockLayout( env, root, track, list, width, slideWidth );

  const S = loadSplide();
  const splide = new S( root, {
    type       : 'loop',
    perPage    : 1,
    speed      : 0,
    autoplay   : false,
    pagination : true,
    keyboard   : true,
    breakpoints: { 768: { destroy: true } },
    ...options,
  } );
  splide.mount();

  return { splide, root, track, list };
}

function mockLayout( env, root, track, list, width, slideWidth ) {
  const rect = ( x, y, w, h ) => ( {
    x, y, width: w, height: h, top: y, right: x + w, bottom: y + h, left: x,
    toJSON() { return {}; },
  } );
  const transformLeft = ( elm ) => {
    const m = ( elm.style.transform || '' ).match( /translate[XY]\(([-\d.]+)px\)/ );
    return m ? parseFloat( m[ 1 ] ) : 0;
  };

  root.getBoundingClientRect = () => rect( 0, 0, width, 400 );
  track.getBoundingClientRect = () => rect( 0, 0, width, 400 );
  list.getBoundingClientRect = () => rect( transformLeft( list ), 0, width, 400 );

  const mockSlide = ( slide, index ) => {
    slide.getBoundingClientRect = () => rect( slideWidth * index + transformLeft( list ), 0, slideWidth, 400 );
  };

  const mockAll = () => {
    [ ...list.querySelectorAll( '.splide__slide' ) ].forEach( ( el ) => {
      if ( el.__identityRectMocked ) return;
      el.__identityRectMocked = true;
      const all = [ ...list.children ].filter( c => c.classList && c.classList.contains( 'splide__slide' ) );
      mockSlide( el, all.indexOf( el ) );
    } );
  };

  const originals = [ ...list.children ].filter( el => el.classList && el.classList.contains( 'splide__slide' ) );
  originals.forEach( ( el, i ) => mockSlide( el, i ) );

  // Clones are inserted while mounting; size them synchronously as they land.
  const originalInsertBefore = list.insertBefore.bind( list );
  const originalAppendChild = list.appendChild.bind( list );
  list.insertBefore = function patchedInsertBefore( node, ref ) {
    const result = originalInsertBefore( node, ref );
    if ( node && node.classList && node.classList.contains( 'splide__slide' ) ) mockAll();
    return result;
  };
  list.appendChild = function patchedAppendChild( node ) {
    const result = originalAppendChild( node );
    if ( node && node.classList && node.classList.contains( 'splide__slide' ) ) mockAll();
    return result;
  };

  const observer = new env.w.MutationObserver( mockAll );
  observer.observe( list, { childList: true } );

  return () => {
    observer.disconnect();
    list.insertBefore = originalInsertBefore;
    list.appendChild = originalAppendChild;
  };
}

/* ------------------------------------------------------------------ */
/* Assertion helpers                                                    */
/* ------------------------------------------------------------------ */

const originalSlideAt = ( splide, index ) => splide.Components.Slides.getAt( index );

const activeOriginalId = ( splide ) => {
  const slide = originalSlideAt( splide, splide.index );
  return slide && ! slide.isClone ? slide.slide.getAttribute( 'data-slide-id' ) : null;
};

const paginationButtons = ( splide ) => [ ...splide.Components.Pagination.items ].map( item => item.button );

const activePaginationButton = ( splide ) => paginationButtons( splide ).find( b => b.getAttribute( 'aria-selected' ) === 'true' );

function assertRestoredIdentity( splide, expectedId, message ) {
  assert.equal( splide.length, expectedId ? splide.length : 0, `${ message }: length` );
  const slide = originalSlideAt( splide, splide.index );
  assert.ok( slide, `${ message }: active Slide component exists at index ${ splide.index }` );
  assert.equal( slide.isClone, false, `${ message }: active target must be an original slide, got clone` );
  assert.equal( slide.slide.getAttribute( 'data-slide-id' ), expectedId,
    `${ message }: expected original ${ expectedId }, got ${ slide.slide.getAttribute( 'data-slide-id' ) } (index ${ splide.index })` );
}

/* ------------------------------------------------------------------ */
/* Test runner                                                         */
/* ------------------------------------------------------------------ */

const tests = [];
const test = ( name, fn ) => tests.push( { name, fn } );

/* ------------------------------------------------------------------ */
/* Scenario 1: basic identity restore across a breakpoint cycle        */
/* ------------------------------------------------------------------ */

test( 'restores the same original slide (not a clone index) after destroy/remount', ( env ) => {
  const { splide, list } = mountPage( env );

  splide.go( 3 );
  assert.equal( splide.index, 3 );
  assert.equal( activeOriginalId( splide ), 'p3' );

  env.setViewport( 400 ); // crosses max-width:768 -> destroy
  assert.equal( splide.state.is( splide.constructor.STATES.DESTROYED ), true, 'instance destroyed on small breakpoint' );
  assert.equal( list.querySelectorAll( '.splide__slide.splide__slide--clone' ).length, 0, 'clones removed on destroy' );

  env.setViewport( 1280 ); // crosses back -> remount
  assert.equal( splide.state.is( splide.constructor.STATES.IDLE ), true, 'instance idle after remount' );
  assert.equal( splide.length, 6 );
  assertRestoredIdentity( splide, 'p3', 'basic cycle' );

  const activeDot = activePaginationButton( splide );
  assert.ok( activeDot, 'active pagination dot exists' );
  assert.equal( activeDot.getAttribute( 'aria-current' ), 'true', 'active pagination dot exposes aria-current' );
  assert.equal( paginationButtons( splide ).indexOf( activeDot ), 3, 'pagination page 3 active' );

  // Clones were regenerated; the active target must still be the original node.
  const activeSlide = originalSlideAt( splide, splide.index ).slide;
  assert.equal( activeSlide.classList.contains( 'splide__clone' ), false );
  splide.destroy( true );
} );

/* ------------------------------------------------------------------ */
/* Scenario 2: mid loop-end crossing keeps the destination original   */
/* ------------------------------------------------------------------ */

test( 'preserves the original identity while crossing the loop end', ( env ) => {
  const { splide } = mountPage( env, { ids: [ 'a', 'b', 'c', 'd', 'e' ] } );

  splide.go( 4 ); // last original
  assert.equal( activeOriginalId( splide ), 'e' );

  // Move forward across the end: Controller index is already looped to 0 (original 'a').
  splide.go( '>' );
  assert.equal( splide.index, 0 );
  assert.equal( activeOriginalId( splide ), 'a' );

  env.setViewport( 400 );
  env.setViewport( 1280 );

  assertRestoredIdentity( splide, 'a', 'forward loop-end crossing' );

  // The physical clone of 'a' must never be the active/return target.
  let active = originalSlideAt( splide, splide.index );
  assert.equal( active.isClone, false );
  assert.equal( active.slide.getAttribute( 'data-slide-id' ), 'a' );
  assert.equal( active.slide.classList.contains( 'splide__clone' ), false );

  // Backward crossing from the first slide wraps to the LAST original ('e'),
  // which an "always jump to first" implementation would get wrong.
  splide.go( 0 );
  splide.go( '<' );
  assert.equal( splide.index, 4 );
  assert.equal( activeOriginalId( splide ), 'e' );

  env.setViewport( 400 );
  env.setViewport( 1280 );
  assertRestoredIdentity( splide, 'e', 'backward loop-start crossing' );

  active = originalSlideAt( splide, splide.index );
  assert.equal( active.isClone, false );
  assert.equal( active.slide.getAttribute( 'data-slide-id' ), 'e' );

  splide.destroy( true );
} );

/* ------------------------------------------------------------------ */
/* Scenario 3: pending animation + stale transitionend callback        */
/* ------------------------------------------------------------------ */

test( 'a late transitionend from the old generation cannot move the remounted instance', ( env ) => {
  const { splide, list } = mountPage( env, { ids: [ 'p0', 'p1', 'p2', 'p3' ], options: { speed: 400 } } );

  // Settle on the last slide with real transition completions.
  for ( let i = 0; i < 3; i++ ) {
    splide.go( '>' );
    env.transitionEnd( list );
  }
  assert.equal( splide.index, 3 );

  // Start the end-crossing move and leave its transition unfinished.
  splide.options.speed = 400;
  splide.go( '>' );
  assert.equal( splide.state.is( splide.constructor.STATES.MOVING ), true, 'move pending' );
  assert.equal( splide.index, 0, 'looped destination is original 0' );

  env.setViewport( 400 ); // destroy mid-animation
  assert.equal( splide.state.is( splide.constructor.STATES.DESTROYED ), true );
  env.setViewport( 1280 ); // remount with identity restore (instant)

  assertRestoredIdentity( splide, 'p0', 'pending-cross remount' );
  assert.equal( splide.state.is( splide.constructor.STATES.IDLE ), true, 'new instance idle' );

  // The stale animation completion fires after remount.
  env.transitionEnd( list );
  env.fire( list, 'transitionend' );
  assert.equal( splide.index, 0, 'stale callback did not jump the new instance' );
  assert.equal( activeOriginalId( splide ), 'p0' );
  assert.equal( splide.state.is( splide.constructor.STATES.IDLE ), true );

  // The new instance still responds to input.
  splide.go( '>' );
  assert.equal( splide.index, 1 );
  splide.destroy( true );
} );

/* ------------------------------------------------------------------ */
/* Scenario 4: current slide deleted -> successor, then predecessor    */
/* ------------------------------------------------------------------ */

test( 'deleted current slide selects first remaining after the old position', ( env ) => {
  const { splide } = mountPage( env );
  splide.go( 3 );
  env.setViewport( 400 );

  const p3 = env.document.querySelector( '[data-slide-id="p3"]' );
  p3.remove();

  env.setViewport( 1280 );
  assertRestoredIdentity( splide, 'p4', 'delete current at ordinal 3' );
  assert.equal( activePaginationButton( splide ).getAttribute( 'aria-selected' ), 'true' );
  splide.destroy( true );
} );

test( 'deleting the last slide falls back to the previous remaining slide', ( env ) => {
  const { splide } = mountPage( env );
  splide.go( 5 );
  env.setViewport( 400 );

  env.document.querySelector( '[data-slide-id="p5"]' ).remove();

  env.setViewport( 1280 );
  assertRestoredIdentity( splide, 'p4', 'delete last at ordinal 5' );
  splide.destroy( true );
} );

test( 'deleting the current and its successor skips to the next survivor', ( env ) => {
  const { splide } = mountPage( env );
  splide.go( 2 );
  env.setViewport( 400 );

  env.document.querySelector( '[data-slide-id="p2"]' ).remove();
  env.document.querySelector( '[data-slide-id="p3"]' ).remove();

  env.setViewport( 1280 );
  assertRestoredIdentity( splide, 'p4', 'delete p2+p3' );
  splide.destroy( true );
} );

test( 'reordering keeps following the same retained element', ( env ) => {
  const { splide } = mountPage( env );
  splide.go( 2 );
  const p2 = env.document.querySelector( '[data-slide-id="p2"]' );
  assert.equal( activeOriginalId( splide ), 'p2' );

  env.setViewport( 400 );

  // Reverse the original order while destroyed; p2 moves from ordinal 2 to 3.
  const list = env.document.querySelector( '.splide__list' );
  [ ...list.children ]
    .filter( el => el.classList && el.classList.contains( 'splide__slide' ) )
    .reverse()
    .forEach( el => list.appendChild( el ) );

  env.setViewport( 1280 );

  const slide = originalSlideAt( splide, splide.index );
  assert.equal( slide.slide, p2, 'the same element is followed after reorder' );
  assert.equal( slide.slide.getAttribute( 'data-slide-id' ), 'p2' );
  assert.equal( splide.index, 3, 'p2 now occupies ordinal 3 in the reversed order' );
  splide.destroy( true );
} );

test( 'focus recovers inside the successor when the focused slide is deleted', ( env ) => {
  const ids = [ 'p0', 'p1', 'p2', 'p3', 'p4', 'p5' ];
  const htmlWithLinks = slideHtml( ids, { links: true } );
  const { splide } = mountPage( env, { ids, html: htmlWithLinks } );

  splide.go( 3 );
  const link3 = env.document.querySelector( '[data-link="p3"]' );
  link3.focus();
  assert.equal( env.document.activeElement, link3 );

  env.setViewport( 400 );
  env.document.querySelector( '[data-slide-id="p3"]' ).remove();
  env.setViewport( 1280 );

  assertRestoredIdentity( splide, 'p4', 'focus-deletion cycle' );

  const active = env.document.activeElement;
  const focusedSlide = active.closest && active.closest( '.splide__slide' );
  assert.equal( focusedSlide, originalSlideAt( splide, splide.index ).slide,
    'focus lands within the resolved original slide' );
  assert.ok( ! focusedSlide.classList.contains( 'splide__slide--clone' ), 'never focus a clone' );

  splide.destroy( true );
} );

test( 'an empty list mounts without crashing and never starts autoplay', async ( env ) => {
  const { splide } = mountPage( env, { options: { autoplay: true, interval: 40 } } );
  assert.equal( splide.length, 6 );

  splide.go( 2 );
  env.setViewport( 400 );

  [ ...env.document.querySelectorAll( '.splide__list .splide__slide' ) ].forEach( el => el.remove() );

  let threw = null;
  try {
    env.setViewport( 1280 );
  } catch ( e ) { threw = e; }
  assert.ok( ! threw, `empty remount must not throw: ${ threw && threw.stack }` );

  assert.equal( splide.length, 0 );
  assert.equal( splide.Components.Autoplay.isPaused(), true, 'autoplay must stay paused with no slides' );

  await env.wait( 120 );
  assert.equal( splide.Components.Autoplay.isPaused(), true, 'autoplay still not running after wait' );
  splide.destroy( true );
} );

/* ------------------------------------------------------------------ */
/* Scenario 5: continuous breakpoint crossings                        */
/* ------------------------------------------------------------------ */

test( 'survives repeated breakpoint crossings with fresh moves in between', ( env ) => {
  const { splide } = mountPage( env );

  splide.go( 2 );
  env.setViewport( 400 );
  env.setViewport( 1280 );
  assertRestoredIdentity( splide, 'p2', 'crossing #1' );

  splide.go( 4 );
  assert.equal( activeOriginalId( splide ), 'p4' );
  env.setViewport( 400 );
  env.setViewport( 1280 );
  assertRestoredIdentity( splide, 'p4', 'crossing #2' );

  env.setViewport( 400 );
  env.setViewport( 1280 );
  assertRestoredIdentity( splide, 'p4', 'crossing #3 without move' );

  // Delete the active slide during another cycle.
  env.setViewport( 400 );
  env.document.querySelector( '[data-slide-id="p4"]' ).remove();
  env.setViewport( 1280 );
  assertRestoredIdentity( splide, 'p5', 'crossing #4 with deletion of p4' );

  splide.destroy( true );
} );

/* ------------------------------------------------------------------ */
/* Scenario 6: reduced motion                                          */
/* ------------------------------------------------------------------ */

test( 'reduced-motion applies instant motion and pauses autoplay while preserving identity', ( env ) => {
  const rmEnv = createEnv( { reducedMotion: true, width: 1280 } );
  try {
    const { splide } = mountPage( rmEnv, {
      env: rmEnv,
      options: { speed: 400, autoplay: true, interval: 50, pauseOnFocus: false, pauseOnHover: false },
    } );

    // The reduced-motion entry merges speed:0 and autoplay:'pause'.
    assert.equal( splide.options.speed, 0, 'reduced motion forces speed 0' );
    assert.equal( splide.Components.Autoplay.isPaused(), true, 'reduced motion pauses autoplay' );

    splide.go( 4 );
    assert.equal( splide.state.is( splide.constructor.STATES.IDLE ), true, 'instant move completes synchronously' );
    assert.equal( activeOriginalId( splide ), 'p4' );

    rmEnv.setViewport( 400 );
    rmEnv.setViewport( 1280 );
    assertRestoredIdentity( splide, 'p4', 'reduced-motion breakpoint cycle' );
    assert.equal( splide.options.speed, 0, 'reduced speed still applied after remount' );

    splide.destroy( true );
  } finally {
    rmEnv.close();
  }
} );

/* ------------------------------------------------------------------ */
/* Scenario 7: drag unfinished across the breakpoint                   */
/* ------------------------------------------------------------------ */

test( 'an unfinished drag is torn down and the remounted slider is usable', async ( env ) => {
  const { splide, root, list } = mountPage( env, { options: { speed: 0 } } );
  splide.go( 2 );
  assert.equal( activeOriginalId( splide ), 'p2' );

  const track = root.querySelector( '.splide__track' );
  const p2 = env.document.querySelector( '[data-slide-id="p2"]' );

  // Begin a mouse drag and move enough to start dragging, but never release.
  env.mouse( p2, 'mousedown', 500 );
  env.mouse( env.w, 'mousemove', 520 );
  env.mouse( env.w, 'mousemove', 600 );

  const oldDrag = splide.Components.Drag;
  assert.equal( oldDrag.isDragging(), true, 'drag is in progress' );
  assert.equal( splide.state.is( splide.constructor.STATES.DRAGGING ), true, 'state DRAGGING' );

  env.setViewport( 400 ); // destroy while dragging
  assert.equal( splide.state.is( splide.constructor.STATES.DESTROYED ), true );
  env.setViewport( 1280 ); // remount

  assertRestoredIdentity( splide, 'p2', 'drag-interrupted cycle' );
  assert.notEqual( splide.Components.Drag, oldDrag, 'Drag component is recreated' );
  assert.notEqual( splide.Components.Drag.isDragging(), true, 'new drag starts idle' );
  assert.equal( splide.state.is( splide.constructor.STATES.IDLE ), true, 'new instance state IDLE' );

  // Stray pointer release/move from the old gesture must not move the new instance.
  env.mouse( env.w, 'mousemove', 900 );
  env.mouse( env.w, 'mouseup', 900 );
  assert.equal( splide.index, 2, 'stray drag events did not change position' );

  // Keyboard control works on the new instance (Splide ignores a second key
  // within the same tick, so let its next-tick re-enable elapse).
  env.key( root, 'ArrowRight' );
  assert.equal( splide.index, 3, 'keyboard ArrowRight advances after remount' );
  await env.wait( 10 );
  env.key( root, 'ArrowLeft' );
  assert.equal( splide.index, 2, 'keyboard ArrowLeft goes back' );

  splide.destroy( true );
} );

/* ------------------------------------------------------------------ */
/* Scenario 8: autoplay + pagination aria-current + keyboard focus     */
/* ------------------------------------------------------------------ */

test( 'autoplay, pagination aria-current and keyboard focus survive together', async ( env ) => {
  const ids = [ 'p0', 'p1', 'p2', 'p3', 'p4', 'p5' ];
  const { splide, root } = mountPage( env, {
    ids,
    options: {
      speed: 0,
      autoplay: true,
      interval: 60,
      pauseOnHover: false,
      pauseOnFocus: false,
      pagination: true,
      keyboard: true,
    },
    // Inject focusable links inside slides.
    html: slideHtml( ids, { links: true } ),
  } );

  // Autoplay advances on the freshly mounted slider.
  await env.wait( 220 );
  assert.ok( splide.index >= 1, `autoplay advanced initial mount (index=${ splide.index })` );
  assert.equal( splide.Components.Autoplay.isPaused(), false, 'autoplay running' );

  // Drive to p2 and put keyboard focus on the link inside p2.
  splide.go( 2 );
  const link2 = env.document.querySelector( '[data-link="p2"]' );
  link2.focus();
  assert.equal( env.document.activeElement, link2, 'focus on p2 link' );

  const dot2 = paginationButtons( splide )[ 2 ];
  assert.equal( dot2.getAttribute( 'aria-selected' ), 'true' );

  // Breakpoint cycle with focus inside the carousel.
  env.setViewport( 400 );
  env.setViewport( 1280 );

  assertRestoredIdentity( splide, 'p2', 'combined cycle' );
  assert.equal( env.document.activeElement, link2, 'keyboard focus returns to the same original slide link' );
  assert.ok( ! link2.closest( '.splide__clone' ), 'focus target is not a clone' );

  const activeDot = activePaginationButton( splide );
  assert.equal( activeDot, paginationButtons( splide )[ 2 ], 'dot 2 active after restore' );
  assert.equal( activeDot.getAttribute( 'aria-current' ), 'true', 'active dot has aria-current=true' );
  assert.equal( activeDot.getAttribute( 'aria-selected' ), 'true' );
  paginationButtons( splide ).forEach( ( b, i ) => {
    if ( i !== 2 ) assert.equal( b.getAttribute( 'aria-current' ), null, 'inactive dots lack aria-current' );
  } );

  // Keyboard interaction updates position and pagination together.
  env.key( root, 'ArrowRight' );
  assert.equal( splide.index, 3 );
  assert.equal( activePaginationButton( splide ), paginationButtons( splide )[ 3 ] );
  assert.equal( paginationButtons( splide )[ 3 ].getAttribute( 'aria-current' ), 'true' );

  // Autoplay was restarted by the remounted instance and keeps advancing.
  assert.equal( splide.Components.Autoplay.isPaused(), false, 'autoplay running after remount' );
  const indexBeforeWait = splide.index;
  await env.wait( 220 );
  assert.notEqual( splide.index, indexBeforeWait, 'autoplay advances the remounted slider' );

  splide.destroy( true );
} );

/* ------------------------------------------------------------------ */
/* Scenario 9: brand-new instance on the same root restores identity   */
/* ------------------------------------------------------------------ */

test( 'application-level destroy + new mount restores the same original slide', ( env ) => {
  const { splide: first, root } = mountPage( env );
  const S = loadSplide();

  first.go( 4 );
  assert.equal( activeOriginalId( first ), 'p4' );
  first.destroy( true ); // application tears the carousel down completely

  // DOM (original slides) stays in place; the product page remounts a new instance.
  const second = new S( root, { type: 'loop', speed: 0, pagination: true, keyboard: true } );
  second.mount();

  assert.equal( second.length, 6 );
  assertRestoredIdentity( second, 'p4', 'new-instance remount' );
  second.destroy( true );
} );

test( 'new-instance remount with the current slide deleted uses successor', ( env ) => {
  const { splide: first, root } = mountPage( env );
  const S = loadSplide();

  first.go( 1 );
  first.destroy( true );

  env.document.querySelector( '[data-slide-id="p1"]' ).remove();

  const second = new S( root, { type: 'loop', speed: 0, pagination: true } );
  second.mount();
  assertRestoredIdentity( second, 'p2', 'new-instance deletion fallback' );
  second.destroy( true );
} );

/* ------------------------------------------------------------------ */
/* Scenario 10: first mount with no history stays at the start         */
/* ------------------------------------------------------------------ */

test( 'a first-ever mount is not forced to a non-first slide', ( env ) => {
  const { splide } = mountPage( env );
  assert.equal( splide.index, 0 );
  assert.equal( activeOriginalId( splide ), 'p0' );
  splide.destroy( true );
} );

/* ------------------------------------------------------------------ */
/* Runner                                                              */
/* ------------------------------------------------------------------ */

async function main() {
  loadSplide();
  let passed = 0;
  const failures = [];

  for ( const t of tests ) {
    const env = createEnv();
    try {
      await t.fn( env );
      passed++;
      console.log( `PASS  ${ t.name }` );
    } catch ( e ) {
      failures.push( { name: t.name, error: e } );
      console.log( `FAIL  ${ t.name }\n      ${ ( e && e.stack || e ).split( '\n' ).slice( 0, 6 ).join( '\n      ' ) }` );
    } finally {
      env.close();
    }
  }

  console.log( `\n${ passed }/${ tests.length } scenarios passed (entry: ${ ENTRY })` );
  if ( failures.length ) {
    process.exitCode = 1;
  }
}

main().catch( ( e ) => {
  console.error( 'Runner crashed:', e );
  process.exit( 2 );
} );
