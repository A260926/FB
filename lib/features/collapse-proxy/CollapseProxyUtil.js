import {
  getMid,
  getOrientation
} from '../../layout/LayoutUtil.js';

/**
 * @typedef {import('../../model/Types.js').Connection} Connection
 * @typedef {import('../../model/Types.js').Element} Element
 * @typedef {import('../../model/Types.js').Shape} Shape
 *
 * @typedef {import('../../util/Types.js').Point} Point
 * @typedef {import('../../util/Types.js').Rect} Rect
 *
 * @typedef { {
 *   waypoints: Point[];
 *   hidden: boolean;
 *   source: Shape|null;
 *   target: Shape|null;
 * } } ConnectionDisplay
 */

/**
 * Return the outermost collapsed shape that hides the given element, i.e.
 * the collapsed ancestor that is itself still visible on the canvas.
 *
 * When groups are nested and several ancestors are collapsed, only the
 * outermost collapsed group is visible: every collapsed shape below it is
 * hidden by that group. The walk therefore keeps climbing to the topmost
 * collapsed ancestor instead of stopping at the nearest one.
 *
 * A collapsed group is itself visible and is only hidden by a collapsed
 * group above it, so the walk starts at the element's parent.
 *
 * @param {Element} element
 *
 * @return {Shape|null}
 */
export function getCollapsedAncestor(element) {

  if (!element) {
    return null;
  }

  var collapsed = null,
      parent = element.parent;

  // climb to the outermost collapsed ancestor; inner collapsed groups are
  // hidden by the collapsed groups above them
  while (parent) {

    if (parent.collapsed) {
      collapsed = parent;
    }

    parent = parent.parent;
  }

  return collapsed;
}

/**
 * Return the point where the line from `inside` to `outside` crosses the
 * given rectangle bounds.
 *
 * The inside point is expected to lie within the rectangle. Fallbacks make
 * sure a point is always returned, even for degenerate input.
 *
 * @param {Rect} rect
 * @param {Point} inside
 * @param {Point} outside
 *
 * @return {Point}
 */
export function getBoundaryIntersection(rect, inside, outside) {

  var left = rect.x,
      right = rect.x + rect.width,
      top = rect.y,
      bottom = rect.y + rect.height;

  var dx = outside.x - inside.x,
      dy = outside.y - inside.y;

  var intersections = [];

  if (dx !== 0) {

    // left edge
    var tLeft = (left - inside.x) / dx;

    if (tLeft >= 0) {
      var yLeft = inside.y + tLeft * dy;

      if (yLeft >= top && yLeft <= bottom) {
        intersections.push({ t: tLeft, point: { x: left, y: yLeft } });
      }
    }

    // right edge
    var tRight = (right - inside.x) / dx;

    if (tRight >= 0) {
      var yRight = inside.y + tRight * dy;

      if (yRight >= top && yRight <= bottom) {
        intersections.push({ t: tRight, point: { x: right, y: yRight } });
      }
    }
  }

  if (dy !== 0) {

    // top edge
    var tTop = (top - inside.y) / dy;

    if (tTop >= 0) {
      var xTop = inside.x + tTop * dx;

      if (xTop >= left && xTop <= right) {
        intersections.push({ t: tTop, point: { x: xTop, y: top } });
      }
    }

    // bottom edge
    var tBottom = (bottom - inside.y) / dy;

    if (tBottom >= 0) {
      var xBottom = inside.x + tBottom * dx;

      if (xBottom >= left && xBottom <= right) {
        intersections.push({ t: tBottom, point: { x: xBottom, y: bottom } });
      }
    }
  }

  if (intersections.length) {
    intersections.sort(function(a, b) {
      return a.t - b.t;
    });

    return intersections[0].point;
  }

  // fallback: ray from the rectangle middle towards the outside point
  var mid = getMid(rect);

  if (mid.x !== outside.x || mid.y !== outside.y) {
    return getBoundaryIntersection(rect, mid, outside);
  }

  return mid;
}

