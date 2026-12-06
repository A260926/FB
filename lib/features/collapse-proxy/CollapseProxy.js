import {
  forEach,
  uniqueBy
} from 'min-dash';

import {
  attr as svgAttr
} from 'tiny-svg';

import {
  query as domQuery
} from 'min-dom';

import {
  updateLine
} from '../../util/RenderUtil.js';

import {
  isConnection
} from '../../util/ModelUtil.js';

import {
  selfAndAllChildren
} from '../../util/Elements.js';

import {
  getCollapsedAncestor,
  getConnectionDisplay
} from './CollapseProxyUtil.js';

/**
 * @typedef {import('../../model/Types.js').Connection} Connection
 * @typedef {import('../../model/Types.js').Element} Element
 * @typedef {import('../../model/Types.js').Shape} Shape
 *
 * @typedef {import('../../core/EventBus.js').default} EventBus
 * @typedef {import('../../core/ElementRegistry.js').default} ElementRegistry
 *
 * @typedef {import('./CollapseProxyUtil.js').ConnectionDisplay} ConnectionDisplay
 */

var ENRICH_PRIORITY = 1500,

    // run after interaction-events (500), which rewrites the hit area from
    // the real waypoints, so the proxy geometry is what ends up on the hit
    SYNC_PRIORITY = 100;

/**
 * Display proxy for connections crossing collapsed group boundaries.
 *
 * The service keeps the canonical model untouched: connections keep their
 * real source and target, and their waypoints keep describing the real
 * routing. It derives a purely visual state for every connection:
 *
 * - connections with both ends hidden behind the same collapsed shape are
 *   not displayed;
 * - connections crossing a collapsed boundary are projected onto the
 *   boundary of the outermost visible collapsed ancestor of each endpoint;
 * - all other connections are displayed unchanged.
 *
 * Renderers, hit testing, labels, selection and hover markers consume the
 * derived state through this service instead of duplicating the logic.
 *
 * @param {EventBus} eventBus
 * @param {ElementRegistry} elementRegistry
 */
export default function CollapseProxy(eventBus, elementRegistry) {
  this._eventBus = eventBus;
  this._elementRegistry = elementRegistry;

  var self = this;

  // make sure every connection affected by a collapse, move or reconnect is
  // redrawn, even when the command that changed the group did not mark the
  // connection itself as dirty
  eventBus.on('elements.changed', ENRICH_PRIORITY, function(event) {
    var affected = self._collectAffectedConnections(event.elements);

    if (affected.length) {
      event.elements = uniqueBy('id', event.elements.concat(affected));
    }
  });

  // sync visibility, hit area and labels after the regular redraw
  eventBus.on([ 'connection.changed', 'connection.added' ], SYNC_PRIORITY, function(event) {
    self._syncConnection(event.element);
  });

  // interaction-events (re)creates the hit from the real waypoints; project
  // it again afterwards so a connection added while a group is already
  // collapsed gets a proxy hit as well
  eventBus.on(
    [ 'interactionEvents.createHit', 'interactionEvents.updateHit' ],
    SYNC_PRIORITY,
    function(event) {
      if (isConnection(event.element)) {
        self._syncHit(event.element);
      }
    }
  );

  eventBus.on([ 'shape.changed', 'shape.added' ], SYNC_PRIORITY, function(event) {
    var element = event.element;

    if (element.labelTarget && isConnection(element.labelTarget)) {
      self._syncLabel(element);
    }
  });
}

CollapseProxy.$inject = [ 'eventBus', 'elementRegistry' ];

/**
 * Return the visual display state of a connection, or `null` if the
 * connection is displayed without any proxying.
 *
 * @param {Connection} connection
 *
 * @return {ConnectionDisplay|null}
 */
CollapseProxy.prototype.getDisplay = function(connection) {
  return getConnectionDisplay(connection);
};

/**
 * Return the waypoints that should be used to draw the connection,
 * projected onto collapsed group boundaries where required.
 *
 * @param {Connection} connection
 *
 * @return {import('../../util/Types.js').Point[]}
 */
