/** @typedef {import('./photoswipe.js').default} PhotoSwipe */

/**
 * Handles scroll wheel.
 * Can pan and zoom current slide image.
 */
class ScrollWheel {
  /**
   * @param {PhotoSwipe} pswp
   */
  constructor(pswp) {
    this.pswp = pswp;
    pswp.events.add(pswp.element, 'wheel', /** @type EventListener */(this._onWheel.bind(this)));
  }

  /**
   * Target slide of a pointer/wheel event.
   * In a spread, events over another visible page act on that page,
   * otherwise they act on the active page.
   *
   * @private
   * @param {MouseEvent | WheelEvent} e
   * @returns {import('./slide/slide.js').default | undefined}
   */
  _getTargetSlide(e) {
    const spread = this.pswp.spread;
    if (spread && spread.isInitialized()) {
      const slide = spread.getSlideForTarget(e.target);
      if (slide) {
        return slide;
      }
    }
    return this.pswp.currSlide;
  }

  /**
   * @private
   * @param {WheelEvent} e
   */
  _onWheel(e) {
    e.preventDefault();
    let { deltaX, deltaY } = e;

    const slide = this._getTargetSlide(e);
    if (!slide) {
      return;
    }

    if (this.pswp.dispatch('wheel', { originalEvent: e }).defaultPrevented) {
      return;
    }

    if (e.ctrlKey || this.pswp.options.wheelToZoom) {
      // zoom
      if (slide.isZoomable()) {
        let zoomFactor = -deltaY;
        if (e.deltaMode === 1 /* DOM_DELTA_LINE */) {
          zoomFactor *= 0.05;
        } else {
          zoomFactor *= e.deltaMode ? 1 : 0.002;
        }
        zoomFactor = 2 ** zoomFactor;

        const destZoomLevel = slide.currZoomLevel * zoomFactor;
        slide.zoomTo(destZoomLevel, {
          x: e.clientX,
          y: e.clientY
        });
      }
    } else {
      // pan
      if (slide.isPannable()) {
        if (e.deltaMode === 1 /* DOM_DELTA_LINE */) {
          // 18 - average line height
          deltaX *= 18;
          deltaY *= 18;
        }

        slide.panTo(
          slide.pan.x - deltaX,
          slide.pan.y - deltaY
        );
      }
    }
  }
}

export default ScrollWheel;
