/* eslint-disable no-await-in-loop */

const sleep = (ms) => new Promise(resolve => setTimeout(resolve, ms));

const PAGE_SIZES = [
  { width: 900, height: 1400 }, // portrait cover
  { width: 1200, height: 800 }, // landscape
  { width: 800, height: 1200 }, // portrait
  { width: 1300, height: 900 },
  { width: 1000, height: 1500 },
  { width: 1400, height: 700 },
  { width: 700, height: 1200 },
  { width: 1100, height: 850 },
];

/**
 * Build data source of local SVG pages. The last page is portrait so the
 * spread pairing is visible.
 *
 * @param {number} [count]
 */
function makePages(count = 8) {
  return Array.from({ length: count }, (_, index) => {
    const { width, height } = PAGE_SIZES[index % PAGE_SIZES.length];
    const fill = index % 2 ? '#16426e' : '#7a1f2b';
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}">`
      + `<rect width="100%" height="100%" fill="${fill}"/>`
      + `<text x="60" y="120" fill="#fff" font-size="90" font-family="sans-serif">Page ${index}</text>`
      + '</svg>';
    return {
      src: 'data:image/svg+xml,' + encodeURIComponent(svg),
      width,
      height,
      alt: `Page ${index}`
    };
  });
}

/**
 * @param {any} check
 * @param {any} options
 */
async function openGallery(check, options) {
  const { default: PhotoSwipe } = await import('../src/js/photoswipe.js');
  const pswp = new PhotoSwipe({
    dataSource: makePages(8),
    showAnimationDuration: 0,
    hideAnimationDuration: 0,
    zoomAnimationDuration: 0,
    escKey: false,
    arrowKeys: false,
    ...options
  });
  pswp.init();
  await sleep(120);
  return pswp;
}

/**
 * @param {any} check
 * @param {any} pagesData
 * @param {any} options
 */
async function openGalleryWithPages(check, pagesData, options) {
  const { default: PhotoSwipe } = await import('../src/js/photoswipe.js');
  const pswp = new PhotoSwipe({
    dataSource: pagesData,
    showAnimationDuration: 0,
    hideAnimationDuration: 0,
    zoomAnimationDuration: 0,
    escKey: false,
    arrowKeys: false,
    ...options
  });
  pswp.init();
  await sleep(120);
  return pswp;
}

/**
 * @param {any} check
 * @param {any} pswp
 */
function assertActiveOnly(check, pswp) {
  const active = pswp.mainScroll.itemHolders
    .filter(holder => holder.slide?.isActive);
  check(active.length === 1, 'exactly one active Slide');
  check(active[0]?.slide === pswp.currSlide, 'currSlide is the unique active Slide');
}

/**
 * @param {any} pswp
 * @param {number} pageIndex
 */
function holderFor(pswp, pageIndex) {
  return pswp.mainScroll.itemHolders.find(
    holder => holder.slide && holder.slide.index === pageIndex
  );
}

/**
 * Keep a transient state log for the event assertions.
 *
 * @param {any} pswp
 */
function recordEvents(pswp) {
  const log = {
    change: [],
    spreadChange: [],
    activeStates: []
  };

  pswp.on('change', () => {
    log.change.push(pswp.currIndex);
    log.activeStates.push({
      currIndex: pswp.currIndex,
      currSlideIndex: pswp.currSlide?.index,
      visiblePages: pswp.visiblePages(),
      activeCount: pswp.mainScroll.itemHolders
        .filter(holder => holder.slide?.isActive).length
    });
  });

  pswp.on('spreadChange', (event) => {
    log.spreadChange.push({
      spreadMode: event.spreadMode,
      visiblePages: event.visiblePages,
      actualVisible: pswp.visiblePages(),
      currIndex: pswp.currIndex,
      activeCount: pswp.mainScroll.itemHolders
        .filter(holder => holder.slide?.isActive).length
    });
  });

  return log;
}

/**
 * @param {any} check
 */
