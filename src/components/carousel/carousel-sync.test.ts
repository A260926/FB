import '../../../dist/shoelace.js';
import { aTimeout, expect, fixture, fixtureCleanup, html, waitUntil } from '@open-wc/testing';
import { resetMouse, sendMouse } from '@web/test-runner-commands';
import type { SlSyncChangeEvent } from '../../events/events.js';
import type SlCarousel from './carousel.js';

interface QueuedIntersection {
  callback: IntersectionObserverCallback;
  entries: IntersectionObserverEntry[];
  observer: IntersectionObserver;
}

interface RecordedSyncEvent {
  key: string;
  source: SlCarousel;
  target: EventTarget | null;
}

describe('<sl-carousel> sync groups', () => {
  const OriginalIntersectionObserver = window.IntersectionObserver;
  let ioQueue: QueuedIntersection[] = [];

  // IntersectionObserver callbacks are queued instead of being delivered right away, so tests can control when
  // and in which order the carousel's stale callbacks are released.
  const flushIOCallbacks = () => {
    const pending = ioQueue.splice(0, ioQueue.length);
    for (const { callback, entries, observer } of pending) {
      callback.call(observer, entries, observer);
    }
  };

  beforeEach(() => {
    ioQueue = [];
    window.IntersectionObserver = class IntersectionObserverMock extends OriginalIntersectionObserver {
      constructor(callback: IntersectionObserverCallback, options?: IntersectionObserverInit) {
        super((entries, observer) => {
          ioQueue.push({ callback, entries, observer });
        }, options);
      }
    };
  });

  afterEach(async () => {
    await resetMouse();
    window.IntersectionObserver = OriginalIntersectionObserver;
    ioQueue = [];
    // Disconnects every fixture element, which unregisters their sync group memberships.
    fixtureCleanup();
  });

  /** Waits until the carousel's scroll position has been stable and no scroll is in flight. */
  const scrollIdle = async (carousel: SlCarousel) => {
    // Give rAF-initiated scrolls a chance to actually start
    await aTimeout(50);
    let left = -1;
    let top = -1;
    let stableReads = 0;
    await waitUntil(
      () => {
        const { scrollLeft, scrollTop } = carousel.scrollContainer;
        if (scrollLeft === left && scrollTop === top && !carousel.scrolling) {
          stableReads++;
        } else {
          stableReads = 0;
        }
        left = scrollLeft;
        top = scrollTop;
        return stableReads >= 2;
      },
      'carousel did not become idle',
      { timeout: 3000 }
    );
  };

  /** Waits for scrolling to finish and releases pending IntersectionObserver callbacks until nothing is left. */
  const settle = async (...carousels: SlCarousel[]) => {
    for (let round = 0; round < 10; round++) {
      await Promise.all(carousels.map(carousel => scrollIdle(carousel)));
      // Give the browser a chance to deliver IntersectionObserver notifications for the scroll that just ended.
      await aTimeout(100);
      if (ioQueue.length === 0) {
        break;
      }
      flushIOCallbacks();
      await Promise.all(carousels.map(carousel => carousel.updateComplete));
    }
    flushIOCallbacks();
    await Promise.all(carousels.map(carousel => carousel.updateComplete));
  };

  /** Returns the key of the original slide that is currently aligned with the scroll container. */
  const visibleKey = (carousel: SlCarousel): string | null => {
    const containerRect = carousel.scrollContainer.getBoundingClientRect();
    const isVertical = carousel.orientation === 'vertical';
    let visible: Element | undefined;
    let visibleDelta = Infinity;

    carousel.querySelectorAll('sl-carousel-item:not([data-clone])').forEach(slide => {
      const rect = slide.getBoundingClientRect();
      const delta = isVertical ? Math.abs(rect.top - containerRect.top) : Math.abs(rect.left - containerRect.left);
      if (delta < visibleDelta) {
        visibleDelta = delta;
        visible = slide;
      }
    });

    return visible ? visible.getAttribute('slide-key') : null;
  };

  /** Records sl-sync-change events bubbling up to the given element. */
  const recordSyncEvents = (element: Element | Document) => {
    const events: RecordedSyncEvent[] = [];
    element.addEventListener('sl-sync-change', event => {
      const { key, source } = (event as SlSyncChangeEvent).detail;
      events.push({ key, source, target: event.target });
    });
    return events;
  };

  /** A pair of synced carousels with different slide orders and mixed orientations. */
  const syncedPair = async (group: string) => {
    const wrapper = await fixture<HTMLElement>(html`
      <div>
        <sl-carousel id="big" sync-group="${group}" style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
        <sl-carousel id="thumbs" sync-group="${group}" orientation="vertical" style="width: 300px; height: 120px;">
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const big = wrapper.querySelector<SlCarousel>('#big')!;
    const thumbs = wrapper.querySelector<SlCarousel>('#thumbs')!;
    await Promise.all([big.updateComplete, thumbs.updateComplete]);
    await settle(big, thumbs);
    return { wrapper, big, thumbs };
  };

  it('syncs differently ordered carousels by content key instead of index', async () => {
    const { wrapper, big, thumbs } = await syncedPair('order-group');
    const events = recordSyncEvents(wrapper);
    let followerSlideChanges = 0;
    thumbs.addEventListener('sl-slide-change', () => {
      followerSlideChanges++;
    });

    // The first connected member establishes the group key, the later joiner follows it.
    expect(big.activeSlide).to.equal(0);
    expect(thumbs.activeSlide).to.equal(1);
    expect(visibleKey(big)).to.equal('A');
    expect(visibleKey(thumbs)).to.equal('A');
    expect(events).to.have.length(0);

    // Navigating the big carousel moves the thumbnails to their own matching key.
    big.goToSlide(1, 'auto');
    await settle(big, thumbs);

    expect(big.activeSlide).to.equal(1);
    expect(thumbs.activeSlide).to.equal(2);
    expect(visibleKey(big)).to.equal('B');
    expect(visibleKey(thumbs)).to.equal('B');
    expect(events).to.have.length(1);
    expect(events[0].key).to.equal('B');
    expect(events[0].source).to.equal(big);
    expect(events[0].target).to.equal(big);
    // The follower still emits regular slide change events.
    expect(followerSlideChanges).to.be.greaterThan(0);

    // Navigating the thumbnails moves the big carousel.
    thumbs.goToSlide(0, 'auto');
    await settle(big, thumbs);

    expect(thumbs.activeSlide).to.equal(0);
    expect(big.activeSlide).to.equal(2);
    expect(visibleKey(big)).to.equal('C');
    expect(visibleKey(thumbs)).to.equal('C');
    expect(events).to.have.length(2);
    expect(events[1].key).to.equal('C');
    expect(events[1].source).to.equal(thumbs);
    expect(events[1].target).to.equal(thumbs);

    // Navigating to the current key again is not a new group selection.
    thumbs.goToSlide(0, 'auto');
    await settle(big, thumbs);

    expect(events).to.have.length(2);
  });

  it('keeps the position of members missing the key until it is added, and survives removals', async () => {
    const wrapper = await fixture<HTMLElement>(html`
      <div>
        <sl-carousel id="big" sync-group="missing-group" style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
        <sl-carousel id="small" sync-group="missing-group" style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const big = wrapper.querySelector<SlCarousel>('#big')!;
    const small = wrapper.querySelector<SlCarousel>('#small')!;
    await Promise.all([big.updateComplete, small.updateComplete]);
    await settle(big, small);
    const events = recordSyncEvents(wrapper);

    big.goToSlide(1, 'auto');
    await settle(big, small);
    expect(small.activeSlide).to.equal(1);

    // The small carousel doesn't have the new key: it keeps its position and flags itself missing.
    big.goToSlide(2, 'auto');
    await settle(big, small);

    expect(small.syncMissing).to.equal(true);
    expect(small.activeSlide).to.equal(1);
    expect(visibleKey(small)).to.equal('B');
    expect(events.map(event => event.key)).to.deep.equal(['B', 'C']);

    // Adding the missing key makes the member follow it without proposing a key itself.
    const added = document.createElement('sl-carousel-item');
    added.setAttribute('slide-key', 'C');
    added.textContent = 'C';
    small.appendChild(added);
    await settle(big, small);

    expect(small.syncMissing).to.equal(false);
    expect(small.activeSlide).to.equal(2);
    expect(visibleKey(small)).to.equal('C');
    expect(events).to.have.length(2);

    // Reordering original slides keeps the content identity: the big carousel still shows 'C'.
    big.appendChild(big.querySelector('sl-carousel-item')!);
    await settle(big, small);

    expect(big.activeSlide).to.equal(1);
    expect(visibleKey(big)).to.equal('C');
    expect(events).to.have.length(2);

    // Removing the key from one member flags only that member.
    big.querySelector('[slide-key="C"]')!.remove();
    await settle(big, small);

    expect(big.syncMissing).to.equal(true);
    expect(small.syncMissing).to.equal(false);
    expect(events).to.have.length(2);

    // Removing it from every member retains the group key without picking a new one.
    small.querySelector('[slide-key="C"]')!.remove();
    await settle(big, small);

    expect(small.syncMissing).to.equal(true);
    expect(events).to.have.length(2);

    // Re-adding the key to one member proves the group key was retained: that member follows it again.
    const readded = document.createElement('sl-carousel-item');
    readded.setAttribute('slide-key', 'C');
    readded.textContent = 'C';
    big.appendChild(readded);
    await settle(big, small);

    expect(big.syncMissing).to.equal(false);
    expect(big.activeSlide).to.equal(2);
    expect(visibleKey(big)).to.equal('C');
    expect(small.syncMissing).to.equal(true);
    expect(events).to.have.length(2);

    // An explicit navigation proposes a new key that everyone follows again.
    big.goToSlide(0, 'auto');
    await settle(big, small);

    expect(events.map(event => event.key)).to.deep.equal(['B', 'C', 'B']);
    expect(events[2].source).to.equal(big);
    expect(big.syncMissing).to.equal(false);
    expect(small.syncMissing).to.equal(false);
    expect(small.activeSlide).to.equal(1);
    expect(visibleKey(small)).to.equal('B');
  });

  it('settles on the latest key when smooth navigations interrupt each other', async () => {
    const { wrapper, big, thumbs } = await syncedPair('interrupt-group');
    const events = recordSyncEvents(wrapper);

    // The big carousel starts scrolling smoothly towards 'B'...
    big.goToSlide(1, 'smooth');
    await aTimeout(80);
    // ...and the thumbnails select 'C' while that scroll is still in flight.
    thumbs.goToSlide(0, 'smooth');
    await settle(big, thumbs);

    expect(events.map(event => event.key)).to.deep.equal(['B', 'C']);
    expect(events[0].source).to.equal(big);
    expect(events[1].source).to.equal(thumbs);
    expect(big.activeSlide).to.equal(2);
    expect(thumbs.activeSlide).to.equal(0);
    expect(visibleKey(big)).to.equal('C');
    expect(visibleKey(thumbs)).to.equal('C');

    // Stale callbacks of the interrupted scroll to 'B' are released only now: they must not revert the key.
    big.scrollContainer.dispatchEvent(new Event('scrollend'));
    thumbs.scrollContainer.dispatchEvent(new Event('scrollend'));
    flushIOCallbacks();
    await settle(big, thumbs);

    expect(events).to.have.length(2);
    expect(big.activeSlide).to.equal(2);
    expect(thumbs.activeSlide).to.equal(0);
    expect(visibleKey(big)).to.equal('C');
    expect(visibleKey(thumbs)).to.equal('C');
  });

  it('syncs across loop boundaries without re-proposing during the internal jump', async () => {
    const wrapper = await fixture<HTMLElement>(html`
      <div>
        <sl-carousel id="big" sync-group="loop-group" loop style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
        <sl-carousel id="thumbs" sync-group="loop-group" loop style="width: 300px;">
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const big = wrapper.querySelector<SlCarousel>('#big')!;
    const thumbs = wrapper.querySelector<SlCarousel>('#thumbs')!;
    await Promise.all([big.updateComplete, thumbs.updateComplete]);
    await settle(big, thumbs);
    const events = recordSyncEvents(wrapper);

    expect(big.activeSlide).to.equal(0);
    expect(thumbs.activeSlide).to.equal(1);

    // Go to the last slide, then wrap around to the first one through the clone.
    big.goToSlide(2, 'auto');
    await settle(big, thumbs);
    expect(visibleKey(big)).to.equal('C');
    expect(thumbs.activeSlide).to.equal(0);

    big.next('auto');
    await settle(big, thumbs);

    expect(big.activeSlide).to.equal(0);
    expect(visibleKey(big)).to.equal('A');
    expect(thumbs.activeSlide).to.equal(1);
    expect(visibleKey(thumbs)).to.equal('A');
    // The instant jump from the clone back to the original didn't emit another group event.
    expect(events.map(event => event.key)).to.deep.equal(['C', 'A']);

    // Wrap backwards to the last slide.
    big.previous('auto');
    await settle(big, thumbs);

    expect(big.activeSlide).to.equal(2);
    expect(visibleKey(big)).to.equal('C');
    expect(thumbs.activeSlide).to.equal(0);
    expect(visibleKey(thumbs)).to.equal('C');
    expect(events.map(event => event.key)).to.deep.equal(['C', 'A', 'C']);
    expect(events[2].source).to.equal(big);
  });

  it('syncs members inside a shadow root with members outside of it', async () => {
    const outer = await fixture<SlCarousel>(html`
      <sl-carousel sync-group="shadow-group" style="width: 300px;">
        <sl-carousel-item slide-key="A">A</sl-carousel-item>
        <sl-carousel-item slide-key="B">B</sl-carousel-item>
      </sl-carousel>
    `);
    const host = await fixture<HTMLElement>(html`<div></div>`);
    const shadow = host.attachShadow({ mode: 'open' });
    shadow.innerHTML = `
      <sl-carousel sync-group="shadow-group" style="width: 300px;">
        <sl-carousel-item slide-key="B">B</sl-carousel-item>
        <sl-carousel-item slide-key="A">A</sl-carousel-item>
      </sl-carousel>
    `;
    const inner = shadow.querySelector<SlCarousel>('sl-carousel')!;
    await Promise.all([outer.updateComplete, inner.updateComplete]);
    await settle(outer, inner);

    // The composed event crosses the shadow boundary, so it can be observed on the document.
    const events = recordSyncEvents(document);

    // The shadow member followed the key established by the first member.
    expect(inner.activeSlide).to.equal(1);
    expect(visibleKey(inner)).to.equal('A');

    outer.goToSlide(1, 'auto');
    await settle(outer, inner);

    expect(inner.activeSlide).to.equal(0);
    expect(visibleKey(inner)).to.equal('B');

    inner.goToSlide(1, 'auto');
    await settle(outer, inner);

    expect(outer.activeSlide).to.equal(0);
    expect(visibleKey(outer)).to.equal('A');
    expect(events.map(event => event.key)).to.deep.equal(['B', 'A']);
    expect(events[0].source).to.equal(outer);
    expect(events[1].source).to.equal(inner);
  });

  it('moves members between groups when the sync group changes', async () => {
    const wrapper = await fixture<HTMLElement>(html`
      <div>
        <sl-carousel id="a1" sync-group="group-one" style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
        <sl-carousel id="a2" sync-group="group-one" style="width: 300px;">
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
        <sl-carousel id="b1" sync-group="group-two" style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const a1 = wrapper.querySelector<SlCarousel>('#a1')!;
    const a2 = wrapper.querySelector<SlCarousel>('#a2')!;
    const b1 = wrapper.querySelector<SlCarousel>('#b1')!;
    await Promise.all([a1.updateComplete, a2.updateComplete, b1.updateComplete]);
    await settle(a1, a2, b1);
    const events = recordSyncEvents(wrapper);

    a1.goToSlide(2, 'auto');
    b1.goToSlide(1, 'auto');
    await settle(a1, a2, b1);

    expect(a2.activeSlide).to.equal(0);
    expect(events.map(event => event.key)).to.deep.equal(['C', 'B']);

    // Moving a2 to the other group makes it follow that group's key.
    a2.syncGroup = 'group-two';
    await settle(a1, a2, b1);

    expect(a2.activeSlide).to.equal(2);
    expect(visibleKey(a2)).to.equal('B');
    expect(events).to.have.length(2);

    // The old group no longer affects the moved member.
    a1.goToSlide(0, 'auto');
    await settle(a1, a2, b1);

    expect(a2.activeSlide).to.equal(2);
    expect(visibleKey(a2)).to.equal('B');
    expect(events).to.have.length(3);

    // The new group does affect it.
    b1.goToSlide(0, 'auto');
    await settle(a1, a2, b1);

    expect(a2.activeSlide).to.equal(1);
    expect(visibleKey(a2)).to.equal('A');
    expect(events).to.have.length(4);
    expect(events[3].source).to.equal(b1);
  });

  it('unregisters members on disconnect and re-establishes empty groups', async () => {
    const wrapper = await fixture<HTMLElement>(html`
      <div>
        <sl-carousel id="first" sync-group="detach-group" style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
        <sl-carousel id="second" sync-group="detach-group" style="width: 300px;">
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const first = wrapper.querySelector<SlCarousel>('#first')!;
    const second = wrapper.querySelector<SlCarousel>('#second')!;
    await Promise.all([first.updateComplete, second.updateComplete]);
    await settle(first, second);
    const events = recordSyncEvents(wrapper);

    // Disconnect the follower while its smooth follow scroll is still unfinished.
    first.goToSlide(2, 'smooth');
    second.remove();
    await settle(first);

    // Stale callbacks of the disconnected member can't affect the group anymore.
    second.scrollContainer.dispatchEvent(new Event('scrollend'));
    flushIOCallbacks();
    first.goToSlide(0, 'auto');
    await settle(first);

    expect(events.map(event => event.key)).to.deep.equal(['C', 'A']);
    expect(second.activeSlide).to.equal(0);

    // Reconnecting makes the member follow the current key again.
    wrapper.appendChild(second);
    await settle(first, second);

    expect(second.activeSlide).to.equal(1);
    expect(visibleKey(second)).to.equal('A');
    expect(events).to.have.length(2);

    // Empty groups are destroyed: once every member is gone, the group key is forgotten.
    first.remove();
    second.remove();
    first.goToSlide(2, 'auto');
    wrapper.append(first, second);
    await settle(first, second);

    // The first member re-established the group from its current slide, the other one follows it.
    expect(first.activeSlide).to.equal(2);
    expect(second.activeSlide).to.equal(0);
    expect(visibleKey(first)).to.equal('C');
    expect(visibleKey(second)).to.equal('C');
    expect(events).to.have.length(2);
  });

  it('proposes the dragged slide only after the pointer is released', async () => {
    const wrapper = await fixture<HTMLElement>(html`
      <div>
        <sl-carousel id="big" sync-group="drag-group" mouse-dragging style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
        <sl-carousel id="thumbs" sync-group="drag-group" style="width: 300px;">
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const big = wrapper.querySelector<SlCarousel>('#big')!;
    const thumbs = wrapper.querySelector<SlCarousel>('#thumbs')!;
    await Promise.all([big.updateComplete, thumbs.updateComplete]);
    await settle(big, thumbs);
    const events = recordSyncEvents(wrapper);

    const rect = big.scrollContainer.getBoundingClientRect();
    const startX = Math.floor(rect.x + rect.width / 2);
    const startY = Math.floor(rect.y + rect.height / 2);

    await sendMouse({ type: 'move', position: [startX, startY] });
    await sendMouse({ type: 'down' });
    await sendMouse({ type: 'move', position: [startX - Math.round(rect.width * 0.75), startY] });

    // While the pointer is still down, no group selection has been proposed.
    expect(events).to.have.length(0);

    await sendMouse({ type: 'up' });

    // Releasing the pointer determined the snap target, which was proposed exactly once.
    expect(events).to.have.length(1);
    expect(events[0].key).to.equal('B');
    expect(events[0].source).to.equal(big);

    await settle(big, thumbs);

    expect(big.activeSlide).to.equal(1);
    expect(visibleKey(big)).to.equal('B');
    expect(thumbs.activeSlide).to.equal(2);
    expect(visibleKey(thumbs)).to.equal('B');
    expect(events).to.have.length(1);
  });

  it('keeps keyboard focus on the initiating carousel while followers move', async () => {
    const { wrapper, big, thumbs } = await syncedPair('focus-group');
    const events = recordSyncEvents(wrapper);

    big.scrollContainer.focus();
    expect(document.activeElement).to.equal(big);
    expect(big.shadowRoot!.activeElement).to.equal(big.scrollContainer);

    big.scrollContainer.dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowRight' }));
    await settle(big, thumbs);

    expect(events).to.have.length(1);
    expect(events[0].key).to.equal('B');
    expect(big.activeSlide).to.equal(1);
    expect(thumbs.activeSlide).to.equal(2);

    // The follower's movement didn't steal the keyboard focus.
    expect(document.activeElement).to.equal(big);
    expect(big.shadowRoot!.activeElement).to.equal(big.scrollContainer);
    expect(thumbs.shadowRoot!.activeElement).to.equal(null);
  });

  it('does not sync carousels without a sync group', async () => {
    const wrapper = await fixture<HTMLElement>(html`
      <div>
        <sl-carousel id="one" style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
        <sl-carousel id="two" style="width: 300px;">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const one = wrapper.querySelector<SlCarousel>('#one')!;
    const two = wrapper.querySelector<SlCarousel>('#two')!;
    await Promise.all([one.updateComplete, two.updateComplete]);
    await settle(one, two);
    const events = recordSyncEvents(wrapper);

    expect('syncGroup' in one).to.equal(true);
    expect(one.syncMissing).to.equal(false);

    one.goToSlide(1, 'auto');
    await settle(one, two);

    expect(one.activeSlide).to.equal(1);
    expect(two.activeSlide).to.equal(0);
    expect(events).to.have.length(0);
  });
});