CollapseProxy.prototype.getWaypoints = function(connection) {
  var display = this.getDisplay(connection);

  return display ? display.waypoints : connection.waypoints;
};

/**
 * Return whether the connection is currently visible.
 *
 * @param {Connection} connection
 *
 * @return {boolean}
 */
CollapseProxy.prototype.isDisplayed = function(connection) {
  var display = this.getDisplay(connection);

  if (display && display.hidden) {
    return false;
  }

  return !connection.hidden;
};

/**
 * Return the visible proxy shape for the connection source, or `null` if
 * the real source is visible.
 *
 * @param {Connection} connection
 *
 * @return {Shape|null}
 */
CollapseProxy.prototype.getProxySource = function(connection) {
  var display = this.getDisplay(connection);

  return display ? display.source : null;
};

/**
 * Return the visible proxy shape for the connection target, or `null` if
 * the real target is visible.
 *
 * @return {Shape|null}
 */
CollapseProxy.prototype.getProxyTarget = function(connection) {
  var display = this.getDisplay(connection);

  return display ? display.target : null;
};

/**
 * Return the collapsed group currently hiding the given element, or `null`
 * if the element is visible.
 *
 * @param {Element} element
 *
 * @return {Shape|null}
 */
CollapseProxy.prototype.getCollapsedAncestor = function(element) {
  return getCollapsedAncestor(element);
};

/**
 * Collect every connection whose display may change when one of the given
 * elements changes.
 *
 * A connection crossing a collapsed boundary is usually parented on a common
 * ancestor (often the root), not inside the group, so containment alone is
 * not enough. Connections are therefore gathered through the incoming and
 * outgoing references of all changed shapes, including connections nested
 * arbitrarily deep inside collapsed groups.
 *
 * @param {Element[]} elements
 *
 * @return {Connection[]}
 */
CollapseProxy.prototype._collectAffectedConnections = function(elements) {
  var affected = new Map();

  var addConnection = function(connection) {
    affected.set(connection.id, connection);
  };

  forEach(elements, function(element) {

    if (isConnection(element)) {
      addConnection(element);
    }

    // structural descendants, including connections parented inside a group
    var closure = element.children ? selfAndAllChildren(element) : [ element ];

    forEach(closure, function(descendant) {

      if (isConnection(descendant)) {
        addConnection(descendant);

        return;
      }

      // external connections reference the shape but live elsewhere
      forEach(descendant.incoming, addConnection);
      forEach(descendant.outgoing, addConnection);
    });
  });

  return Array.from(affected.values());
};

/**
 * Keep the graphics of a connection in sync with its derived display state:
 * visibility, the interaction hit area and external labels.
 *
 * @param {Connection} connection
 */
CollapseProxy.prototype._syncConnection = function(connection) {
  var gfx = this._elementRegistry.getGraphics(connection);

  if (!gfx) {
    return;
  }

  var displayed = this.isDisplayed(connection);

  svgAttr(gfx, 'display', displayed ? 'block' : 'none');

  this._syncHit(connection);

  forEach(connection.labels, label => {
    this._syncLabel(label);
  });
};

/**
 * Rewrite the connection hit area to the visible proxy geometry so hovering
 * and clicking hit the visible line rather than the hidden real routing.
 *
 * @param {Connection} connection
 */
CollapseProxy.prototype._syncHit = function(connection) {

  if (!this.isDisplayed(connection)) {
    return;
  }

  var gfx = this._elementRegistry.getGraphics(connection);

  if (!gfx) {
    return;
  }

  var hit = domQuery('.djs-hit', gfx);

  if (hit) {
    updateLine(hit, this.getWaypoints(connection));
  }
};

/**
 * Keep an external label in sync with the display state of its connection.
 *
 * @param {Shape} label
 */
CollapseProxy.prototype._syncLabel = function(label) {
  var gfx = this._elementRegistry.getGraphics(label);

  if (!gfx) {
    return;
  }

  var labelTarget = label.labelTarget,
      hidden = label.hidden ||
        (isConnection(labelTarget) && !this.isDisplayed(labelTarget));

  svgAttr(gfx, 'display', hidden ? 'none' : 'block');
};