export async function run(check) {
  // ---------------------------------------------------------------------
  // Double spread: cover + pairs, actual page indexes everywhere.
  // ---------------------------------------------------------------------
  {
    const pswp = await openGallery(check, { spreadMode: 'double', index: 0, loop: false });

    check(pswp.getSpreadMode() === 'double', 'double mode active');
    check(pswp.currIndex === 0, 'cover is the actual active page');
    check(pswp.currSlide?.index === 0, 'currSlide is the cover Slide');
    check(JSON.stringify(pswp.visiblePages()) === '[0]', 'cover is a standalone page');
    check(pswp.currSlide?.holderElement?.getBoundingClientRect().width
      >= pswp.viewportSize.x - 1, 'cover uses the full viewport width');
    check(pswp.mainScroll.itemHolders.length === 3, 'three holders still exist');
    assertActiveOnly(check, pswp);

    pswp.next();
    await sleep(40);
    check(pswp.currIndex === 1, 'next from cover goes to actual page 1');
    check(JSON.stringify(pswp.visiblePages()) === '[1,2]', 'pair [1,2] is visible');
    check(pswp.currSlide?.index === 1, 'active page is 1 in first spread');

    const left = holderFor(pswp, 1);
    const right = holderFor(pswp, 2);
    check(Boolean(left && right), 'both spread pages have holders');
    check(left.slide !== right.slide, 'each page has its own Slide');
    check(left.slide.content !== right.slide.content, 'each page has its own Content');
    check(left.slide.container !== right.slide.container, 'each page has its own zoom wrap');

    const leftRect = left.el.getBoundingClientRect();
    const rightRect = right.el.getBoundingClientRect();
    check(Math.abs(leftRect.width - (pswp.viewportSize.x - 16) / 2) < 1, 'left page uses half width minus gutter');
    check(Math.abs(rightRect.width - (pswp.viewportSize.x - 16) / 2) < 1, 'right page uses half width minus gutter');
    check(rightRect.left - leftRect.right >= 15, 'pages are separated by the 16px gutter');
    check(Math.abs(leftRect.top - rightRect.top) < 1, 'pages share the top edge');

    // fit is computed per own rectangle
    check(left.slide.zoomLevels.fit <= 1 && right.slide.zoomLevels.fit <= 1, 'fit never magnifies');
    const leftImage = left.slide.content.element;
    const rightImage = right.slide.content.element;
    check(leftImage && rightImage, 'both images exist');
    check(leftImage.getBoundingClientRect().width <= leftRect.width + 1, 'left image fits its own rectangle');
    check(rightImage.getBoundingClientRect().width <= rightRect.width + 1, 'right image fits its own rectangle');

    // actual page 2 active: next shows [3,4] and keeps the right slot
    pswp.setActivePage(2);
    check(pswp.currIndex === 2, 'setActivePage activates actual page 2');
    check(pswp.currSlide?.index === 2, 'currSlide follows page 2');
    assertActiveOnly(check, pswp);
    pswp.next();
    await sleep(40);
    check(pswp.currIndex === 4, 'from page 2 next keeps the right slot (page 4)');
    check(JSON.stringify(pswp.visiblePages()) === '[3,4]', 'next shows pair [3,4]');
    pswp.prev();
    await sleep(40);
    check(pswp.currIndex === 2, 'from page 4 prev keeps the right slot (page 2)');
    check(JSON.stringify(pswp.visiblePages()) === '[1,2]', 'prev shows pair [1,2]');

    // left slot is preserved too
    pswp.setActivePage(1);
    pswp.next();
    await sleep(20);
    check(pswp.currIndex === 3, 'from left page 1 next keeps the left slot (page 3)');
    check(JSON.stringify(pswp.visiblePages()) === '[3,4]', 'left-slot next shows pair [3,4]');

    // visiblePages returns a copy
    const pagesCopy = pswp.visiblePages();
    pagesCopy.push(99);
    check(JSON.stringify(pswp.visiblePages()) === '[3,4]', 'visiblePages returns a copy');

    // goTo opens the containing group and activates it
    pswp.goTo(6);
    check(pswp.currIndex === 6, 'goTo activates actual page 6');
    check(JSON.stringify(pswp.visiblePages()) === '[5,6]', 'goTo shows the group with page 6');

    // last spread and the stop after it
    pswp.next();
    await sleep(40);
    check(JSON.stringify(pswp.visiblePages()) === '[7]', 'last page 7 is alone');
    check(pswp.currIndex === 7, 'last page is active');
    check(pswp.currSlide?.holderElement?.getBoundingClientRect().width
      >= pswp.viewportSize.x - 1, 'standalone last page uses the full viewport');
    pswp.next();
    await sleep(20);
    check(pswp.currIndex === 7, 'next stops after the last spread');
    pswp.goTo(0);
    pswp.prev();
    await sleep(20);
    check(pswp.currIndex === 0, 'prev stops before the cover (no loop in double mode)');

    pswp.destroy();
  }

  // ---------------------------------------------------------------------
  // setActivePage validation, no navigation inside a spread.
  // ---------------------------------------------------------------------
  {
    const pswp = await openGallery(check, { spreadMode: 'double', index: 1, loop: false });

    check(JSON.stringify(pswp.visiblePages()) === '[1,2]', 'starts on spread [1,2]');
    const beforeVisible = pswp.visiblePages();
    const leftHolderEl = holderFor(pswp, 1).el;
    const rightHolderEl = holderFor(pswp, 2).el;
    const leftSlide = holderFor(pswp, 1).slide;
    const rightSlide = holderFor(pswp, 2).slide;

    pswp.setActivePage(2);
    check(pswp.currIndex === 2, 'in-spread page switch changes currIndex');
    check(JSON.stringify(pswp.visiblePages()) === JSON.stringify(beforeVisible), 'visible set unchanged');
    check(holderFor(pswp, 1).slide === leftSlide, 'left Slide reused');
    check(holderFor(pswp, 2).slide === rightSlide, 'right Slide reused');
    check(holderFor(pswp, 1).el === leftHolderEl, 'left holder DOM reused');
    check(holderFor(pswp, 2).el === rightHolderEl, 'right holder DOM reused');
    check(leftSlide.container === leftSlide.content.element.parentNode, 'left content lives in its own zoom wrap');
    check(leftSlide.container.parentElement === holderFor(pswp, 1).el, 'left zoom wrap lives in the left holder');
    assertActiveOnly(check, pswp);

    // invalid indexes do not change state
    const stateIndex = pswp.currIndex;
    check(pswp.setActivePage(0) === false, 'cannot activate an invisible page');
    check(pswp.setActivePage(7) === false, 'cannot activate another invisible page');
    check(pswp.setActivePage(99) === false, 'out of range is rejected');
    check(pswp.setActivePage(1.5) === false, 'non-integer rejected');
    check(pswp.setActivePage('2') === false, 'string rejected');
    check(pswp.currIndex === stateIndex, 'invalid setActivePage leaves currIndex untouched');
    assertActiveOnly(check, pswp);

    // goTo a page inside the same spread does not navigate
    const holdersBefore = pswp.mainScroll.itemHolders.map(h => h.el);
    pswp.goTo(1);
    check(pswp.currIndex === 1, 'goTo same spread activates the page');
    check(JSON.stringify(pswp.visiblePages()) === '[1,2]', 'goTo same spread keeps the visible set');
    check(pswp.mainScroll.itemHolders.every((h, i) => h.el === holdersBefore[i]), 'no holders are rebuilt for an in-spread switch');

    pswp.destroy();
  }

  // ---------------------------------------------------------------------
  // Wheel, pinch-like zoomTo and public zoomTo target the right page.
  // ---------------------------------------------------------------------
  {
    const pswp = await openGallery(check, { spreadMode: 'double', index: 1, loop: false });
    pswp.setActivePage(2);

    const leftSlide = holderFor(pswp, 1).slide;
    const rightSlide = holderFor(pswp, 2).slide;
    const leftPanBefore = { x: leftSlide.pan.x, y: leftSlide.pan.y };
    const leftZoomBefore = leftSlide.currZoomLevel;
    const rightZoomBefore = rightSlide.currZoomLevel;

    const rightImage = rightSlide.content.element;
    check(Boolean(rightImage), 'right image exists for wheel');

    const wheelEvent = new WheelEvent('wheel', {
      bubbles: true,
      cancelable: true,
      ctrlKey: true,
      deltaY: -240,
      deltaMode: 0,
      clientX: rightImage.getBoundingClientRect().left + 20,
      clientY: rightImage.getBoundingClientRect().top + 20
    });
    rightImage.dispatchEvent(wheelEvent);
    check(rightSlide.currZoomLevel > rightZoomBefore, 'ctrl-wheel zooms the right page');
    check(leftSlide.currZoomLevel === leftZoomBefore, 'wheel over the right page does not zoom the left page');

    // public zoomTo acts on the active (right) page
    rightSlide.zoomTo(rightSlide.zoomLevels.secondary, undefined, 0);
    check(rightSlide.currZoomLevel > rightZoomBefore, 'zoomTo changes the right page');
    check(leftSlide.currZoomLevel === leftZoomBefore, 'zoomTo does not move the left page');

    // pinch gesture through a real pointer pair is hard in headless,
    // but the public path above and gesturing share _targetSlide;
    // check the gesture target resolution directly.
    const targetHolder = holderFor(pswp, 2).el;
    check(typeof pswp.gestures.getSlideForEvent === 'function', 'gesture target helper exists');
    const fakeEvent = { target: targetHolder.querySelector('.pswp__img') || targetHolder };
    check(pswp.gestures.getSlideForEvent(fakeEvent) === rightSlide, 'gesture on the right page resolves to the right Slide');

    // click on the right page makes it active without navigating
    const clickEvent = new MouseEvent('click', { bubbles: true, cancelable: true });
    rightImage.dispatchEvent(clickEvent);
    check(pswp.currIndex === 2, 'click on the right page activates it');
    check(JSON.stringify(pswp.visiblePages()) === '[1,2]', 'click does not navigate');
    check(leftSlide.currZoomLevel === leftZoomBefore, 'click on the right page does not move the left page');
    assertActiveOnly(check, pswp);

    check(pswp.currIndex === 2, 'zoom interactions do not move the active page away');
    check(JSON.stringify(pswp.visiblePages()) === '[1,2]', 'zoom interactions do not navigate');

    pswp.destroy();
  }

  // ---------------------------------------------------------------------
  // Mode switch: DOM/Slide/Content identity + vision restore.
  // ---------------------------------------------------------------------
  {
    const pagesData = makePages(8);
    const pswp = await openGalleryWithPages(check, pagesData, { spreadMode: 'single', index: 2, loop: false });

    const singleSlide = pswp.currSlide;
    const singleContent = singleSlide.content;
    const singleContainer = singleSlide.container;
    const singleElement = singleContent.element;
    check(pswp.visiblePages().length === 1, 'single mode shows one page');

    // zoom in and remember the normalized center / relative zoom
    singleSlide.zoomTo(singleSlide.zoomLevels.secondary, undefined, 0);
    const visionBefore = singleSlide.getVision();
    check(visionBefore && visionBefore.relativeZoom > 1, 'captured zoomed vision');

    pswp.setSpreadMode('double');
    check(pswp.getSpreadMode() === 'double', 'mode switched to double');
    check(pswp.currIndex === 2, 'active page kept across mode switch');
    check(JSON.stringify(pswp.visiblePages()) === '[1,2]', 'double shows the group with page 2');

    const keptHolder = holderFor(pswp, 2);
    check(keptHolder && keptHolder.slide === singleSlide, 'active page reuses its Slide');
    check(pswp.currSlide === singleSlide, 'currSlide is the same object');
    check(singleSlide.content === singleContent, 'active page reuses its Content');
    check(singleSlide.container === singleContainer, 'active page reuses its zoom wrap DOM');
    check(singleContent.element === singleElement, 'active page reuses its image element');
    check(keptHolder.el === singleSlide.holderElement, 'active page keeps holder element');

    const visionAfter = singleSlide.getVision();
    check(Math.abs(visionAfter.relativeZoom - visionBefore.relativeZoom) < 1e-6, 'relative zoom preserved');
    check(Math.abs(visionAfter.center.x - visionBefore.center.x) < 6, 'normalized center x preserved');
    check(Math.abs(visionAfter.center.y - visionBefore.center.y) < 6, 'normalized center y preserved');

    // the other page appears without destroying the active page
    check(singleSlide.isActive === true, 'active page stays active');
    const neighbor = holderFor(pswp, 1);
    check(Boolean(neighbor && neighbor.slide), 'left page appeared');
    check(neighbor.slide.isActive === false, 'only one visible page is active');

    // switch back to single: active page survives, other page disappears
    const neighborSlide = neighbor.slide;
    pswp.setSpreadMode('single');
    check(pswp.getSpreadMode() === 'single', 'mode switched back to single');
    check(pswp.currIndex === 2, 'active page kept when returning to single');
    check(holderFor(pswp, 2).slide === singleSlide, 'active page still the same Slide after round trip');
    check(singleSlide.content === singleContent, 'active Content still the same');
    check(singleSlide.container === singleContainer, 'active zoom wrap still the same');
    check(!pswp.mainScroll.itemHolders.some(h => h.slide === neighborSlide), 'neighbor Slide destroyed when it disappears');
    check(JSON.stringify(pswp.visiblePages()) === '[2]', 'single mode shows one page again');
    assertActiveOnly(check, pswp);

    // the still-visible active page must never be re-created while a
    // neighbor appears and disappears
    pswp.setSpreadMode('double');
    check(holderFor(pswp, 2).slide === singleSlide, 'active Slide survives a second neighbor appearance');
    check(singleSlide.content === singleContent, 'active Content survives a second neighbor appearance');
    check(singleSlide.container === singleContainer, 'active zoom wrap survives a second neighbor appearance');
    check(singleSlide.data === pagesData[2], 'slide data unchanged');

    pswp.destroy();
  }

  // ---------------------------------------------------------------------
  // Resize preserves vision and object identity.
  // ---------------------------------------------------------------------
  {
    const pswp = await openGallery(check, { spreadMode: 'double', index: 2, loop: false });

    // force a zoomed state on the active right page
    pswp.currSlide.zoomTo(pswp.currSlide.zoomLevels.secondary, undefined, 0);
    const slide = pswp.currSlide;
    const content = slide.content;
    const container = slide.container;
    const element = content.element;
    const visionBefore = slide.getVision();

    // force a real geometry change (page width changes with the viewport)
    const oldWidth = pswp.viewportSize.x;
    const originalViewportFn = pswp.options.getViewportSizeFn;
    pswp.options.getViewportSizeFn = () => ({ x: oldWidth * 0.75, y: pswp.viewportSize.y });
    pswp.updateSize(true);
    pswp.options.getViewportSizeFn = originalViewportFn;

    check(Math.abs(pswp.viewportSize.x - oldWidth * 0.75) < 1, 'viewport size really changed');

    check(holderFor(pswp, 2).slide === slide, 'resize keeps active Slide');
    check(slide.content === content, 'resize keeps Content');
    check(slide.container === container, 'resize keeps zoom wrap');
    check(content.element === element, 'resize keeps image element');
    check(holderFor(pswp, 1)?.slide !== undefined, 'the other page stays visible across resize');

    const visionAfter = slide.getVision();
    check(Math.abs(visionAfter.relativeZoom - visionBefore.relativeZoom) < 0.02, 'resize keeps relative zoom');
    check(Math.abs(visionAfter.center.x - visionBefore.center.x) < 8, 'resize keeps normalized center x');
    check(Math.abs(visionAfter.center.y - visionBefore.center.y) < 8, 'resize keeps normalized center y');

    // shrink back and re-check
    pswp.options.getViewportSizeFn = () => ({ x: oldWidth, y: pswp.viewportSize.y });
    pswp.updateSize(true);
    pswp.options.getViewportSizeFn = originalViewportFn;
    check(holderFor(pswp, 2).slide === slide, 'second resize keeps active Slide');
    check(slide.content === content, 'second resize keeps Content');
    check(slide.container === container, 'second resize keeps zoom wrap');

    pswp.destroy();
  }

  // ---------------------------------------------------------------------
  // Preload interpreted by groups.
  // ---------------------------------------------------------------------
  {
    const pswp = await openGallery(check, {
      spreadMode: 'double', index: 3, loop: false, preload: [1, 1]
    });
    await sleep(60);
    check(JSON.stringify(pswp.visiblePages()) === '[3,4]', 'starts on spread [3,4]');

    const getContent = (index) => pswp.contentLoader.getContentByIndex(index);
    check(Boolean(getContent(1)), 'preloads actual page 1 of the previous spread [1,2]');
    check(Boolean(getContent(2)), 'preloads actual page 2 of the previous spread [1,2]');
    check(Boolean(getContent(5)), 'preloads actual page 5 of the next spread [5,6]');
    check(Boolean(getContent(6)), 'preloads actual page 6 of the next spread [5,6]');
    check(Boolean(getContent(3)) && Boolean(getContent(4)), 'visible pages are loaded');
    check(!getContent(0), 'cover is not preloaded with preload [1,1] from [3,4]');
    check(!getContent(7), 'last page is not preloaded with preload [1,1] from [3,4]');

    // same actual page has exactly one content object
    const contents3 = pswp.contentLoader._cachedItems.filter(item => item.index === 3);
    check(contents3.length === 1, 'one Content per actual page index');
    check(contents3[0] === pswp.currSlide.content, 'visible page content is the cached one');

    // visible page contents are not recycled by cache churn
    const visibleContentBefore = holderFor(pswp, 3).slide.content;
    const visibleContentBefore2 = holderFor(pswp, 4).slide.content;

    // pushing the cache beyond its limit must never evict a visible page
    for (let i = 0; i < 12; i++) {
      pswp.contentLoader.addToCache(
        pswp.createContentFromData({ src: 'data:image/svg+xml,' + encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"/>'), width: 10, height: 10 }, 100 + i)
      );
    }
    check(holderFor(pswp, 3).slide.content === visibleContentBefore, 'visible page 3 content is never evicted');
    check(holderFor(pswp, 4).slide.content === visibleContentBefore2, 'visible page 4 content is never evicted');
    check(pswp.contentLoader.getContentByIndex(3) === visibleContentBefore, 'cache still owns page 3 content');
    check(pswp.contentLoader.getContentByIndex(4) === visibleContentBefore2, 'cache still owns page 4 content');

    pswp.destroy();
  }

  // ---------------------------------------------------------------------
  // Events observe complete new state; change only on active page change;
  // spreadChange only when the visible set changes.
  // ---------------------------------------------------------------------
  {
    const pswp = await openGallery(check, { spreadMode: 'single', index: 2, loop: false });
    const log = recordEvents(pswp);

    pswp.setSpreadMode('double');
    check(log.spreadChange.length === 1, 'mode switch dispatches one spreadChange');
    check(JSON.stringify(log.spreadChange[0].visiblePages) === '[1,2]', 'spreadChange carries the full new visible set');
    check(log.spreadChange[0].currIndex === 2, 'spreadChange sees new currIndex');
    check(log.spreadChange[0].activeCount === 1, 'spreadChange sees one active slide');
    check(log.change.length === 0, 'mode switch alone does not emit change (same active page)');

    log.change.length = 0;
    log.spreadChange.length = 0;

    pswp.setActivePage(1);
    check(log.change.length === 1 && log.change[0] === 1, 'in-spread switch emits one change');
    check(log.spreadChange.length === 0, 'in-spread switch does not emit spreadChange');
    check(log.activeStates[0].visiblePages.length === 2, 'change listener sees both pages visible');
    check(log.activeStates[0].currSlideIndex === 1, 'change listener sees the new active Slide');

    log.change.length = 0;
    log.spreadChange.length = 0;
    pswp.next();
    check(log.spreadChange.length === 1, 'spread navigation emits spreadChange');
    check(log.change.length === 1, 'spread navigation emits one change');
    check(JSON.stringify(log.spreadChange[0].visiblePages) === '[3,4]', 'navigation spreadChange has the new group');
    check(log.spreadChange[0].currIndex === 3, 'spreadChange currency matches active page 3');
    check(log.activeStates[0].visiblePages.length === 2, 'change already sees the new group');

    pswp.destroy();
  }

  // ---------------------------------------------------------------------
  // Counter shows visible page range.
  // ---------------------------------------------------------------------
  {
    const pswp = await openGallery(check, { spreadMode: 'double', index: 1, loop: false });
    const counter = pswp.element.querySelector('.pswp__counter');
    check(Boolean(counter), 'counter element exists');
    const counterText = () => counter.innerText;
    check(counterText() === '2–3 / 8', 'counter shows the 1-based visible range');

    pswp.setActivePage(2);
    check(counterText() === '2–3 / 8', 'counter stays the range when the active page changes inside a spread');

    pswp.next();
    check(counterText() === '4–5 / 8', 'counter shows the next range');

    pswp.goTo(7);
    check(counterText() === '8 / 8', 'counter shows a single page for the standalone last page');

    pswp.goTo(0);
    check(counterText() === '1 / 8', 'counter shows a single page for the cover');

    // accessibility: only the unique active page is exposed
    check(pswp.mainScroll.itemHolders
      .filter(h => h.slide && h.el.getAttribute('aria-hidden') === 'false').length === 1,
    'only the active page is aria-hidden=false');

    pswp.destroy();
  }

  // ---------------------------------------------------------------------
  // Closing uses the active page own thumbnail and viewport coordinates.
  // ---------------------------------------------------------------------
  {
    // build a local gallery with real thumbnails to check close targeting
    const { default: PhotoSwipe } = await import('../src/js/photoswipe.js');
    const pages = makePages(8);
    const gallery = document.createElement('div');
    gallery.style.display = 'flex';
    pages.forEach((page, index) => {
      const link = document.createElement('a');
      link.href = page.src;
      // real dimensions so the slide is zoomable when parsed from DOM
      link.dataset.pswpWidth = String(page.width);
      link.dataset.pswpHeight = String(page.height);
      const img = document.createElement('img');
      const thumbSvg = `<svg xmlns="http://www.w3.org/2000/svg" width="60" height="90"><rect width="100%" height="100%" fill="${index % 2 ? '#16426e' : '#7a1f2b'}"/></svg>`;
      img.src = 'data:image/svg+xml,' + encodeURIComponent(thumbSvg);
      img.alt = page.alt;
      img.style.width = '60px';
      img.style.height = '90px';
      link.appendChild(img);
      gallery.appendChild(link);
      page.element = link;
    });
    document.body.appendChild(gallery);

    const pswp = new PhotoSwipe({
      dataSource: { gallery },
      children: gallery.querySelectorAll('a'),
      showAnimationDuration: 0,
      hideAnimationDuration: 0,
      zoomAnimationDuration: 0,
      escKey: false,
      arrowKeys: false,
      spreadMode: 'double',
      index: 1,
      loop: false
    });
    pswp.init();
    await sleep(120);
    pswp.setActivePage(2);

    const rightSlide = pswp.currSlide;
    check(rightSlide.index === 2, 'right page is active before closing');
    const rightThumb = pages[2].element.querySelector('img');
    const thumbRect = rightThumb.getBoundingClientRect();

    // zoom the right page, as the requirement asks
    rightSlide.zoomTo(rightSlide.zoomLevels.secondary, undefined, 0);
    check(rightSlide.currZoomLevel > rightSlide.zoomLevels.initial, 'right page zoomed before close');

    const opener = pswp.opener;
    // The closing transition targets the active page's own zoom wrap; its
    // holder carries the page offset so the pan lands on the right thumb.
    opener._setSlideTarget();
    check(opener._slideTarget === rightSlide.container, 'close animation targets the active right zoom wrap');
    check(pages[2].element === rightThumb.parentNode, 'thumbnail of the right page is the source');
    check(rightSlide.data.element === pages[2].element, 'close uses the right page data/thumb');

    // Emulate the closed state and verify the pan is computed in the right
    // page's own coordinates, not the left page's.
    const originalGetThumbBounds = pswp.getThumbBounds.bind(pswp);
    pswp.getThumbBounds = () => ({
      x: thumbRect.left, y: thumbRect.top, w: thumbRect.width
    });
    pswp._initialThumbBounds = undefined;
    opener._thumbBounds = pswp.getThumbBounds();
    opener._croppedZoom = false;
    opener._setClosedStateZoomPan(false);
    const expectedPanX = thumbRect.left - rightSlide.viewportOffset.x;
    const expectedPanY = thumbRect.top - rightSlide.viewportOffset.y;
    check(Math.abs(rightSlide.pan.x - expectedPanX) < 2, 'closed pan x uses the right page viewport offset');
    check(Math.abs(rightSlide.pan.y - expectedPanY) < 2, 'closed pan y uses the right page viewport offset');
    check(rightSlide.viewportOffset.x > 0, 'right page really has a nonzero viewport offset');
    pswp.getThumbBounds = originalGetThumbBounds;

    // The right page holder rect is at the right half: its viewport offset
    // must be used, not the left page's.
    const holderRect = rightSlide.holderElement.getBoundingClientRect();
    check(holderRect.left > pswp.viewportSize.x / 2 - 4, 'right holder sits at the right half');

    pswp.destroy();
    gallery.remove();
  }

  // ---------------------------------------------------------------------
  // Swipe gestures navigate between spreads in double mode.
  // ---------------------------------------------------------------------
  {
    const pswp = await openGallery(check, { spreadMode: 'double', index: 1, loop: false });
    const gestures = pswp.gestures;

    const swipe = (totalDx) => {
      const img = pswp.currSlide.content.element;
      const ev = (type, x) => ({
        type, pageX: x, pageY: 400, pointerId: 1, pointerType: 'touch',
        target: img, button: 0, preventDefault() {}
      });
      gestures.onPointerDown(ev('pointerdown', 600));
      gestures.dragAxis = 'x';
      gestures.isDragging = true;
      gestures._intervalTime = Date.now();
      gestures.startP1.x = 600;
      gestures.prevP1.x = 600;
      gestures.p1.x = 600;
      for (let i = 1; i <= 4; i++) {
        gestures.p1.x = 600 + (totalDx / 4) * i;
        gestures.drag.change();
        gestures.prevP1.x = gestures.p1.x;
      }
      gestures.onPointerUp(ev('pointerup', 600 + totalDx));
    };

    swipe(-220);
    await sleep(20);
    check(JSON.stringify(pswp.visiblePages()) === '[3,4]', 'swipe left advances one spread');
    check(pswp.currIndex === 3, 'swipe keeps the left slot in the new spread');

    swipe(220);
    await sleep(20);
    check(JSON.stringify(pswp.visiblePages()) === '[1,2]', 'swipe right goes back one spread');
    check(pswp.currIndex === 1, 'swipe back restores the left slot');

    // swipe from [1,2] to the standalone cover, then stop there
    swipe(220);
    await sleep(20);
    check(JSON.stringify(pswp.visiblePages()) === '[0]', 'swipe right reaches the cover');
    check(pswp.currIndex === 0, 'cover is active');
    swipe(220);
    await sleep(20);
    check(pswp.currIndex === 0, 'swipe right at the cover edge does nothing');

    pswp.destroy();
  }

  // ---------------------------------------------------------------------
  // Single mode regression: one page at a time, loop honored.
  // ---------------------------------------------------------------------
  {
    const pswp = await openGallery(check, { spreadMode: 'single', index: 2, loop: true });

    check(pswp.getSpreadMode() === 'single', 'single mode is the default behavior');
    check(pswp.currIndex === 2, 'single initial index');
    check(pswp.currSlide?.index === 2, 'single current Slide');
    check(pswp.visiblePages().length === 1, 'single visible page set has one entry');
    check(pswp.visiblePages()[0] === 2, 'single visible page is the active one');
    check(pswp.mainScroll.itemHolders.filter(h => h.slide?.isActive).length === 1, 'single has one active Slide');
    check(holderFor(pswp, 2).slide.content === pswp.contentLoader.getContentByIndex(2), 'single cache ownership');

    pswp.next();
    await sleep(20);
    check(pswp.currIndex === 3, 'single next advances one actual page');
    check(JSON.stringify(pswp.visiblePages()) === '[3]', 'single next visible page');
    pswp.prev();
    await sleep(20);
    check(pswp.currIndex === 2, 'single prev goes back');

    pswp.goTo(7);
    await sleep(20);
    check(pswp.currIndex === 7, 'single goTo last page');
    pswp.next();
    await sleep(20);
    check(pswp.currIndex === 0, 'single loop wraps the last page to the first');
    pswp.prev();
    await sleep(20);
    check(pswp.currIndex === 7, 'single loop wraps the first page to the last');

    // in single mode setActivePage only accepts the active page
    check(pswp.setActivePage(3) === false, 'single mode setActivePage rejects an invisible page');

    // mode round-trip keeps single navigation semantics
    pswp.goTo(2);
    pswp.setSpreadMode('double');
    check(JSON.stringify(pswp.visiblePages()) === '[1,2]', 'double group with page 2');
    pswp.setSpreadMode('single');
    check(JSON.stringify(pswp.visiblePages()) === '[2]', 'back to single shows page 2');
    pswp.next();
    check(pswp.currIndex === 3, 'single next still advances one page after mode round-trip');

    pswp.destroy();
  }
}
