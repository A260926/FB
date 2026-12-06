import {
  attr as svgAttr
} from 'tiny-svg';

import {
  getBBox
} from '../../util/Elements.js';

/**
 * @typedef {import('../../model/Types.js').Connection} Connection
 *
 * @typedef {import('../outline/Outline.js').default} Outline
 *
 * @typedef {import('./CollapseProxy.js').default} CollapseProxy
 */

var DEFAULT_PRIORITY = 1000,
    OUTLINE_OFFSET = 5;

/**
 * Outline provider that sizes connection outlines from the visible proxy
 * geometry instead of the hidden real routing, so selection follows what is
 * actually drawn for a collapsed group.
 *
 * The provider is optional and only registers when the outline feature is
 * present.
 *
 * @param {Outline} [outline]
 * @param {CollapseProxy} collapseProxy
 */
export default function CollapseProxyOutline(outline, collapseProxy) {

  if (!outline) {
    return;
  }

  outline.registerProvider(DEFAULT_PRIORITY, {

    getOutline() {
      return null;
    },

    updateOutline(element, outlineNode) {

      if (!element.waypoints) {
        return false;
      }

      var display = collapseProxy.getDisplay(element);

      // non-proxied and hidden connections keep the default behavior
      if (!display || display.hidden) {
        return false;
      }

      var bbox = getBBox(display.waypoints);

      svgAttr(outlineNode, {
        x: bbox.x - OUTLINE_OFFSET,
        y: bbox.y - OUTLINE_OFFSET,
        width: bbox.width + OUTLINE_OFFSET * 2,
        height: bbox.height + OUTLINE_OFFSET * 2
      });

      return true;
    }
  });
}

CollapseProxyOutline.$inject = [ 'outline?', 'collapseProxy' ];
