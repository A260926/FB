// @ts-nocheck

import {
  setTransform,
  setWidthHeight,
} from './util/util.js';

import {
  SPREAD_GUTTER,
  buildSpreadGroups,
  getGroupIndexForPage,
  getGroupPages,
  getPageSlot,
} from './spread-mode.js';

import Slide from './slide/slide.js';

/** @typedef {import('./photoswipe.js').default} PhotoSwipe */
/** @typedef {import('./slide/slide.js').default} Slide */
/** @typedef {import('./main-scroll.js').ItemHolder} ItemHolder */
/** @typedef {'single' | 'double'} SpreadMode */

/**
 * @typedef {Object} SpreadLayout
 * @prop {number[]} pages
 * @prop {Point[]} slots viewport rectangle of every page
 * @prop {Point[]} offsets holder offset of every page
 */

/**
 * @typedef {{ center: Point; relativeZoom: number }} Vision
 */

/**
 * Keeps track of the visible pages together with their own Slide objects
 * and maps actual page indexes to slide groups (spreads).
 *
 * All bookkeeping uses actual page indexes. A spread index is derived from
 * them and is never used as a Content index.
 */
class Spread {
  /**
   * @param {PhotoSwipe} pswp
   */
  constructor(pswp) {
    this.pswp = pswp;
    /** @type {SpreadMode} */
    this.mode = pswp.options.spreadMode || 'single';
    /** @type {number[][]} */
    this._groups = [];
    /** @type {number[]} */
    this._visible = [];
    /** @type {number[] | null} */
    this._pinnedContent = null;
  }

  /** @returns {SpreadMode} */
  getMode() {
    return this.mode;
  }

  /** @returns {boolean} */
  isInitialized() {
    return this._visible.length > 0;
  }

  /**
   * @param {number} pageIndex
   * @returns {number}
   */
  groupIndexForPage(pageIndex) {
    return getGroupIndexForPage(pageIndex, this.mode);
  }

  /** Rebuild the group list for the current amount of items. */
  buildGroups() {
    this._groups = buildSpreadGroups(this.pswp.getNumItems(), this.mode);
  }

  /**
   * @param {number} groupIndex
   * @returns {number[]}
   */
  getPagesAt(groupIndex) {
    return getGroupPages(this._groups, groupIndex);
  }

  /**
   * Group that contains the given page.
   *
   * @param {number} pageIndex
   * @returns {number[]}
   */
  getPagesContaining(pageIndex) {
    return this.getPagesAt(this.groupIndexForPage(pageIndex));
  }

  /**
   * The group the gallery currently sits on. It is anchored to currIndex,
   * which always points at the actual active page.
   *
   * @returns {number[]}
   */
  getActiveGroup() {
    return this.getPagesContaining(this.pswp.currIndex);
  }

  /**
   * @param {number} pageIndex
   */
  setActiveGroupForPage(pageIndex) {
    // The active group is always derived from currIndex, so keeping the
    // potential index in sync is all that is needed here.
    this.pswp.potentialIndex = pageIndex;
  }

  /**
   * @param {number} pageIndex
   * @returns {Slide | undefined}
   */
  getSlideForPage(pageIndex) {
    return this._findHolderForPage(pageIndex)?.slide;
  }

  /**
   * @private
   * @param {number} pageIndex
   * @returns {ItemHolder | undefined}
   */
  _findHolderForPage(pageIndex) {
    return this.pswp.mainScroll.itemHolders.find(
      holder => holder.slide && holder.slide.index === pageIndex
    );
  }

