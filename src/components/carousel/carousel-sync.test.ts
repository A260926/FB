import '../../../dist/shoelace.js';
import { aTimeout, expect, fixture, html, waitUntil } from '@open-wc/testing';
import type SlCarousel from './carousel.js';
import type SlCarouselItem from '../carousel-item/carousel-item.js';

interface SyncEventRecord {
  key: string;
  source: SlCarousel;
}

const GROUP = 'test-group';

/** Builds a carousel whose original slides use the given ordered list of content keys. */
function carousel(keys: string[]) {
  return html`
    <sl-carousel sync-group="${GROUP}" style="width: 300px">
      ${keys.map(
        key => html`
          <sl-carousel-item slide-key="${key}" style="display: flex; align-items: center; justify-content: center">
            ${key}
          </sl-carousel-item>
        `
      )}
    </sl-carousel>
  `;
}

/** A pair of carousels sharing a group but ordering the same content differently. */
async function makePair(): Promise<[SlCarousel, SlCarousel]> {
  const box = await fixture(html`
    <div>
      <!-- big carousel: A B C -->
      ${carousel(['A', 'B', 'C'])}
      <!-- thumbnail carousel: C A B -->
      ${carousel(['C', 'A', 'B'])}
    </div>
  `);

  const [big, thumbs] = [...box.querySelectorAll('sl-carousel')] as SlCarousel[];
  await Promise.all([big.updateComplete, thumbs.updateComplete]);

  return [big, thumbs];
}

/** The original (non-clone) carousel items, since loop clones must not count as members. */
const slides = (el: SlCarousel): SlCarouselItem[] =>
  [...el.children].filter(
    child => child.tagName.toLowerCase() === 'sl-carousel-item' && !child.hasAttribute('data-clone')
  ) as SlCarouselItem[];

const keyOf = (el: SlCarousel): string | null => slides(el)[el.activeSlide]?.getAttribute('slide-key') ?? null;

const indexOfKey = (el: SlCarousel, key: string): number =>
  slides(el).findIndex(slide => slide.getAttribute('slide-key') === key);

const recordSyncEvents = (target: Element) => {
  const events: SyncEventRecord[] = [];
  target.addEventListener('sl-sync-change', event => {
    const detail = (event as CustomEvent<SyncEventRecord>).detail;
    events.push({ key: detail.key, source: detail.source });
  });
  return events;
};

/** Waits until the slide carrying `key` is the one geometrically aligned with the viewport. */
async function waitUntilKeyVisible(el: SlCarousel, key: string) {
  await waitUntil(
    () => {
      const slide = slides(el).find(item => item.getAttribute('slide-key') === key);
      if (!slide || !slide.classList.contains('--in-view')) {
        return false;
      }

      const slideRect = slide.getBoundingClientRect();
      const containerRect = el.scrollContainer.getBoundingClientRect();
      const vertical = el.orientation === 'vertical';

      return vertical
        ? Math.abs(slideRect.top - containerRect.top) < 2
        : Math.abs(slideRect.left - containerRect.left) < 2;
    },
    `carousel never settled on key ${key}`,
    { interval: 50, timeout: 4000 }
  );
}

