import { Splide } from '../../../core/Splide/Splide';
import { init } from '../../../test';
import { IdentitySnapshot, resolveIdentityTarget } from '../Identity';


const IDS = [ 'p0', 'p1', 'p2', 'p3', 'p4', 'p5' ];

const HTML = `
  <section class="splide" id="identity-splide">
    <div class="splide__track">
      <ul class="splide__list">
        ${ IDS.map( id => `<li class="splide__slide" data-slide-id="${ id }">${ id }</li>` ).join( '' ) }
      </ul>
    </div>
  </section>
`;

function initIdentity( options: Record<string, unknown> = {} ): Splide {
  return init( { type: 'loop', speed: 0, pagination: true, ...options }, {
    html: HTML,
    id  : 'identity-splide',
  } ) as Splide;
}

function makeElements(): HTMLElement[] {
  return IDS.map( id => {
    const el = document.createElement( 'li' );
    el.setAttribute( 'data-slide-id', id );
    return el;
  } );
}

function snapshot( overrides: Partial<IdentitySnapshot> = {}, order: HTMLElement[] = makeElements() ): IdentitySnapshot {
  return {
    activeEl      : order[ 3 ],
    activeOrdinal : 3,
    order,
    focus         : null,
    ...overrides,
  };
}


describe( 'Identity / resolveIdentityTarget', () => {
  test( 'follows the same element when it is reordered', () => {
    const els = makeElements();
    const current = [ els[ 5 ], els[ 0 ], els[ 2 ], els[ 1 ], els[ 3 ], els[ 4 ] ];

    expect( resolveIdentityTarget( snapshot( { activeEl: els[ 2 ], activeOrdinal: 2, order: els }, els ), current ) )
      .toBe( els[ 2 ] );
  } );

  test( 'selects the first remaining element after the old position when the active is deleted', () => {
    const els = makeElements();
    const current = els.filter( el => el !== els[ 3 ] );

    expect( resolveIdentityTarget( snapshot( {}, els ), current ) ).toBe( els[ 4 ] );
  } );

  test( 'falls back to the previous element when the active was the last one', () => {
    const els = makeElements();
    const current = els.filter( el => el !== els[ 5 ] );

    expect( resolveIdentityTarget( snapshot( { activeEl: els[ 5 ], activeOrdinal: 5 }, els ), current ) )
      .toBe( els[ 4 ] );
  } );

  test( 'skips deleted successors to the next survivor', () => {
    const els = makeElements();
    const current = els.filter( el => el !== els[ 2 ] && el !== els[ 3 ] );

    expect( resolveIdentityTarget( snapshot( { activeEl: els[ 2 ], activeOrdinal: 2 }, els ), current ) )
      .toBe( els[ 4 ] );
  } );

  test( 'returns null for an empty list', () => {
    expect( resolveIdentityTarget( snapshot(), [] ) ).toBeNull();
  } );

  test( 'defaults to the first current slide without a snapshot', () => {
    const els = makeElements();
    expect( resolveIdentityTarget( undefined, els ) ).toBe( els[ 0 ] );
  } );
} );


describe( 'Identity / destroy and remount', () => {
  test( 'restores the same original slide after a soft destroy and mount', () => {
    const splide = initIdentity();

    splide.go( 3 );
    expect( splide.index ).toBe( 3 );
    expect( splide.Components.Slides.getAt( 3 ).slide.getAttribute( 'data-slide-id' ) ).toBe( 'p3' );

    splide.destroy( false );
    expect( splide.state.is( Splide.STATES.DESTROYED ) ).toBe( true );

    splide.mount();

    expect( splide.state.is( Splide.STATES.IDLE ) ).toBe( true );
    expect( splide.index ).toBe( 3 );

    const active = splide.Components.Slides.getAt( 3 );
    expect( active.isClone ).toBe( false );
    expect( active.slide.getAttribute( 'data-slide-id' ) ).toBe( 'p3' );

    const activeButton = splide.Components.Pagination.items[ 3 ].button;
    expect( activeButton.getAttribute( 'aria-selected' ) ).toBe( 'true' );
    expect( activeButton.getAttribute( 'aria-current' ) ).toBe( 'true' );

    splide.destroy( true );
  } );

  test( 'uses the successor when the current slide was removed between cycles', () => {
    const splide = initIdentity();

    splide.go( 3 );
    splide.destroy( false );

    document.querySelector( '[data-slide-id="p3"]' )?.remove();

    splide.mount();

    expect( splide.length ).toBe( 5 );
    expect( splide.index ).toBe( 3 );
    expect( splide.Components.Slides.getAt( 3 ).slide.getAttribute( 'data-slide-id' ) ).toBe( 'p4' );

    splide.destroy( true );
  } );

  test( 'restores identity for a brand new instance on the same root', () => {
    const first = initIdentity();
    const root = document.getElementById( 'identity-splide' ) as HTMLElement;

    first.go( 4 );
    expect( first.Components.Slides.getAt( 4 ).slide.getAttribute( 'data-slide-id' ) ).toBe( 'p4' );
    first.destroy( true );

    const second = new Splide( root, { type: 'loop', speed: 0, pagination: true } );
    second.mount();

    expect( second.index ).toBe( 4 );
    const active = second.Components.Slides.getAt( 4 );
    expect( active.isClone ).toBe( false );
    expect( active.slide.getAttribute( 'data-slide-id' ) ).toBe( 'p4' );

    second.destroy( true );
  } );

  test( 'does not start autoplay after an empty remount', () => {
    const splide = initIdentity( { autoplay: true, interval: 1000 } );

    splide.go( 2 );
    splide.destroy( false );

    document.querySelectorAll( '.splide__list .splide__slide' ).forEach( el => el.remove() );

    expect( () => splide.mount() ).not.toThrow();
    expect( splide.length ).toBe( 0 );
    expect( splide.Components.Autoplay.isPaused() ).toBe( true );

    splide.destroy( true );
  } );

  test( 'recovers focus inside the successor when the focused slide is deleted', () => {
    const htmlWithLinks = `
      <section class="splide" id="identity-focus">
        <div class="splide__track">
          <ul class="splide__list">
            ${ IDS.map( id => `<li class="splide__slide" data-slide-id="${ id }"><a href="#${ id }" data-link="${ id }">${ id }</a></li>` ).join( '' ) }
          </ul>
        </div>
      </section>
    `;
    const splide = init( { type: 'loop', speed: 0, pagination: true }, {
      html: htmlWithLinks,
      id  : 'identity-focus',
    } ) as Splide;

    splide.go( 3 );
    const link3 = document.querySelector( '[data-link="p3"]' ) as HTMLElement;
    link3.focus();
    expect( document.activeElement ).toBe( link3 );

    splide.destroy( false );
    document.querySelector( '[data-slide-id="p3"]' )?.remove();
    splide.mount();

    expect( splide.index ).toBe( 3 );
    const activeSlide = splide.Components.Slides.getAt( splide.index ).slide;
    expect( activeSlide.getAttribute( 'data-slide-id' ) ).toBe( 'p4' );

    const active = document.activeElement as HTMLElement;
    expect( active.closest( '.splide__slide' ) ).toBe( activeSlide );
    expect( active.closest( '.splide__clone' ) ).toBeNull();

    splide.destroy( true );
  } );
} );