  /**
   * Lay out all pages of a group.
   *
   * Viewport sizes are derived from the current window size, independent of
   * the size of the visible slides, so a newly created slide can be measured.
   *
   * Existing slides are reused - only their geometry is changed.
   *
   * @param {number} [groupIndex] Override group (primarily for the first layout).
   * @returns {SpreadLayout}
   */
  layout(groupIndex) {
    const { pswp } = this;
    const viewport = pswp.viewportSize;
    const pages = groupIndex === undefined
      ? this.getActiveGroup()
      : this.getPagesAt(groupIndex);

    /** @type {Point[]} */
    const slots = [];
    /** @type {Point[]} */
    const offsets = [];

    if (this.mode !== 'double') {
      pages.forEach(() => {
        slots.push({ x: viewport.x, y: viewport.y });
        offsets.push({ x: 0, y: 0 });
      });
    } else if (pages.length > 1) {
      // Two pages split the width after subtracting the gutter.
      const slotWidth = (viewport.x - SPREAD_GUTTER) / 2;
      slots.push({ x: slotWidth, y: viewport.y });
      slots.push({ x: slotWidth, y: viewport.y });
      offsets.push({ x: 0, y: 0 });
      offsets.push({ x: slotWidth + SPREAD_GUTTER, y: 0 });
    } else {
      // A standalone cover or a leftover last page use the full viewport.
      slots.push({ x: viewport.x, y: viewport.y });
      offsets.push({ x: 0, y: 0 });
    }

    pages.forEach((pageIndex, slot) => {
      let holder = this._findHolderForPage(pageIndex);
      if (!holder) {
        holder = this._claimHolder(pages, slot);
      }
      if (!holder) {
        return;
      }

      let slide = holder.slide;
      if (slide && slide.index !== pageIndex) {
        if (pswp.currSlide === slide) {
          pswp.currSlide = undefined;
        }
        slide.destroy();
        slide = undefined;
        holder.slide = undefined;
      }

      if (!slide) {
        const itemData = pswp.getItemData(pageIndex);
        slide = new Slide(itemData, pageIndex, pswp);
        slide.setViewport(slots[slot], offsets[slot]);
        holder.slide = slide;
        if (pageIndex === pswp.currIndex) {
          pswp.currSlide = slide;
        }
        setWidthHeight(holder.el, slots[slot].x, slots[slot].y);
        setTransform(holder.el, offsets[slot].x, offsets[slot].y);
        slide.append(holder.el);
      } else {
        slide.setViewport(slots[slot], offsets[slot]);
        setWidthHeight(holder.el, slots[slot].x, slots[slot].y);
        setTransform(holder.el, offsets[slot].x, offsets[slot].y);
      }
    });

    return { pages, slots, offsets };
  }

  /**
   * Pick a holder to host a page of the target group.
   *
   * Empty holders are preferred. If there are none, a holder whose slide is
   * not part of the target group is recycled.
   *
   * @private
   * @param {number[]} pages
   * @param {number} preferredSlot
   * @returns {ItemHolder | undefined}
   */
  _claimHolder(pages, preferredSlot) {
    const { itemHolders } = this.pswp.mainScroll;
    const preferredIndex = preferredSlot === 1 ? 2 : 0;

    if (itemHolders[preferredIndex] && !itemHolders[preferredIndex].slide) {
      return itemHolders[preferredIndex];
    }

    const empty = itemHolders.find(holder => !holder.slide);
    if (empty) {
      return empty;
    }

    return itemHolders.find(holder => (
      holder.slide && !pages.includes(holder.slide.index)
    ));
  }

  /**
   * Destroy slides that are no longer part of the visible set and toggle
   * holder visibility. The active visible slide is never destroyed here.
   *
   * @private
   * @param {number[]} pages
   */
  _applyVisibility(pages) {
    const { pswp } = this;
    pswp.mainScroll.itemHolders.forEach((holder) => {
      const visible = Boolean(holder.slide && pages.includes(holder.slide.index));
      if (!visible && holder.slide) {
        if (holder.slide.isActive) {
          holder.slide.setIsActive(false);
        }
        if (pswp.currSlide === holder.slide) {
          pswp.currSlide = undefined;
        }
        holder.slide.destroy();
        holder.slide = undefined;
      }
      holder.el.style.display = visible ? 'block' : 'none';
      holder.el.setAttribute(
        'aria-hidden',
        (visible && holder.slide?.isActive) ? 'false' : 'true'
      );
    });
  }

  /**
   * Recalculate the geometry of every visible slide and restore its view.
   *
   * @private
   * @param {number[]} pages
   * @param {Map<number, Vision | null> | null} visions
   */
  _restoreLayout(pages, visions) {
    pages.forEach((pageIndex) => {
      const holder = this._findHolderForPage(pageIndex);
      if (!holder?.slide) {
        return;
      }
      const slide = holder.slide;
      if (visions && visions.has(pageIndex)) {
        slide._restoreVision(visions.get(pageIndex));
      } else if (slide.isActive) {
        slide._restoreVision(null);
      } else {
        // nearby / not previously visible: recompute its own fit
        slide.calculateSize();
        slide.currentResolution = 0;
        slide.zoomAndPanToInitial();
        slide.applyCurrentZoomPan();
        slide.updateContentSize();
      }
    });
  }