describe('<sl-carousel> sync groups', () => {
  it('coordinates carousels with different slide orders through content keys, not indexes', async () => {
    const [big, thumbs] = await makePair();
    const events = recordSyncEvents(big.parentElement!);

    // The first member establishes the key from its current original slide (A).
    expect(keyOf(big)).to.equal('A');
    expect(keyOf(thumbs)).to.equal('A');
    expect(thumbs.activeSlide).to.equal(1); // A is at index 1 in the C/A/B ordering

    // The big carousel selects B, which lives at a different index in the thumbnail carousel.
    big.goToSlide(1, 'auto');
    await waitUntil(() => keyOf(thumbs) === 'B');

    expect(keyOf(big)).to.equal('B');
    expect(thumbs.activeSlide).to.equal(2); // B is the third slide in the C/A/B ordering
    await waitUntilKeyVisible(thumbs, 'B');

    // One real key change, announced once, on the initiator only.
    expect(events).to.have.lengthOf(1);
    expect(events[0].key).to.equal('B');
    expect(events[0].source).to.equal(big);
  });

  it('still emits sl-slide-change on followers but never re-interprets it as a group selection', async () => {
    const [big, thumbs] = await makePair();
    const groupEvents = recordSyncEvents(big.parentElement!);
    const followerSlideChanges: number[] = [];
    thumbs.addEventListener('sl-slide-change', event => {
      followerSlideChanges.push((event as CustomEvent<{ index: number }>).detail.index);
    });

    big.goToSlide(2, 'auto'); // C
    await waitUntilKeyVisible(thumbs, 'C');

    expect(followerSlideChanges).to.include(0); // C is index 0 for the thumbnail carousel
    expect(groupEvents.map(event => event.source)).to.deep.equal([big]);
  });

  it('does not emit a group event when navigating to the same key again', async () => {
    const [big, thumbs] = await makePair();
    const events = recordSyncEvents(big.parentElement!);

    big.goToSlide(1, 'auto'); // B
    await waitUntil(() => keyOf(thumbs) === 'B');

    // Repeating the same content through the full navigation path must not announce anything new.
    big.goToSlide(1, 'auto');
    big.goToSlide(1, 'smooth');
    await aTimeout(100);

    expect(events).to.have.lengthOf(1);
    expect(events[0].key).to.equal('B');
    expect(keyOf(thumbs)).to.equal('B');
  });

  it('accepts selections made through the keyboard', async () => {
    const [big, thumbs] = await makePair();
    const events = recordSyncEvents(big.parentElement!);

    big.scrollContainer.focus();
    big.scrollContainer.dispatchEvent(
      new KeyboardEvent('keydown', { key: 'ArrowRight', bubbles: true, cancelable: true })
    );

    await waitUntil(() => keyOf(thumbs) === 'B');
    expect(events).to.have.lengthOf(1);
    expect(events[0].source).to.equal(big);
  });

  it('keeps its position and flags syncMissing when it lacks the group key, then follows once the key is added', async () => {
    const [big, thumbs] = await makePair();

    // The thumbnail carousel only knows A and B. Removing C makes it reconcile to the group key A.
    thumbs.querySelector('[slide-key="C"]')?.remove();
    await thumbs.updateComplete;
    await aTimeout(50);
    expect(keyOf(thumbs)).to.equal('A');

    big.goToSlide(2, 'auto'); // C
    await waitUntilKeyVisible(big, 'C');
    await aTimeout(50);

    expect(thumbs.syncMissing).to.equal(true);
    expect(keyOf(thumbs)).to.equal('A'); // its own position is untouched while the key is missing
    expect(thumbs.activeSlide).to.equal(0);

    // Adding the missing content makes it follow the group instead of choosing another key.
    const added = document.createElement('sl-carousel-item');
    added.setAttribute('slide-key', 'C');
    added.textContent = 'C';
    thumbs.append(added);
    await thumbs.updateComplete;

    await waitUntil(() => !thumbs.syncMissing);
    await waitUntilKeyVisible(thumbs, 'C');
    expect(keyOf(thumbs)).to.equal('C');
  });

  it('retains the group key when the content disappears from every member until an explicit navigation', async () => {
    const [big, thumbs] = await makePair();
    const events = recordSyncEvents(big.parentElement!);

    big.goToSlide(2, 'auto'); // C
    await waitUntil(() => keyOf(thumbs) === 'C');

    // Remove C from both members: no member owns the key anymore.
    big.querySelector('[slide-key="C"]')?.remove();
    thumbs.querySelector('[slide-key="C"]')?.remove();
    await Promise.all([big.updateComplete, thumbs.updateComplete]);
    await aTimeout(50);

    expect(big.syncMissing).to.equal(true);
    expect(thumbs.syncMissing).to.equal(true);
    expect(events).to.have.lengthOf(1); // removing slides never proposes a key

    // An explicit navigation is required to establish a new shared key.
    big.goToSlide(0, 'auto'); // A (index 0 after C was removed)
    await waitUntil(() => keyOf(thumbs) === 'A');

    expect(events).to.have.lengthOf(2);
    expect(events[1].key).to.equal('A');
    expect(events[1].source).to.equal(big);
    expect(big.syncMissing).to.equal(false);
    expect(thumbs.syncMissing).to.equal(false);
  });

  it('preserves content identity when the original slides are reordered', async () => {
    const [big, thumbs] = await makePair();
    const events = recordSyncEvents(big.parentElement!);

    big.goToSlide(1, 'auto'); // B
    await waitUntil(() => keyOf(thumbs) === 'B');

    // Move A to the end of the big carousel. Its index changes, but the content identity survives.
    const slideA = big.querySelector('[slide-key="A"]')!;
    big.append(slideA);
    await big.updateComplete;

    await waitUntilKeyVisible(big, 'B');
    await waitUntilKeyVisible(thumbs, 'B');
    expect(keyOf(big)).to.equal('B'); // the same content is still the active one
    expect(keyOf(thumbs)).to.equal('B');
    expect(events).to.have.lengthOf(1); // reordering is not a navigation intent
  });

  it('ends on the newest key when smooth navigations interrupt each other, with no revert from stale callbacks', async () => {
    const [big, thumbs] = await makePair();
    const events = recordSyncEvents(big.parentElement!);

    // Big carousel starts a smooth scroll towards B...
    big.goToSlide(1, 'smooth');

    // ...and before it settles, the thumbnail carousel explicitly chooses C.
    await new Promise(resolve => requestAnimationFrame(resolve));
    thumbs.goToSlide(indexOfKey(thumbs, 'C'), 'smooth');

    await waitUntilKeyVisible(big, 'C');
    await waitUntilKeyVisible(thumbs, 'C');

    // Let every late scrollend / IntersectionObserver callback flush.
    await aTimeout(150);

    expect(keyOf(big)).to.equal('C');
    expect(keyOf(thumbs)).to.equal('C');
    expect(events.map(event => event.key)).to.deep.equal(['B', 'C']);
    expect(events.map(event => event.source)).to.deep.equal([big, thumbs]);
  });

  it('only proposes a selection from a native scroll once it has snapped and settled', async () => {
    const [big] = await makePair();
    const events = recordSyncEvents(big.parentElement!);

    const target = slides(big)[1]; // B
    const left =
      target.getBoundingClientRect().left -
      big.scrollContainer.getBoundingClientRect().left +
      big.scrollContainer.scrollLeft;
    big.scrollContainer.scrollTo({ left, behavior: 'auto' });

    // No group event may fire before the scroll has settled; afterwards the follower moves.
    await waitUntilKeyVisible(big, 'B');
    expect(events).to.have.lengthOf(1);
    expect(events[0].key).to.equal('B');
    expect(events[0].source).to.equal(big);

    await aTimeout(80);
    expect(events).to.have.lengthOf(1); // the settling callbacks do not propose a second time
  });

  it('coordinates loop carousels across the first/last boundary without feedback loops or extra events', async () => {
    const box = await fixture(html`
      <div>
        <sl-carousel loop sync-group="loop-group" style="width: 300px">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
        <sl-carousel loop sync-group="loop-group" style="width: 300px">
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const [big, thumbs] = [...box.querySelectorAll('sl-carousel')] as SlCarousel[];
    const events = recordSyncEvents(box);

    big.goToSlide(2, 'auto'); // C
    await waitUntilKeyVisible(thumbs, 'C');
    events.length = 0;

    // Wrap past the last slide: first a scroll to the clone, then the internal jump to original A.
    big.next();
    await waitUntilKeyVisible(big, 'A');
    await waitUntilKeyVisible(thumbs, 'A');
    await aTimeout(100);

    expect(keyOf(big)).to.equal('A');
    expect(big.activeSlide).to.equal(0); // settled on the original slide, not a clone
    expect(events).to.have.lengthOf(1); // the instant repositioning did not emit again
    expect(events[0].key).to.equal('A');
    expect(events[0].source).to.equal(big);

    // Going backwards from the first slide scrolls to a clone first, then the internal jump lands
    // on the original last slide. That teleport must not change the group key a second time.
    events.length = 0;
    big.previous();
    await waitUntilKeyVisible(big, 'C');
    await waitUntilKeyVisible(thumbs, 'C');
    await aTimeout(100);

    expect(big.activeSlide).to.equal(2); // original C, reached through its leading clone
    expect(keyOf(big)).to.equal('C');
    expect(keyOf(thumbs)).to.equal('C');
    expect(events).to.have.lengthOf(1);
    expect(events[0].key).to.equal('C');
    expect(events[0].source).to.equal(big);
  });

  it('mixes horizontal and vertical orientations', async () => {
    const box = await fixture(html`
      <div>
        <sl-carousel sync-group="orient-group" style="width: 300px">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
        </sl-carousel>
        <sl-carousel orientation="vertical" sync-group="orient-group" style="width: 300px; height: 120px">
          <sl-carousel-item slide-key="B" style="height: 120px">B</sl-carousel-item>
          <sl-carousel-item slide-key="A" style="height: 120px">A</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const [horizontal, vertical] = [...box.querySelectorAll('sl-carousel')] as SlCarousel[];

    horizontal.goToSlide(1, 'auto'); // B
    await waitUntilKeyVisible(vertical, 'B');

    expect(vertical.orientation).to.equal('vertical');
    expect(keyOf(vertical)).to.equal('B');
    expect(vertical.activeSlide).to.equal(0);
  });

  it('coordinates members living inside a ShadowRoot with members of the same ownerDocument', async () => {
    const host = document.createElement('div');
    document.body.append(host);
    const root = host.attachShadow({ mode: 'open' });
    root.innerHTML = `
      <sl-carousel sync-group="shadow-group" style="width: 300px">
        <sl-carousel-item slide-key="A">A</sl-carousel-item>
        <sl-carousel-item slide-key="B">B</sl-carousel-item>
      </sl-carousel>
    `;

    // Let the shadow member fully establish the group key before the document member joins.
    const inside = root.querySelector('sl-carousel')!;
    await inside.updateComplete;
    expect(keyOf(inside)).to.equal('A');

    const outside = document.createElement('sl-carousel') as SlCarousel;
    outside.setAttribute('sync-group', 'shadow-group');
    outside.style.width = '300px';
    outside.innerHTML = `
      <sl-carousel-item slide-key="B">B</sl-carousel-item>
      <sl-carousel-item slide-key="A">A</sl-carousel-item>
    `;
    document.body.append(outside);
    await outside.updateComplete;

    expect(inside.ownerDocument).to.equal(outside.ownerDocument);
    expect(keyOf(outside)).to.equal('A'); // the later member follows the established key

    inside.goToSlide(1, 'auto'); // B
    await waitUntilKeyVisible(outside, 'B');
    expect(outside.activeSlide).to.equal(0);

    host.remove();
    outside.remove();
  });

  it('unregisters a member when it leaves the group and lets it join another group', async () => {
    const [big, thumbs] = await makePair();

    // A second group established around the C key.
    const other = document.createElement('sl-carousel') as SlCarousel;
    other.setAttribute('sync-group', 'other-group');
    other.style.width = '300px';
    other.innerHTML = `
      <sl-carousel-item slide-key="C">C</sl-carousel-item>
      <sl-carousel-item slide-key="B">B</sl-carousel-item>
    `;
    document.body.append(other);
    await other.updateComplete;
    await aTimeout(50);

    big.goToSlide(2, 'auto'); // C
    await waitUntilKeyVisible(thumbs, 'C');

    // Move the thumbnail carousel to the other group: it follows the existing key C.
    thumbs.syncGroup = 'other-group';
    await thumbs.updateComplete;
    await waitUntilKeyVisible(thumbs, 'C');

    // Navigations in the old group no longer reach the moved carousel.
    big.goToSlide(0, 'auto'); // A
    await waitUntilKeyVisible(big, 'A');
    await aTimeout(80);
    expect(keyOf(thumbs)).to.equal('C');

    // And it now participates in the new group instead.
    other.goToSlide(1, 'auto'); // B
    await waitUntilKeyVisible(thumbs, 'B');
    expect(keyOf(thumbs)).to.equal('B');

    other.remove();
  });

  it('destroys an empty group on disconnect and rebuilds it from the first reconnected member', async () => {
    const [big, thumbs] = await makePair();

    big.goToSlide(2, 'auto'); // C
    await waitUntilKeyVisible(thumbs, 'C');

    // Disconnecting every member must leave no residual group state.
    big.remove();
    thumbs.remove();
    await aTimeout(50);

    // A brand new member with the same group name starts the group over on its own current key.
    const fresh = document.createElement('sl-carousel') as SlCarousel;
    fresh.setAttribute('sync-group', GROUP);
    fresh.style.width = '300px';
    fresh.innerHTML = `
      <sl-carousel-item slide-key="B">B</sl-carousel-item>
      <sl-carousel-item slide-key="A">A</sl-carousel-item>
    `;
    document.body.append(fresh);
    await fresh.updateComplete;
    await aTimeout(50);

    const late = document.createElement('sl-carousel') as SlCarousel;
    late.setAttribute('sync-group', GROUP);
    late.style.width = '300px';
    late.innerHTML = `
      <sl-carousel-item slide-key="A">A</sl-carousel-item>
      <sl-carousel-item slide-key="B">B</sl-carousel-item>
    `;
    document.body.append(late);
    await late.updateComplete;

    // The rebuilt group was established on B, so the late member follows B even though it starts on A.
    await waitUntilKeyVisible(late, 'B');
    expect(keyOf(fresh)).to.equal('B');
    expect(keyOf(late)).to.equal('B');

    fresh.remove();
    late.remove();
  });

  it('releases pending follows on disconnect and reconnects cleanly without stale callbacks', async () => {
    const [big, thumbs] = await makePair();
    const events = recordSyncEvents(big.parentElement!);

    big.goToSlide(1, 'smooth'); // B: the thumbnail carousel starts following
    thumbs.remove(); // disconnected while the follow scroll is still in flight
    await aTimeout(120);

    // The disconnected follower never announced a group selection.
    expect(events.every(event => event.source === big)).to.equal(true);

    // Reconnect: it rejoins the existing group and follows the current key from scratch.
    big.parentElement!.append(thumbs);
    await thumbs.updateComplete;
    await waitUntilKeyVisible(thumbs, 'B');
    expect(keyOf(thumbs)).to.equal('B');

    await aTimeout(100); // old scrollend/IO callbacks from the removed instance must not resurface
    expect(keyOf(big)).to.equal('B');
    expect(keyOf(thumbs)).to.equal('B');
    expect(events).to.have.lengthOf(1);
  });

  it('unregisters when the sync-group attribute is removed and re-registers when restored', async () => {
    const [big, thumbs] = await makePair();

    big.goToSlide(2, 'auto'); // C
    await waitUntilKeyVisible(thumbs, 'C');

    // Removing the attribute leaves the group without throwing (the property becomes null).
    thumbs.removeAttribute('sync-group');
    await thumbs.updateComplete;
    expect(thumbs.syncMissing).to.equal(false);

    big.goToSlide(0, 'auto'); // A
    await waitUntilKeyVisible(big, 'A');
    await aTimeout(60);
    expect(keyOf(thumbs)).to.equal('C'); // the left member keeps its own slide

    // Restoring the attribute rejoins and follows the existing group key.
    thumbs.setAttribute('sync-group', GROUP);
    await thumbs.updateComplete;
    await waitUntilKeyVisible(thumbs, 'A');
    expect(keyOf(thumbs)).to.equal('A');
  });

  it('does not move keyboard focus when following another member', async () => {
    const [big, thumbs] = await makePair();

    big.scrollContainer.focus();
    expect(document.activeElement).to.equal(big.scrollContainer);

    big.goToSlide(1, 'auto'); // B
    await waitUntilKeyVisible(thumbs, 'B');

    expect(document.activeElement).to.equal(big.scrollContainer);
    expect(thumbs.scrollContainer.matches(':focus')).to.equal(false);
  });

  it('ignores synchronization while autoplay is enabled or more than one slide is shown', async () => {
    const box = await fixture(html`
      <div>
        <sl-carousel sync-group="limited-group" style="width: 300px">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
        <sl-carousel autoplay autoplay-interval="10000" sync-group="limited-group" style="width: 300px">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
        <sl-carousel slides-per-page="2" sync-group="limited-group" style="width: 300px">
          <sl-carousel-item slide-key="A">A</sl-carousel-item>
          <sl-carousel-item slide-key="B">B</sl-carousel-item>
          <sl-carousel-item slide-key="C">C</sl-carousel-item>
        </sl-carousel>
      </div>
    `);
    const [eligible, autoplayCarousel, multiPage] = [...box.querySelectorAll('sl-carousel')] as SlCarousel[];
    await Promise.all([eligible.updateComplete, autoplayCarousel.updateComplete, multiPage.updateComplete]);

    eligible.goToSlide(2, 'auto'); // C
    await aTimeout(80);

    expect(autoplayCarousel.activeSlide).to.equal(0);
    expect(multiPage.activeSlide).to.equal(0);
    expect(autoplayCarousel.syncMissing).to.equal(false);

    // Becoming eligible again joins the existing group and follows its key.
    autoplayCarousel.autoplay = false;
    await autoplayCarousel.updateComplete;
    await waitUntilKeyVisible(autoplayCarousel, 'C');
    expect(keyOf(autoplayCarousel)).to.equal('C');
  });

  it('keeps the original behavior when sync-group is not set', async () => {
    const el = await fixture<SlCarousel>(html`
      <sl-carousel style="width: 300px">
        <sl-carousel-item slide-key="A">A</sl-carousel-item>
        <sl-carousel-item slide-key="B">B</sl-carousel-item>
      </sl-carousel>
    `);
    const syncEvents: Event[] = [];
    el.addEventListener('sl-sync-change', event => syncEvents.push(event));
    const slideChanges: number[] = [];
    el.addEventListener('sl-slide-change', event =>
      slideChanges.push((event as CustomEvent<{ index: number }>).detail.index)
    );

    el.goToSlide(1, 'auto');
    await waitUntilKeyVisible(el, 'B');

    expect(syncEvents).to.have.lengthOf(0);
    expect(slideChanges).to.deep.equal([1]);
    expect(el.syncMissing).to.equal(false);
  });
});
