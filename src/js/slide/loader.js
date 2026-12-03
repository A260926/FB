import { getViewportSize, getPanAreaSize } from '../util/viewport-size.js';
import ZoomLevel from './zoom-level.js';

/** @typedef {import('./content.js').default} Content */
/** @typedef {import('./slide.js').default} Slide */
/** @typedef {import('./slide.js').SlideData} SlideData */
/** @typedef {import('../core/base.js').default} PhotoSwipeBase */
/** @typedef {import('../photoswipe.js').default} PhotoSwipe */

const MIN_SLIDES_TO_CACHE = 5;

/**
 * Lazy-load an image
 * This function is used both by Lightbox and PhotoSwipe core,
 * thus it can be called before dialog is opened.
 *
 * @param {SlideData} itemData Data about the slide
 * @param {PhotoSwipeBase} instance PhotoSwipe or PhotoSwipeLightbox instance
 * @param {number} index
 * @returns {Content} Image that is being decoded or false.
 */
export function lazyLoadData(itemData, instance, index) {
  const content = instance.createContentFromData(itemData, index);
  /** @type {ZoomLevel | undefined} */
  let zoomLevel;

  const { options } = instance;

  // We need to know dimensions of the image to preload it,
  // as it might use srcset, and we need to define sizes
  if (options) {
    zoomLevel = new ZoomLevel(options, itemData, -1);

    let viewportSize;
    if (instance.pswp) {
      viewportSize = instance.pswp.viewportSize;
    } else {
      viewportSize = getViewportSize(options, instance);
    }

    const panAreaSize = getPanAreaSize(options, viewportSize, itemData, index);
    zoomLevel.update(content.width, content.height, panAreaSize);
  }

  content.lazyLoad();

  if (zoomLevel) {
    content.setDisplayedSize(
      Math.ceil(content.width * zoomLevel.initial),
      Math.ceil(content.height * zoomLevel.initial)
    );
  }

  return content;
}


/**
 * Lazy-loads specific slide.
 * This function is used both by Lightbox and PhotoSwipe core,
 * thus it can be called before dialog is opened.
 *
 * By default, it loads image based on viewport size and initial zoom level.
 *
 * @param {number} index Slide index
 * @param {PhotoSwipeBase} instance PhotoSwipe or PhotoSwipeLightbox eventable instance
 * @returns {Content | undefined}
 */
export function lazyLoadSlide(index, instance) {
  const itemData = instance.getItemData(index);

  if (instance.dispatch('lazyLoadSlide', { index, itemData }).defaultPrevented) {
    return;
  }

  return lazyLoadData(itemData, instance, index);
}

class ContentLoader {
  /**
   * @param {PhotoSwipe} pswp
   */
  constructor(pswp) {
    this.pswp = pswp;
    // Total amount of cached images
    this.limit = Math.max(
      pswp.options.preload[0] + pswp.options.preload[1] + 1,
      MIN_SLIDES_TO_CACHE
    );
    /** @type {Content[]} */
    this._cachedItems = [];
  }

  /**
   * @param {number} [diff] Difference between slide indexes that was changed recently, or 0.
   * @param {number} [anchorIndex] Page index that preloading is anchored to
   * (the active page by default).
   */
  updateLazy(diff, anchorIndex) {
    const { pswp } = this;
    const spreadMode = pswp.getSpreadMode();
    const isDouble = spreadMode === 'double';

    if (pswp.dispatch('lazyLoad').defaultPrevented) {
      return;
    }

    // In double mode the anchor and the direction are based on spreads,
    // but every page index used below is an actual page index.
    if (pswp.spread) {
      pswp.spread._pinnedContent = isDouble ? pswp.visiblePages() : null;
    }

    const { preload } = pswp.options;
    const isForward = diff === undefined ? true : (diff >= 0);
    const baseIndex = anchorIndex === undefined ? pswp.currIndex : anchorIndex;
    const groups = isDouble && pswp.spread
      ? pswp.spread._groups
      : Array.from({ length: pswp.getNumItems() }, (_, index) => [index]);
    const baseGroupIndex = isDouble && pswp.spread
      ? pswp.spread.groupIndexForPage(baseIndex)
      : baseIndex;
    let i;

    // preload[1] - num groups to preload in forward direction
    for (i = 0; i <= preload[1]; i++) {
      this._loadGroupAt(groups, baseGroupIndex + (isForward ? i : (-i)));
    }

    // preload[0] - num groups to preload in backward direction
    for (i = 1; i <= preload[0]; i++) {
      this._loadGroupAt(groups, baseGroupIndex + (isForward ? (-i) : i));
    }
  }