  /**
   * Capture the view of every slide currently in a holder.
   *
   * @private
   * @returns {Map<number, Vision | null>}
   */
  _captureVisions() {
    /** @type {Map<number, Vision | null>} */
    const visions = new Map();
    this.pswp.mainScroll.itemHolders.forEach((holder) => {
      if (holder.slide) {
        visions.set(holder.slide.index, holder.slide.getVision());
      }
    });
    return visions;
  }

  /**
   * Reset the main scroll to a neutral position. Spread navigation never
   * translates the whole carousel; visible pages live in their own holders.
   */
  resetScrollState() {
    const { mainScroll } = this.pswp;
    mainScroll.resetPosition();
    mainScroll.x = 0;
    if (this.pswp.container) {
      setTransform(this.pswp.container, 0);
    }
  }

  /** Initialize the spread once the PhotoSwipe viewport size is known. */
  init() {
    const { pswp } = this;
    const numItems = pswp.getNumItems();
    if (pswp.currIndex < 0 || pswp.currIndex >= numItems) {
      pswp.currIndex = 0;
    }

    this.buildGroups();
    this.setActiveGroupForPage(pswp.currIndex);
    this.resetScrollState();

    const { pages } = this.layout();
    this._visible = pages;
    this._applyVisibility(pages);
    this._restoreLayout(pages, null);
    this._syncActiveSlide();

    if (pswp.currSlide) {
      pswp.currSlide.applyCurrentZoomPan();
    }

    pswp.contentLoader.updateLazy(0, pswp.currIndex);
  }

  /**
   * Current a11y state: only the unique active page is exposed.
   */
  classifyAccessibility() {
    this.pswp.mainScroll.itemHolders.forEach((holder) => {
      if (holder.slide) {
        holder.el.setAttribute(
          'aria-hidden',
          holder.slide.isActive ? 'false' : 'true'
        );
      }
    });
  }

  /**
   * Make sure the actual active page is the only active Slide and that
   * currSlide points at it.
   *
   * @private
   */
  _syncActiveSlide() {
    const { pswp } = this;
    const activeHolder = this._findHolderForPage(pswp.currIndex);
    pswp.mainScroll.itemHolders.forEach((holder) => {
      if (holder.slide) {
        holder.slide.setIsActive(holder === activeHolder, true);
      }
    });
    pswp.currSlide = activeHolder?.slide;
    pswp.potentialIndex = pswp.currIndex;
    this.classifyAccessibility();
  }

  /**
   * @returns {number[]} copy of the currently visible actual page indexes
   */
  visiblePages() {
    return this.getActiveGroup().slice();
  }

  /**
   * Slot of the active page inside its group.
   *
   * @returns {number}
   */
  activeSlot() {
    return getPageSlot(this.getActiveGroup(), this.pswp.currIndex);
  }

  /**
   * Open the group that contains `pageIndex` and activate that page.
   *
   * @param {number} pageIndex
   * @returns {boolean}
   */
  goToPage(pageIndex) {
    const { pswp } = this;
    let index = Number(pageIndex);
    const numItems = pswp.getNumItems();
    if (!Number.isFinite(index) || numItems === 0) {
      return false;
    }
    index = Math.max(0, Math.min(Math.floor(index), numItems - 1));

    if (!this.isInitialized()) {
      pswp.currIndex = index;
      if (pswp.currSlide) {
        pswp.currSlide.index = index;
      }
      return true;
    }

    if (index === pswp.currIndex && this._visible.includes(index)) {
      return true;
    }

    const targetGroup = this.groupIndexForPage(index);
    const currentGroup = this.groupIndexForPage(pswp.currIndex);

    if (targetGroup === currentGroup) {
      // Same spread: only move the active page, never navigate.
      return this.setActivePage(index) !== undefined;
    }

    return this.goToGroup(targetGroup, undefined, index);
  }

  /**
   * Move by a number of spreads. Double mode never loops.
   *
   * @param {number} diff sign is used (one spread at a time)
   * @param {number} [velocityX]
   * @returns {boolean}
   */
  moveByGroups(diff, velocityX) {
    const { pswp } = this;
    if (!diff) {
      return false;
    }
    const current = this.groupIndexForPage(pswp.currIndex);
    const direction = diff > 0 ? 1 : -1;
    let target = current + direction;

    if (this.mode === 'double' || !pswp.canLoop()) {
      if (target < 0 || target >= this._groups.length) {
        return false;
      }
    } else {
      target = pswp.getLoopedIndex(target);
    }

    if (target === current) {
      return false;
    }

    return this.goToGroup(target, velocityX);
  }