/**
 * Compute the display state of a connection.
 *
 * A connection is hidden while both of its real endpoints are covered by the
 * same collapsed shape, i.e. the whole connection lives inside a collapsed
 * group. Connections crossing collapsed group boundaries remain visible and
 * are projected onto the boundary of the outermost visible collapsed
 * ancestor of each endpoint.
 *
 * Waypoints that describe the routing inside a collapsed group are removed
 * from the visual path; the first and last visible waypoints become the
 * boundary points. The real connection, its source/target references and its
 * waypoints are never modified.
 *
 * @param {Connection} connection
 *
 * @return {ConnectionDisplay|null} display state, or `null` if the
 * connection is displayed unchanged
 */
export function getConnectionDisplay(connection) {

  var waypoints = connection.waypoints,
      source = connection.source,
      target = connection.target;

  if (!waypoints || !waypoints.length || !source || !target) {
    return null;
  }

  var sourceAncestor = getCollapsedAncestor(source),
      targetAncestor = getCollapsedAncestor(target);

  // both ends are hidden behind the same collapsed shape:
  // the connection is fully enclosed and must not be displayed
  if (sourceAncestor && targetAncestor && sourceAncestor === targetAncestor) {
    return {
      waypoints: waypoints,
      hidden: true,
      source: sourceAncestor,
      target: targetAncestor
    };
  }

  if (!sourceAncestor && !targetAncestor) {
    return null;
  }

  var points = waypoints.map(getOriginal),
      displayWaypoints;

  if (sourceAncestor) {
    displayWaypoints = projectStart(points, sourceAncestor, targetAncestor);
    points = displayWaypoints;
  }

  if (targetAncestor) {
    displayWaypoints = projectEnd(points, targetAncestor);
  } else {
    displayWaypoints = points;
  }

  return {
    waypoints: displayWaypoints,
    hidden: false,
    source: sourceAncestor,
    target: targetAncestor
  };
}

/**
 * Project the start of the connection onto the source group boundary,
 * dropping the waypoints that are hidden inside the group.
 *
 * @param {Point[]} points
 * @param {Shape} sourceGroup
 * @param {Shape|null} targetGroup
 *
 * @return {Point[]}
 */
function projectStart(points, sourceGroup, targetGroup) {

  var anchor = points[0],
      reference = firstOutside(points, sourceGroup, 1);

  if (!reference) {
    reference = targetGroup ? getMid(targetGroup) : points[points.length - 1];
  }

  var boundary = getBoundaryIntersection(sourceGroup, anchor, reference);

  return [ boundary ].concat(points.slice(1).filter(function(point) {
    return !isInside(point, sourceGroup);
  }));
}

/**
 * Project the end of the connection onto the target group boundary,
 * dropping the waypoints that are hidden inside the group.
 *
 * @param {Point[]} points
 * @param {Shape} targetGroup
 *
 * @return {Point[]}
 */
function projectEnd(points, targetGroup) {

  var anchor = points[points.length - 1],
      reference = lastOutside(points, targetGroup, points.length - 2);

  if (!reference) {
    reference = points[0];
  }

  var boundary = getBoundaryIntersection(targetGroup, anchor, reference);

  return points.slice(0, -1).filter(function(point) {
    return !isInside(point, targetGroup);
  }).concat([ boundary ]);
}

/**
 * Return the first waypoint that lies outside the given rectangle.
 *
 * @param {Point[]} points
 * @param {Rect} rect
 * @param {number} startIndex
 *
 * @return {Point|null}
 */
function firstOutside(points, rect, startIndex) {

  for (var i = startIndex; i < points.length; i++) {
    if (!isInside(points[i], rect)) {
      return points[i];
    }
  }

  return null;
}

/**
 * Return the last waypoint that lies outside the given rectangle.
 *
 * @param {Point[]} points
 * @param {Rect} rect
 * @param {number} startIndex
 *
 * @return {Point|null}
 */
function lastOutside(points, rect, startIndex) {

  for (var i = startIndex; i >= 0; i--) {
    if (!isInside(points[i], rect)) {
      return points[i];
    }
  }

  return null;
}

/**
 * @param {Point} point
 * @param {Rect} rect
 *
 * @return {boolean}
 */
function isInside(point, rect) {
  return getOrientation(rect, point, 1) === 'intersect';
}

/**
 * @param {Point} point
 *
 * @return {Point}
 */
function getOriginal(point) {
  return point.original || point;
}