  /**
   * @private
   * @param {number[][]} groups
   * @param {number} groupIndex
   */
  _loadGroupAt(groups, groupIndex) {
    const group = groups[groupIndex];
    if (!group) {
      return;
    }
    group.forEach(index => this.loadSlideByIndex(index));
  }

  /**
   * @param {number} initialIndex
   */
  loadSlideByIndex(initialIndex) {
    const index = this.pswp.getLoopedIndex(initialIndex);
    // try to get cached content
    let content = this.getContentByIndex(index);
    if (!content) {
      // no cached content, so try to load from scratch:
      content = lazyLoadSlide(index, this.pswp);
      // if content can be loaded, add it to cache:
      if (content) {
        this.addToCache(content);
      }
    }
  }

  /**
   * @param {Slide} slide
   * @returns {Content}
   */
  getContentBySlide(slide) {
    let content = this.getContentByIndex(slide.index);
    if (!content) {
      // create content if not found in cache
      content = this.pswp.createContentFromData(slide.data, slide.index);
      this.addToCache(content);
    }

    // assign slide to content
    content.setSlide(slide);

    return content;
  }

  /**
   * @param {Content} content
   */
  /**
   * Cache limit for the current mode. In double mode every preloaded group
   * may contain two actual pages.
   *
   * @private
   * @returns {number}
   */
  _cacheLimit() {
    const { preload } = this.pswp.options;
    const groups = this.pswp.getSpreadMode() === 'double'
      ? (preload[0] + preload[1] + 1) * 2
      : preload[0] + preload[1] + 1;
    return Math.max(groups, this.limit);
  }

  addToCache(content) {
    // move to the end of array
    this.removeByIndex(content.index);
    this._cachedItems.push(content);

    const protectedIndexes = this._protectedIndexes();
    const limit = this._cacheLimit();

    if (this._cachedItems.length > limit) {
      // Destroy the first content that's neither attached to a slide nor
      // one of the currently visible pages.
      const indexToRemove = this._cachedItems.findIndex((item) => {
        return !item.isAttached
          && !item.hasSlide
          && !protectedIndexes.includes(item.index);
      });
      if (indexToRemove !== -1) {
        const removedItem = this._cachedItems.splice(indexToRemove, 1)[0];
        removedItem.destroy();
      }
    }
  }

  /**
   * @private
   * @returns {number[]}
   */
  _protectedIndexes() {
    return [
      this.pswp.currIndex,
      ...(this.pswp.spread?._pinnedContent || []),
      ...(this.pswp.spread?.visiblePages() || [])
    ];
  }

  /**
   * Removes an image from cache, does not destroy() it, just removes.
   *
   * @param {number} index
   */
  removeByIndex(index) {
    const indexToRemove = this._cachedItems.findIndex(item => item.index === index);
    if (indexToRemove !== -1) {
      this._cachedItems.splice(indexToRemove, 1);
    }
  }

  /**
   * @param {number} index
   * @returns {Content | undefined}
   */
  getContentByIndex(index) {
    return this._cachedItems.find(content => content.index === index);
  }

  destroy() {
    this._cachedItems.forEach(content => content.destroy());
    this._cachedItems = [];
  }
}

export default ContentLoader;