  /**
   * @param {number} groupIndex
   * @param {number} [velocityX]
   * @param {number} [preferredPage]
   * @returns {boolean}
   */
  goToGroup(groupIndex, velocityX, preferredPage) {
    const { pswp } = this;
    if (groupIndex < 0 || groupIndex >= this._groups.length) {
      return false;
    }

    const currentGroup = this.groupIndexForPage(pswp.currIndex);
    if (groupIndex === currentGroup) {
      if (preferredPage !== undefined) {
        this.setActivePage(preferredPage);
      }
      return false;
    }

    const targetPages = this.getPagesAt(groupIndex);
    if (!targetPages || !targetPages.length) {
      return false;
    }

    let targetPage;
    if (preferredPage !== undefined && targetPages.includes(preferredPage)) {
      targetPage = preferredPage;
    } else {
      // Keep the active page in its slot when possible; a single page group
      // always selects its only page.
      const slot = this.activeSlot();
      targetPage = targetPages[Math.min(slot, targetPages.length - 1)];
    }

    const visions = this._captureVisions();
    const oldActiveSlide = pswp.currSlide;
    const previousVisible = this._visible;

    this.setActiveGroupForPage(targetPage);

    const { pages } = this.layout(groupIndex);
    this._visible = pages;
    this._applyVisibility(pages);
    this._restoreLayout(pages, visions);
    this.resetScrollState();

    const activeSlide = this._activatePage(targetPage);
    activeSlide?.appendHeavy();
    pswp.appendHeavy();

    pswp.contentLoader.updateLazy(0, targetPage);
    pswp.potentialIndex = targetPage;

    if (oldActiveSlide !== activeSlide) {
      pswp.dispatch('change');
    }
    this._dispatchSpreadChange(previousVisible);

    return true;
  }

  /**
   * @param {number} pageIndex
   * @returns {Slide | undefined}
   */
  _activatePage(pageIndex) {
    const { pswp } = this;
    const holder = this._findHolderForPage(pageIndex);
    const slide = holder?.slide;
    if (!slide) {
      return undefined;
    }

    pswp.mainScroll.itemHolders.forEach((itemHolder) => {
      if (!itemHolder.slide) {
        return;
      }
      const isActive = itemHolder === holder;
      itemHolder.slide.setIsActive(isActive, !isActive);
    });

    pswp.currIndex = pageIndex;
    pswp.potentialIndex = pageIndex;
    pswp.currSlide = slide;
    slide.applyCurrentZoomPan();
    this.classifyAccessibility();

    return slide;
  }

  /**
   * Activate an already visible page. The visible set and holder positions
   * do not change, so this never navigates.
   *
   * @param {number} pageIndex
   * @returns {Slide | undefined}
   */
  setActivePage(pageIndex) {
    const { pswp } = this;
    if (!this._visible.includes(pageIndex)) {
      return undefined;
    }
    if (pageIndex === pswp.currIndex) {
      return pswp.currSlide;
    }

    const newHolder = this._findHolderForPage(pageIndex);
    const newSlide = newHolder?.slide;
    if (!newHolder || !newSlide) {
      return undefined;
    }

    const oldSlide = pswp.currSlide;

    pswp.mainScroll.itemHolders.forEach((itemHolder) => {
      if (!itemHolder.slide) {
        return;
      }
      itemHolder.slide.setIsActive(itemHolder === newHolder, true);
    });

    pswp.currIndex = pageIndex;
    pswp.potentialIndex = pageIndex;
    pswp.currSlide = newSlide;
    newSlide.applyCurrentZoomPan();
    this.classifyAccessibility();

    pswp.contentLoader.updateLazy(0, pageIndex);

    if (oldSlide !== newSlide) {
      pswp.dispatch('change');
    }

    return newSlide;
  }

  /**
   * Switch between single and double spread mode.
   *
   * The two-page layout, the active page and content ownership are all
   * complete before any notification is dispatched.
   *
   * @param {SpreadMode} mode
   */
  setMode(mode) {
    if (mode !== 'single' && mode !== 'double') {
      throw new Error('setSpreadMode: mode must be "single" or "double"');
    }

    const { pswp } = this;
    const numItems = pswp.getNumItems();

    // Switching mode while opening (before the first layout) simply records
    // the mode; init() will build the matching layout.
    if (!this.isInitialized() || !pswp.viewportSize.x || numItems === 0) {
      pswp.options.spreadMode = mode;
      this.mode = mode;
      return;
    }

    if (mode === this.mode) {
      pswp.options.spreadMode = mode;
      return;
    }

    pswp.options.spreadMode = mode;
    const activeIndex = pswp.currIndex;
    const visions = this._captureVisions();
    const previousVisible = this._visible;
    const oldActiveSlide = pswp.currSlide;

    this.mode = mode;
    this.buildGroups();

    if (activeIndex < 0 || activeIndex >= numItems) {
      pswp.currIndex = 0;
    } else {
      pswp.currIndex = activeIndex;
    }

    this.setActiveGroupForPage(pswp.currIndex);

    const { pages } = this.layout();
    this._visible = pages;
    this._applyVisibility(pages);
    this._restoreLayout(pages, visions);
    this.resetScrollState();

    const activeSlide = this._activatePage(pswp.currIndex);

    pswp.contentLoader.updateLazy(0, pswp.currIndex);
    pswp.potentialIndex = pswp.currIndex;

    if (oldActiveSlide !== activeSlide) {
      pswp.dispatch('change');
    }
    this._dispatchSpreadChange(previousVisible);
  }

  /**
   * Re-layout after the PhotoSwipe viewport size changed.
   * Keeps every still visible slide (its own Slide, zoom-wrap and Content)
   * and preserves its view.
   */
  onViewportResize() {
    const { pswp } = this;
    if (!this.isInitialized()) {
      return;
    }

    const previousVisible = this._visible;
    const visions = this._captureVisions();

    this.buildGroups();
    if (pswp.currIndex >= pswp.getNumItems()) {
      pswp.currIndex = Math.max(0, pswp.getNumItems() - 1);
    }
    this.setActiveGroupForPage(pswp.currIndex);

    const { pages } = this.layout();
    this._visible = pages;
    this._applyVisibility(pages);
    this._restoreLayout(pages, visions);
    this.resetScrollState();
    this._syncActiveSlide();
    if (pswp.currSlide) {
      pswp.currSlide.applyCurrentZoomPan();
    }

    pswp.contentLoader.updateLazy(0, pswp.currIndex);

    this._dispatchSpreadChange(previousVisible);
  }

  /**
   * @private
   * @param {number[]} previousVisible
   */
  _dispatchSpreadChange(previousVisible) {
    const { pswp } = this;
    const current = this._visible;
    const changed = previousVisible.length !== current.length
      || previousVisible.some((page, index) => page !== current[index]);

    if (!changed) {
      return;
    }

    pswp.dispatch('spreadChange', {
      spreadMode: this.mode,
      visiblePages: current.slice(),
      pages: current.slice(),
      index: pswp.currIndex,
      currIndex: pswp.currIndex
    });
  }

  /**
   * Re-create the content of a page that is currently visible.
   *
   * @param {number} pageIndex
   */
  refreshPage(pageIndex) {
    const { pswp } = this;
    const holder = this._findHolderForPage(pageIndex);
    if (!holder || !holder.slide) {
      return;
    }

    const wasActive = holder.slide.index === pswp.currIndex;
    const vision = holder.slide.getVision();
    const viewportSize = { ...holder.slide.viewportSize };
    const viewportOffset = { ...holder.slide.viewportOffset };

    if (pswp.currSlide === holder.slide) {
      pswp.currSlide = undefined;
    }
    holder.slide.destroy();
    holder.slide = undefined;

    const slide = pswp.getOrCreateSlide(holder, pageIndex);
    slide.setViewport(viewportSize, viewportOffset);

    if (vision) {
      slide._restoreVision(vision);
    }
    if (wasActive) {
      holder.slide.setIsActive(true);
      pswp.currSlide = holder.slide;
    }
  }

  /**
   * Find the slide whose holder contains the given DOM element.
   *
   * @param {Node | null} target
   * @returns {Slide | undefined}
   */
  getSlideForTarget(target) {
    if (!(target instanceof Element)) {
      return undefined;
    }
    const holderEl = target.closest('.pswp__item');
    if (!holderEl) {
      return undefined;
    }
    const holder = this.pswp.mainScroll.itemHolders.find(
      item => item.el === holderEl
    );
    return holder?.slide;
  }
}

export default Spread;
