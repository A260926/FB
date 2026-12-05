/**!
 * Sortable
 * @author	RubaXa   <trash@rubaxa.org>
 * @author	owenm    <owen23355@gmail.com>
 * @license MIT
 */

import { version } from '../package.json';

import { IE11OrLess, Edge, FireFox, Safari, IOS, ChromeForAndroid } from './BrowserInfo.js';

import AnimationStateManager from './Animation.js';

import PluginManager from './PluginManager.js';

import dispatchEvent from './EventDispatcher.js';

import {
	on,
	off,
	closest,
	toggleClass,
	css,
	matrix,
	find,
	getWindowScrollingElement,
	getRect,
	isScrolledPast,
	getChild,
	lastChild,
	index,
	getRelativeScrollOffset,
	extend,
	throttle,
	scrollBy,
	clone,
	expando,
	getChildContainingRectFromElement,
	getParentOrHost
} from './utils.js';


let pluginEvent = function(eventName, sortable, { evt: originalEvent, ...data } = {}) {
	PluginManager.pluginEvent.bind(Sortable)(eventName, sortable, {
		dragEl,
		parentEl,
		ghostEl,
		rootEl,
		nextEl,
		lastDownEl,
		cloneEl,
		cloneHidden,
		dragStarted: moved,
		putSortable,
		activeSortable: Sortable.active,
		originalEvent,

		oldIndex,
		oldDraggableIndex,
		newIndex,
		newDraggableIndex,

		hideGhostForTarget: _hideGhostForTarget,
		unhideGhostForTarget: _unhideGhostForTarget,


		cloneNowHidden() {
			cloneHidden = true;
		},
		cloneNowShown() {
			cloneHidden = false;
		},

		dispatchSortableEvent(name) {
			_dispatchEvent({ sortable, name, originalEvent });
		},

		...data
	});
};

function _dispatchEvent(info) {
	// Virtual adapter mode: every internal event carries the stable entry key
	// identity (the engine's own emits also pass explicit key properties).
	if (virtualSession) {
		info = Object.assign({}, info);
		info.extraEventProperties = Object.assign({
			key: virtualSession.key,
			itemKey: virtualSession.key,
			oldKey: virtualSession.key,
			newKey: virtualSession.target
				? (virtualSession.target.beforeKey == null ? null : virtualSession.target.beforeKey)
				: null
		}, info.extraEventProperties);
	}

	dispatchEvent({
		putSortable,
		cloneEl,
		targetEl: dragEl,
		rootEl,
		oldIndex,
		oldDraggableIndex,
		newIndex,
		newDraggableIndex,
		...info
	});
}


let dragEl,
	parentEl,
	ghostEl,
	rootEl,
	nextEl,
	lastDownEl,

	cloneEl,
	cloneHidden,

	oldIndex,
	newIndex,
	oldDraggableIndex,
	newDraggableIndex,

	activeGroup,
	putSortable,

	awaitingDragStarted = false,
	ignoreNextClick = false,
	sortables = [],

	tapEvt,
	touchEvt,
	lastDx,
	lastDy,
	tapDistanceLeft,
	tapDistanceTop,

	moved,

	lastTarget,
	lastDirection,
	pastFirstInvertThresh = false,
	isCircumstantialInvert = false,

	targetMoveDistance,

	// For positioning ghost absolutely
	ghostRelativeParent,
	ghostRelativeParentInitialScroll = [], // (left, top)

	_silent = false,
	savedInputChecked = [];

	/** @const */
	const documentExists = typeof document !== 'undefined',

	PositionGhostAbsolutely = IOS,

	CSSFloatProperty = Edge || IE11OrLess ? 'cssFloat' : 'float',

	// This will not pass for IE9, because IE9 DnD only works on anchors
	supportDraggable = documentExists && !ChromeForAndroid && !IOS && ('draggable' in document.createElement('div')),

	supportCssPointerEvents = (function() {
		if (!documentExists) return;
		// false when <= IE11
		if (IE11OrLess) {
			return false;
		}
		let el = document.createElement('x');
		el.style.cssText = 'pointer-events:auto';
		return el.style.pointerEvents === 'auto';
	})(),

	_detectDirection = function(el, options) {
		let elCSS = css(el),
			elWidth = parseInt(elCSS.width)
				- parseInt(elCSS.paddingLeft)
				- parseInt(elCSS.paddingRight)
				- parseInt(elCSS.borderLeftWidth)
				- parseInt(elCSS.borderRightWidth),
			child1 = getChild(el, 0, options),
			child2 = getChild(el, 1, options),
			firstChildCSS = child1 && css(child1),
			secondChildCSS = child2 && css(child2),
			firstChildWidth = firstChildCSS && parseInt(firstChildCSS.marginLeft) + parseInt(firstChildCSS.marginRight) + getRect(child1).width,
			secondChildWidth = secondChildCSS && parseInt(secondChildCSS.marginLeft) + parseInt(secondChildCSS.marginRight) + getRect(child2).width;

		if (elCSS.display === 'flex') {
			return elCSS.flexDirection === 'column' || elCSS.flexDirection === 'column-reverse'
			? 'vertical' : 'horizontal';
		}

		if (elCSS.display === 'grid') {
			return elCSS.gridTemplateColumns.split(' ').length <= 1 ? 'vertical' : 'horizontal';
		}

		if (child1 && firstChildCSS.float && firstChildCSS.float !== 'none') {
			let touchingSideChild2 = firstChildCSS.float === 'left' ? 'left' : 'right';

			return child2 && (secondChildCSS.clear === 'both' || secondChildCSS.clear === touchingSideChild2) ?
				'vertical' : 'horizontal';
		}

		return (child1 &&
			(
				firstChildCSS.display === 'block' ||
				firstChildCSS.display === 'flex' ||
				firstChildCSS.display === 'table' ||
				firstChildCSS.display === 'grid' ||
				firstChildWidth >= elWidth &&
				elCSS[CSSFloatProperty] === 'none' ||
				child2 &&
				elCSS[CSSFloatProperty] === 'none' &&
				firstChildWidth + secondChildWidth > elWidth
			) ?
			'vertical' : 'horizontal'
		);
	},

	_dragElInRowColumn = function(dragRect, targetRect, vertical) {
		let dragElS1Opp = vertical ? dragRect.left : dragRect.top,
			dragElS2Opp = vertical ? dragRect.right : dragRect.bottom,
			dragElOppLength = vertical ? dragRect.width : dragRect.height,
			targetS1Opp = vertical ? targetRect.left : targetRect.top,
			targetS2Opp = vertical ? targetRect.right : targetRect.bottom,
			targetOppLength = vertical ? targetRect.width : targetRect.height;

		return (
			dragElS1Opp === targetS1Opp ||
			dragElS2Opp === targetS2Opp ||
			(dragElS1Opp + dragElOppLength / 2) === (targetS1Opp + targetOppLength / 2)
		);
	},

	/**
	 * Detects first nearest empty sortable to X and Y position using emptyInsertThreshold.
	 * @param  {Number} x      X position
	 * @param  {Number} y      Y position
	 * @return {HTMLElement}   Element of the first found nearest Sortable
	 */
	_detectNearestEmptySortable = function(x, y) {
		let ret;
		sortables.some((sortable) => {
			const threshold = sortable[expando].options.emptyInsertThreshold;
			if (!threshold || lastChild(sortable)) return;

			const rect = getRect(sortable),
				insideHorizontally = x >= (rect.left - threshold) && x <= (rect.right + threshold),
				insideVertically = y >= (rect.top - threshold) && y <= (rect.bottom + threshold);

			if (insideHorizontally && insideVertically) {
				return (ret = sortable);
			}
		});
		return ret;
	},

	_prepareGroup = function (options) {
		function toFn(value, pull) {
			return function(to, from, dragEl, evt) {
				let sameGroup = to.options.group.name &&
								from.options.group.name &&
								to.options.group.name === from.options.group.name;

				if (value == null && (pull || sameGroup)) {
					// Default pull value
					// Default pull and put value if same group
					return true;
				} else if (value == null || value === false) {
					return false;
				} else if (pull && value === 'clone') {
					return value;
				} else if (typeof value === 'function') {
					return toFn(value(to, from, dragEl, evt), pull)(to, from, dragEl, evt);
				} else {
					let otherGroup = (pull ? to : from).options.group.name;

					return (value === true ||
					(typeof value === 'string' && value === otherGroup) ||
					(value.join && value.indexOf(otherGroup) > -1));
				}
			};
		}

		let group = {};
		let originalGroup = options.group;

		if (!originalGroup || typeof originalGroup != 'object') {
			originalGroup = {name: originalGroup};
		}

		group.name = originalGroup.name;
		group.checkPull = toFn(originalGroup.pull, true);
		group.checkPut = toFn(originalGroup.put);
		group.revertClone = originalGroup.revertClone;

		options.group = group;
	},

	_hideGhostForTarget = function() {
		if (!supportCssPointerEvents && ghostEl) {
			css(ghostEl, 'display', 'none');
		}
	},

	_unhideGhostForTarget = function() {
		if (!supportCssPointerEvents && ghostEl) {
			css(ghostEl, 'display', '');
		}
	};


// #1184 fix - Prevent click event on fallback if dragged but item not changed position
if (documentExists && !ChromeForAndroid) {
	document.addEventListener('click', function(evt) {
		if (ignoreNextClick) {
			evt.preventDefault();
			evt.stopPropagation && evt.stopPropagation();
			evt.stopImmediatePropagation && evt.stopImmediatePropagation();
			ignoreNextClick = false;
			return false;
		}
	}, true);
}

let nearestEmptyInsertDetectEvent = function(evt) {
	if (dragEl) {
		evt = evt.touches ? evt.touches[0] : evt;
		let nearest = _detectNearestEmptySortable(evt.clientX, evt.clientY);

		if (nearest) {
			// Create imitation event
			let event = {};
			for (let i in evt) {
				if (evt.hasOwnProperty(i)) {
					event[i] = evt[i];
				}
			}
			event.target = event.rootEl = nearest;
			event.preventDefault = void 0;
			event.stopPropagation = void 0;
			nearest[expando]._onDragOver(event);
		}
	}
};


let _checkOutsideTargetEl = function(evt) {
	if (dragEl) {
		dragEl.parentNode[expando]._isOutsideThisEl(evt.target);
	}
};


  /* =====================================================================
   * Explicit virtual-list adapter mode
   * ---------------------------------------------------------------------
   * In ordinary mode Sortable treats `dragEl` (a DOM node) as the identity
   * of the dragged entry and mutates the DOM while sorting. That breaks
   * for virtual windows: the dragged node can be scrolled out of the DOM
   * or recycled (same <li> rebound to another stable key).
   *
   * When a Sortable is created with `options.virtual` (or
   * `options.virtualAdapter`) pointing at an application adapter, the
   * drag identity becomes a stable key for the whole session. Sortable
   * never moves adapter-managed nodes itself; it computes a GLOBAL logical
   * insertion boundary from the adapter's logical offsets, asks the
   * adapter to render the needed index range, and commits exactly once by
   * calling `adapter.move(key, targetListId, beforeKey)`.
   *
   * Adapter contract (per list; a multi-column app builds one adapter per
   * column, sharing one data store):
   *   listId                         stable string id of this list
   *   getKeys() -> string[]          the COMPLETE logical key sequence
   *   getStartIndex() -> number      first logical index in the DOM window
   *   getNode(key) -> Element|null   current key -> bound DOM node
   *   getKey(node) -> string|null    current bound node -> key
   *   getOffset(keyOrIndex) -> number
   *                                  logical top offset (px) of the item;
   *                                  variable heights are allowed and the
   *                                  value is global within the list
   *   renderRange(start,end) -> Promise
   *                                  async request to render that index
   *                                  range; resolution means the window
   *                                  DOM has been updated
   *   move(key, targetListId, beforeKey)
   *                                  apply the data change; beforeKey is
   *                                  the key to insert before, or null for
   *                                  the end of targetListId
   *   optional: overscan, scrollEl, itemHeight(key,i), hasKey(key)
   *
   * Ordinary lists (no `virtual` option) keep the original node-based
   * path unchanged.
   * =================================================================== */
  var virtualSession = null;
  var virtualListSeq = 0;

  function virtualNormalizeAdapter(raw) {
    function fn(name) {
      return typeof raw[name] === 'function' ? raw[name].bind(raw) : null;
    }
    var keys = raw.keys;
    return {
      raw: raw,
      listId: raw.listId != null ? raw.listId : (raw.id != null ? raw.id : (raw.list != null ? raw.list : null)),
      overscan: Number(raw.overscan) || 0,
      scrollEl: raw.scrollEl || raw.scroller || null,
      getKeys: fn('getKeys') || fn('getKeySequence') || (Array.isArray(keys) ? function () { return keys; } : (typeof keys === 'function' ? keys.bind(raw) : null)),
      getStartIndex: fn('getStartIndex') || fn('getWindowStart') || fn('startIndex') || function () {
        var s = raw.startIndex != null ? raw.startIndex : (raw.windowStart != null ? raw.windowStart : raw.start);
        return typeof s === 'function' ? s.call(raw) : (typeof s === 'number' ? s : 0);
      },
      getNode: fn('getNode') || fn('nodeOf') || fn('resolveNode') || null,
      getKey: fn('getKey') || fn('keyOf') || fn('resolveKey') || null,
      getOffset: fn('getOffset') || fn('offset') || fn('getLogicalOffset') || fn('getLogicalOffsetAt') || null,
      renderRange: fn('renderRange') || fn('renderWindow') || fn('render') || fn('requestRenderRange') || null,
      move: fn('move') || fn('commitMove') || null,
      hasKey: fn('hasKey') || fn('containsKey') || null
    };
  }

  function virtualInitSortable(sortable) {
    var raw = sortable.options.virtual || sortable.options.virtualAdapter;
    if (!raw || typeof raw !== 'object') {
      sortable._virtualAdapter = null;
      return;
    }
    var va = virtualNormalizeAdapter(raw);
    if (!va.getKeys || !va.getOffset || !va.renderRange || !va.move) {
      throw new Error('Sortable[virtual]: adapter must provide getKeys(), getOffset(keyOrIndex), renderRange(start,end) and move(key,targetList,beforeKey)');
    }
    va.listId = va.listId || sortable.el.id || ('virtual-list-' + (++virtualListSeq));
    sortable._virtualAdapter = va;
  }

  function virtualGetKeys(va) {
    var k = va.getKeys ? va.getKeys() : [];
    return Array.isArray(k) ? k : [];
  }

  function virtualResolveKey(va, node) {
    if (!node) return null;
    if (va.getKey) {
      var k = va.getKey(node);
      if (k != null) return k;
    }
    if (node.getAttribute) {
      var dk = node.getAttribute('data-key');
      if (dk != null) return dk;
      var di = node.getAttribute('data-id');
      if (di != null) return di;
    }
    if (node.dataset) {
      if (node.dataset.key != null) return node.dataset.key;
      if (node.dataset.id != null) return node.dataset.id;
    }
    return null;
  }

  function virtualOffsetAt(va, keys, i) {
    if (!va.getOffset) return 0;
    var v;
    try { v = va.getOffset(keys[i]); } catch (e) { v = undefined; }
    if (typeof v !== 'number' || isNaN(v)) {
      try { v = va.getOffset(i); } catch (e) { v = undefined; }
    }
    return typeof v === 'number' && !isNaN(v) ? v : 0;
  }

  function virtualItemBottom(va, keys, i, top) {
    top = top == null ? virtualOffsetAt(va, keys, i) : top;
    if (i + 1 < keys.length) {
      var next = virtualOffsetAt(va, keys, i + 1);
      if (next > top) return next;
    }
    var node = va.getNode ? va.getNode(keys[i]) : null;
    if (node && node.getBoundingClientRect) {
      var r = node.getBoundingClientRect();
      if (r && typeof r.height === 'number' && r.height > 0) return top + r.height;
    }
    var h = typeof va.raw.itemHeight === 'function' ? va.raw.itemHeight(keys[i], i) : 48;
    return top + (h || 48);
  }

  function virtualPoint(evt) {
    var t = evt && ((evt.touches && evt.touches[0]) || (evt.changedTouches && evt.changedTouches[0]) || evt);
    return {
      x: t && t.clientX != null ? t.clientX : (evt && evt.clientX != null ? evt.clientX : 0),
      y: t && t.clientY != null ? t.clientY : (evt && evt.clientY != null ? evt.clientY : 0)
    };
  }

  // Global logical insertion boundary for a pointer position inside one
  // virtual list. Uses cumulative logical offsets (variable heights), never
  // "DOM child index + window start".
  function virtualComputePlacement(sortable, va, point) {
    var el = sortable.el;
    var rect = el.getBoundingClientRect ? el.getBoundingClientRect() : { top: 0, left: 0, height: el.clientHeight || 0, width: el.clientWidth || 0, bottom: (el.clientHeight || 0) };
    var scrollTop = el.scrollTop || 0;
    var contentY = point.y - rect.top + scrollTop;
    var keys = virtualGetKeys(va);
    var n = keys.length;
    var boundary = n;
    for (var i = 0; i < n; i++) {
      var top = virtualOffsetAt(va, keys, i);
      var bottom = virtualItemBottom(va, keys, i, top);
      var mid = (top + bottom) / 2;
      if (contentY < mid) { boundary = i; break; }
    }
    if (boundary < 0) boundary = 0;
    if (boundary > n) boundary = n;
    return {
      boundary: boundary,
      beforeKey: boundary < n ? keys[boundary] : null,
      afterKey: boundary > 0 ? keys[boundary - 1] : null,
      contentY: contentY,
      keys: keys
    };
  }

  function virtualLogicalRect(sortable, va, key) {
    var keys = virtualGetKeys(va);
    var i = keys.indexOf(key);
    if (i < 0) i = 0;
    var top = virtualOffsetAt(va, keys, i);
    var bottom = virtualItemBottom(va, keys, i, top);
    var el = sortable.el;
    var rect = el.getBoundingClientRect ? el.getBoundingClientRect() : { top: 0, left: 0, right: el.clientWidth || 0, width: el.clientWidth || 0 };
    var scrollTop = el.scrollTop || 0;
    return {
      top: rect.top + top - scrollTop,
      left: rect.left,
      bottom: rect.top + bottom - scrollTop,
      right: rect.right,
      width: rect.width,
      height: bottom - top
    };
  }

  function virtualIsDeleted(session) {
    var va = session.adapter;
    try {
      if (typeof va.hasKey === 'function') return !va.hasKey(session.key);
      var keys = virtualGetKeys(va);
      return !Array.isArray(keys) || keys.indexOf(session.key) === -1;
    } catch (e) {
      return false;
    }
  }

  function virtualTapIndex(sortable, target) {
    var va = sortable._virtualAdapter;
    if (!va) return;
    var key = virtualResolveKey(va, target);
    sortable._virtualPendingKey = key;
    if (key != null) {
      var i = virtualGetKeys(va).indexOf(key);
      if (i >= 0) {
        // Events expose GLOBAL logical indices, not the window-local DOM index.
        oldIndex = i;
        oldDraggableIndex = i;
      }
    }
  }

  function virtualSessionBegin(sortable, target, evt) {
    var va = sortable._virtualAdapter;
    if (!va) return null;
    var key = sortable._virtualPendingKey != null ? sortable._virtualPendingKey : virtualResolveKey(va, target);
    if (key == null) {
      throw new Error('Sortable[virtual]: cannot resolve a stable key for the dragged node');
    }
    var keys = virtualGetKeys(va);
    var originIndex = keys.indexOf(key);
    if (originIndex < 0) originIndex = typeof oldIndex === 'number' && oldIndex >= 0 ? oldIndex : 0;

    var session = {
      active: true,
      settled: false,
      cancelRequested: false,
      source: sortable,
      adapter: va,
      key: key,
      dragNode: target,
      originListId: va.listId,
      originIndex: originIndex,
      windowStart: typeof va.getStartIndex === 'function' ? va.getStartIndex() : 0,
      target: null,
      putSortable: null,
      pointer: { x: evt && evt.clientX != null ? evt.clientX : 0, y: evt && evt.clientY != null ? evt.clientY : 0 },
      scrollBindings: [],
      keyHandler: null,
      donePromise: null,
      resolveDone: null
    };
    session.donePromise = new Promise(function (resolve) { session.resolveDone = resolve; });
    sortable._virtualCommitPromise = session.donePromise;

    // Initial logical target is the item's own slot (insert before itself).
    session.target = {
      sortable: sortable, adapter: va, listId: va.listId, el: sortable.el,
      boundary: originIndex, beforeKey: key,
      afterKey: originIndex > 0 ? keys[originIndex - 1] : null,
      commitIndex: originIndex, sig: va.listId + '|' + key
    };

    virtualSession = session;
    sortable._virtualSession = session;
    oldIndex = originIndex;
    oldDraggableIndex = originIndex;
    newIndex = originIndex;
    newDraggableIndex = originIndex;

    // Scroll frames on any virtual list re-evaluate the global landing point
    // from the last pointer position (AutoScroll mutates scrollTop).
    for (var i = 0; i < sortables.length; i++) {
      var sEl = sortables[i];
      var s = sEl && sEl[expando];
      if (s && s._virtualAdapter) {
        (function (sInstance) {
          var scroller = sInstance._virtualAdapter.scrollEl || sInstance.el;
          var fn = function () {
            if (virtualSession === session && session.active) {
              virtualHandleDragOver(sInstance, {
                type: 'scroll',
                clientX: session.pointer.x,
                clientY: session.pointer.y,
                target: sInstance.el,
                rootEl: sInstance.el,
                cancelable: false,
                preventDefault: function () {},
                stopPropagation: function () {}
              });
            }
          };
          on(scroller, 'scroll', fn);
          session.scrollBindings.push({ el: scroller, type: 'scroll', fn: fn });
        })(s);
      }
    }

    // Explicit cancel (Escape) for both drag paths.
    var ownerDoc = sortable.el.ownerDocument || (typeof document !== 'undefined' ? document : null);
    if (ownerDoc && ownerDoc.addEventListener) {
      session.keyHandler = function (e) {
        if (e && (e.key === 'Escape' || e.keyCode === 27)) {
          session.cancelRequested = true;
          e.preventDefault && e.preventDefault();
          sortable._onDrop({ type: 'keydown', key: 'Escape', keyCode: 27, preventDefault: function () {}, stopPropagation: function () {} });
        }
      };
      on(ownerDoc, 'keydown', session.keyHandler);
    }

    return session;
  }

  // Request the window covering the current viewport (+ overscan). Requests
  // carry a per-list token so a late resolution of an older range can never
  // pull the landing point back to the old window.
  function virtualRequestWindow(sortable, va, point) {
    if (typeof va.renderRange !== 'function') return;
    var el = sortable.el;
    var rect = el.getBoundingClientRect ? el.getBoundingClientRect() : { height: el.clientHeight || 0 };
    var viewTop = el.scrollTop || 0;
    var viewBottom = viewTop + (el.clientHeight || rect.height || 0);
    var keys = virtualGetKeys(va);
    var n = keys.length;
    var start = n, end = 0;
    for (var i = 0; i < n; i++) {
      var top = virtualOffsetAt(va, keys, i);
      var bot = virtualItemBottom(va, keys, i, top);
      if (bot >= viewTop && top <= viewBottom) {
        if (i < start) start = i;
        if (i + 1 > end) end = i + 1;
      }
    }
    var over = va.overscan || 0;
    start = Math.max(0, start - over);
    end = Math.min(n, end + over);
    if (start >= end) { start = 0; end = Math.min(n, 8); }

    var token = (sortable._virtualRenderToken || 0) + 1;
    sortable._virtualRenderToken = token;
    var last = sortable._virtualLastRange;
    if (last && last.start === start && last.end === end) return;
    sortable._virtualLastRange = { start: start, end: end, token: token };

    var p;
    try { p = va.renderRange(start, end); } catch (e) { return; }
    if (p && typeof p.then === 'function') {
      Promise.resolve(p).then(function () {
        if (sortable._virtualRenderToken !== token) return; // stale (older window completed late)
        var s = virtualSession;
        if (s && s.active) {
          if (virtualIsDeleted(s)) { virtualAbortDeleted(s); return; }
          virtualHandleDragOver(sortable, {
            type: 'render',
            clientX: s.pointer.x,
            clientY: s.pointer.y,
            target: sortable.el,
            rootEl: sortable.el,
            cancelable: false,
            preventDefault: function () {},
            stopPropagation: function () {}
          });
        }
      }, function () {});
    }
  }

  // Virtual counterpart of Sortable.prototype._onDragOver. Returns true when
  // the event was consumed by the virtual engine (used by the fallback
  // elementFromPoint walk to stop bubbling).
  function virtualHandleDragOver(sortable, evt) {
    var session = virtualSession;
    if (!session || !session.active) return false;
    var va = sortable._virtualAdapter;
    if (!va) return false;

    var point = virtualPoint(evt);
    session.pointer = point;
    if (typeof va.getStartIndex === 'function') {
      try { session.windowStart = va.getStartIndex(); } catch (e) {}
    }

    // The app deleted the dragged entry while the drag was in flight: end and
    // clean up, never resurrect/re-render the removed key.
    if (virtualIsDeleted(session)) {
      virtualAbortDeleted(session);
      return true;
    }

    pluginEvent('dragOver', sortable, { evt: evt, isOwner: sortable === session.source, axis: 'vertical' });
    if (Sortable.eventCanceled) return true;
    if (sortable.options.disabled) return false;

    var isOwner = sortable === session.source;
    var accepted = false;

    if (isOwner) {
      accepted = sortable.options.sort !== false;
    } else if (session.putSortable === sortable) {
      accepted = true;
    } else {
      // The original group pull/put rules keep working across virtual lists.
      var pullOk = session.source.options.group.checkPull(sortable, session.source, session.dragNode, evt);
      var putOk = sortable.options.group.checkPut(sortable, session.source, session.dragNode, evt);
      session.lastPutMode = pullOk;
      sortable.lastPutMode = pullOk;
      accepted = !!pullOk && !!putOk;
      if (accepted) session.putSortable = sortable;
    }

    if (!accepted) return false;

    var placement;
    try {
      placement = virtualComputePlacement(sortable, va, point);
    } catch (e) {
      return false;
    }

    // The original `move` event / options.onMove rejection rule.
    var targetNode = placement.beforeKey != null && va.getNode ? va.getNode(placement.beforeKey) : null;
    if (!targetNode) targetNode = va.scrollEl || sortable.el;
    var dragRect = virtualLogicalRect(session.source, session.adapter, session.key);
    var targetRect = targetNode && targetNode.getBoundingClientRect ? targetNode.getBoundingClientRect()
      : virtualLogicalRect(sortable, va, placement.beforeKey || placement.afterKey);
    var willInsertAfter = placement.beforeKey == null;
    var moveRet = _onMove(session.source.el, sortable.el, session.dragNode, dragRect, targetNode, targetRect, evt, willInsertAfter);
    if (moveRet === false) return false;

    // Index the key will occupy AFTER the single committed move.
    var commitIndex;
    if (sortable === session.source) {
      var d = session.originIndex;
      commitIndex = placement.boundary > d ? placement.boundary - 1 : placement.boundary;
      if (commitIndex < 0) commitIndex = 0;
    } else {
      commitIndex = placement.boundary;
    }

    var sig = va.listId + '|' + (placement.beforeKey == null ? 'END' : placement.beforeKey);
    var prevSig = session.target ? session.target.sig : null;
    session.target = {
      sortable: sortable, adapter: va, listId: va.listId, el: sortable.el,
      boundary: placement.boundary, beforeKey: placement.beforeKey, afterKey: placement.afterKey,
      commitIndex: commitIndex, sig: sig, point: point
    };
    newIndex = commitIndex;
    newDraggableIndex = commitIndex;

    if (sig !== prevSig) {
      _dispatchEvent({
        sortable: sortable, rootEl: sortable.el, name: 'change', toEl: sortable.el,
        newIndex: commitIndex, newDraggableIndex: commitIndex, originalEvent: evt,
        extraEventProperties: { key: session.key, oldKey: session.key, newKey: placement.beforeKey == null ? null : placement.beforeKey }
      });
    }

    virtualRequestWindow(sortable, va, point);
    return true;
  }

  function virtualTeardown(session) {
    var source = session.source;
    try { clearInterval(source._loopId); } catch (e) {}
    source._loopId = null;
    try { clearTimeout(source._dragStartTimer); } catch (e) {}
    try { _cancelNextTick(source.cloneId); } catch (e) {}
    try { _cancelNextTick(source._dragStartId); } catch (e) {}

    if (source.nativeDraggable) {
      off(document, 'drop', source);
      off(source.el, 'dragstart', source._onDragStart);
      if (session.dragNode) off(session.dragNode, 'dragend', source);
    }
    if (typeof source._offMoveEvents === 'function') source._offMoveEvents();
    if (typeof source._offUpEvents === 'function') source._offUpEvents();
    off(document, 'dragover', _checkOutsideTargetEl);

    for (var i = 0; i < session.scrollBindings.length; i++) {
      var b = session.scrollBindings[i];
      off(b.el, b.type, b.fn);
    }
    session.scrollBindings.length = 0;

    var ownerDoc = source.el && (source.el.ownerDocument || (typeof document !== 'undefined' ? document : null));
    if (session.keyHandler && ownerDoc) off(ownerDoc, 'keydown', session.keyHandler);
    session.keyHandler = null;

    if (ghostEl && ghostEl.parentNode) ghostEl.parentNode.removeChild(ghostEl);
    if (cloneEl && cloneEl.parentNode) cloneEl.parentNode.removeChild(cloneEl);

    var opts = source.options || {};
    if (session.dragNode) {
      css(session.dragNode, 'transform', '');
      toggleClass(session.dragNode, opts.ghostClass, false);
      toggleClass(session.dragNode, opts.chosenClass, false);
      toggleClass(session.dragNode, opts.dragClass, false);
    }
  }

  function virtualEmitTerminal(session, evt, canceled, changed, target) {
    var source = session.source;
    var oldIdx = session.originIndex;
    var key = session.key;
    var finalNewIdx = target ? target.commitIndex : oldIdx;
    var landingKey = target ? (target.beforeKey == null ? null : target.beforeKey) : key;
    var effectiveNewIdx = canceled || !changed ? oldIdx : finalNewIdx;
    var effectiveNewKey = canceled || !changed ? key : landingKey;

    _dispatchEvent({
      sortable: source, name: 'unchoose', toEl: source.el,
      newIndex: null, newDraggableIndex: null, originalEvent: evt,
      extraEventProperties: { key: key, oldKey: key }
    });

    if (!canceled && changed && target) {
      var kp = { key: key, oldKey: key, newKey: landingKey };
      if (target.listId !== session.originListId) {
        var ts = target.sortable;
        _dispatchEvent({ sortable: ts, rootEl: target.el, name: 'add', toEl: target.el, fromEl: source.el, oldIndex: oldIdx, newIndex: finalNewIdx, oldDraggableIndex: oldIdx, newDraggableIndex: finalNewIdx, originalEvent: evt, extraEventProperties: kp });
        _dispatchEvent({ sortable: source, rootEl: source.el, name: 'remove', toEl: target.el, fromEl: source.el, oldIndex: oldIdx, newIndex: finalNewIdx, oldDraggableIndex: oldIdx, newDraggableIndex: finalNewIdx, originalEvent: evt, extraEventProperties: kp });
        _dispatchEvent({ sortable: ts, rootEl: target.el, name: 'sort', toEl: target.el, fromEl: source.el, oldIndex: oldIdx, newIndex: finalNewIdx, oldDraggableIndex: oldIdx, newDraggableIndex: finalNewIdx, originalEvent: evt, extraEventProperties: kp });
        _dispatchEvent({ sortable: source, name: 'sort', toEl: target.el, fromEl: source.el, oldIndex: oldIdx, newIndex: finalNewIdx, oldDraggableIndex: oldIdx, newDraggableIndex: finalNewIdx, originalEvent: evt, extraEventProperties: kp });
        if (ts && typeof ts.save === 'function') ts.save();
      } else {
        _dispatchEvent({ sortable: source, rootEl: source.el, name: 'update', toEl: source.el, oldIndex: oldIdx, newIndex: finalNewIdx, oldDraggableIndex: oldIdx, newDraggableIndex: finalNewIdx, originalEvent: evt, extraEventProperties: kp });
        _dispatchEvent({ sortable: source, rootEl: source.el, name: 'sort', toEl: source.el, oldIndex: oldIdx, newIndex: finalNewIdx, oldDraggableIndex: oldIdx, newDraggableIndex: finalNewIdx, originalEvent: evt, extraEventProperties: kp });
      }
    }

    _dispatchEvent({
      sortable: source, name: 'end', toEl: target ? target.el : source.el,
      oldIndex: oldIdx, newIndex: effectiveNewIdx, oldDraggableIndex: oldIdx, newDraggableIndex: effectiveNewIdx,
      originalEvent: evt,
      extraEventProperties: { key: key, oldKey: key, newKey: effectiveNewKey, virtualCanceled: !!canceled, virtualCommitted: !canceled && !!changed }
    });

    if (typeof source.save === 'function') source.save();
  }

  function virtualAbortDeleted(session) {
    if (session.settled) return;
    session.active = false;
    session.settled = true;
    var source = session.source;
    try {
      pluginEvent('drop', source, { evt: { type: 'virtual-item-deleted' } });
    } catch (e) {}
    virtualTeardown(session);
    var oldIdx = session.originIndex;
    var key = session.key;
    _dispatchEvent({ sortable: source, name: 'unchoose', toEl: source.el, newIndex: null, newDraggableIndex: null, originalEvent: null, extraEventProperties: { key: key, oldKey: key } });
    _dispatchEvent({
      sortable: source, name: 'end', toEl: source.el,
      oldIndex: oldIdx, newIndex: oldIdx, oldDraggableIndex: oldIdx, newDraggableIndex: oldIdx, originalEvent: null,
      extraEventProperties: { key: key, oldKey: key, newKey: key, virtualDeleted: true, virtualCanceled: true }
    });
    try { source._nulling(); } catch (e) {}
    if (virtualSession === session) virtualSession = null;
    source._virtualSession = null;
    if (session.resolveDone) session.resolveDone();
  }

  // Commit (drop / pointerup / native drop) or cancel (pointercancel,
  // touchcancel, native dragend without drop, Escape). Exactly one
  // adapter.move() call for a committed change; zero for cancel/no-change.
  function virtualHandleDrop(source, evt) {
    var session = virtualSession;
    if (!session || session.source !== source || !session.active) return;
    session.active = false;

    var type = evt && evt.type;
    var canceled = session.cancelRequested ||
      type === 'pointercancel' || type === 'touchcancel' ||
      type === 'dragend' || type === 'keydown' || type === 'virtual-cancel';

    pluginEvent('drop', source, { evt: evt });
    if (Sortable.eventCanceled) {
      session.settled = true;
      virtualTeardown(session);
      virtualEmitTerminal(session, evt, true, false, session.target);
      source._nulling();
      if (virtualSession === session) virtualSession = null;
      source._virtualSession = null;
      if (session.resolveDone) session.resolveDone();
      return true;
    }

    var target = session.target;
    var changed = !canceled && !!target &&
      (target.listId !== session.originListId || target.commitIndex !== session.originIndex);

    var moveResult;
    if (changed && typeof session.adapter.move === 'function') {
      moveResult = session.adapter.move(session.key, target.listId, target.beforeKey == null ? null : target.beforeKey);
    }
    var movePromise = moveResult && typeof moveResult.then === 'function' ? Promise.resolve(moveResult) : null;

    var settle = function () {
      if (session.settled) return;
      session.settled = true;
      virtualTeardown(session);
      virtualEmitTerminal(session, evt, canceled, changed, target);
      source._nulling();
      if (virtualSession === session) virtualSession = null;
      source._virtualSession = null;
      if (session.resolveDone) session.resolveDone();
    };

    if (movePromise) { movePromise.then(settle, settle); } else { settle(); }
    return true;
  }


/**
 * @class  Sortable
 * @param  {HTMLElement}  el
 * @param  {Object}       [options]
 */
function Sortable(el, options) {
	if (!(el && el.nodeType && el.nodeType === 1)) {
		throw `Sortable: \`el\` must be an HTMLElement, not ${ {}.toString.call(el) }`;
	}

	this.el = el; // root element
	this.options = options = Object.assign({}, options);


	// Export instance
	el[expando] = this;

	let defaults = {
		group: null,
		sort: true,
		disabled: false,
		store: null,
		handle: null,
		draggable: /^[uo]l$/i.test(el.nodeName) ? '>li' : '>*',
		swapThreshold: 1, // percentage; 0 <= x <= 1
		invertSwap: false, // invert always
		invertedSwapThreshold: null, // will be set to same as swapThreshold if default
		removeCloneOnHide: true,
		direction: function() {
			return _detectDirection(el, this.options);
		},
		ghostClass: 'sortable-ghost',
		chosenClass: 'sortable-chosen',
		dragClass: 'sortable-drag',
		ignore: 'a, img',
		filter: null,
		preventOnFilter: true,
		animation: 0,
		easing: null,
		setData: function (dataTransfer, dragEl) {
			dataTransfer.setData('Text', dragEl.textContent);
		},
		dropBubble: false,
		dragoverBubble: false,
		dataIdAttr: 'data-id',
		delay: 0,
		delayOnTouchOnly: false,
		touchStartThreshold: (Number.parseInt ? Number : window).parseInt(window.devicePixelRatio, 10) || 1,
		forceFallback: false,
		fallbackClass: 'sortable-fallback',
		fallbackOnBody: false,
		fallbackTolerance: 0,
		fallbackOffset: {x: 0, y: 0},
		// Disabled on Safari: #1571; Enabled on Safari IOS: #2244
		supportPointer: Sortable.supportPointer !== false && ('PointerEvent' in window) && (!Safari || IOS),
		emptyInsertThreshold: 5
	};

	PluginManager.initializePlugins(this, el, defaults);

	// Set default options
	for (let name in defaults) {
		!(name in options) && (options[name] = defaults[name]);
	}

	_prepareGroup(options);

	// Explicit virtual adapter mode (no-op for ordinary node-based lists)
	virtualInitSortable(this);

	// Bind all private methods
	for (let fn in this) {
		if (fn.charAt(0) === '_' && typeof this[fn] === 'function') {
			this[fn] = this[fn].bind(this);
		}
	}

	// Setup drag mode
	this.nativeDraggable = options.forceFallback ? false : supportDraggable;

	if (this.nativeDraggable) {
		// Touch start threshold cannot be greater than the native dragstart threshold
		this.options.touchStartThreshold = 1;
	}

	// Bind events
	if (options.supportPointer) {
		on(el, 'pointerdown', this._onTapStart);
	} else {
		on(el, 'mousedown', this._onTapStart);
		on(el, 'touchstart', this._onTapStart);
	}

	if (this.nativeDraggable) {
		on(el, 'dragover', this);
		on(el, 'dragenter', this);
	}

	sortables.push(this.el);

	// Restore sorting
	options.store && options.store.get && this.sort(options.store.get(this) || []);

	// Add animation state manager
	Object.assign(this, AnimationStateManager());
}

Sortable.prototype = /** @lends Sortable.prototype */ {
	constructor: Sortable,

	_isOutsideThisEl: function(target) {
		if (!this.el.contains(target) && target !== this.el) {
			lastTarget = null;
		}
	},

	_getDirection: function(evt, target) {
		return (typeof this.options.direction === 'function') ? this.options.direction.call(this, evt, target, dragEl) : this.options.direction;
	},

	_onTapStart: function (/** Event|TouchEvent */evt) {
		if (!evt.cancelable) return;
		let _this = this,
			el = this.el,
			options = this.options,
			preventOnFilter = options.preventOnFilter,
			type = evt.type,
			touch = (evt.touches && evt.touches[0]) || (evt.pointerType && evt.pointerType === 'touch' && evt),
			target = (touch || evt).target,
			originalTarget = evt.target.shadowRoot && ((evt.path && evt.path[0]) || (evt.composedPath && evt.composedPath()[0])) || target,
			filter = options.filter;

		_saveInputCheckedState(el);


		// Don't trigger start event when an element is been dragged, otherwise the evt.oldindex always wrong when set option.group.
		if (dragEl) {
			return;
		}

		if (/mousedown|pointerdown/.test(type) && evt.button !== 0 || options.disabled) {
			return; // only left button and enabled
		}

		// cancel dnd if original target is content editable
		if (originalTarget.isContentEditable) {
			return;
		}

		// Safari ignores further event handling after mousedown
		if (!this.nativeDraggable && Safari && target && target.tagName.toUpperCase() === 'SELECT') {
			return;
		}

		target = closest(target, options.draggable, el, false);


		if (target && target.animated) {
			return;
		}

		if (lastDownEl === target) {
			// Ignoring duplicate `down`
			return;
		}

		// Get the index of the dragged element within its parent
		oldIndex = index(target);
		oldDraggableIndex = index(target, options.draggable);

		// Virtual adapter mode: replace the window-local DOM index with the
		// entry's GLOBAL logical index and capture its stable key.
		virtualTapIndex(this, target);

		// Check filter
		if (typeof filter === 'function') {
			if (filter.call(this, evt, target, this)) {
				_dispatchEvent({
					sortable: _this,
					rootEl: originalTarget,
					name: 'filter',
					targetEl: target,
					toEl: el,
					fromEl: el
				});
				pluginEvent('filter', _this, { evt });
				preventOnFilter && evt.preventDefault();
				return; // cancel dnd
			}
		}
		else if (filter) {
			filter = filter.split(',').some(function (criteria) {
				criteria = closest(originalTarget, criteria.trim(), el, false);

				if (criteria) {
					_dispatchEvent({
						sortable: _this,
						rootEl: criteria,
						name: 'filter',
						targetEl: target,
						fromEl: el,
						toEl: el
					});
					pluginEvent('filter', _this, { evt });
					return true;
				}
			});

			if (filter) {
				preventOnFilter && evt.preventDefault();
				return; // cancel dnd
			}
		}

		if (options.handle && !closest(originalTarget, options.handle, el, false)) {
			return;
		}

		// Prepare `dragstart`
		this._prepareDragStart(evt, touch, target);
	},

	_prepareDragStart: function (/** Event */evt, /** Touch */touch, /** HTMLElement */target) {
		let _this = this,
			el = _this.el,
			options = _this.options,
			ownerDocument = el.ownerDocument,
			dragStartFn;

		if (target && !dragEl && (target.parentNode === el)) {
			let dragRect = getRect(target);
			rootEl = el;
			dragEl = target;
			parentEl = dragEl.parentNode;
			nextEl = dragEl.nextSibling;
			lastDownEl = target;
			activeGroup = options.group;

			Sortable.dragged = dragEl;

			// Virtual adapter mode: open a key-identity session for this drag.
			virtualSessionBegin(_this, target, evt);

			tapEvt = {
				target: dragEl,
				clientX: (touch || evt).clientX,
				clientY: (touch || evt).clientY
			};

			tapDistanceLeft = tapEvt.clientX - dragRect.left;
			tapDistanceTop = tapEvt.clientY - dragRect.top;

			this._lastX = (touch || evt).clientX;
			this._lastY = (touch || evt).clientY;

			dragEl.style['will-change'] = 'all';

			dragStartFn = function () {
				pluginEvent('delayEnded', _this, { evt });
				if (Sortable.eventCanceled) {
					_this._onDrop();
					return;
				}
				// Delayed drag has been triggered
				// we can re-enable the events: touchmove/mousemove
				_this._disableDelayedDragEvents();

				if (!FireFox && _this.nativeDraggable) {
					dragEl.draggable = true;
				}

				// Bind the events: dragstart/dragend
				_this._triggerDragStart(evt, touch);

				// Drag start event
				_dispatchEvent({
					sortable: _this,
					name: 'choose',
					originalEvent: evt
				});

				// Chosen item
				toggleClass(dragEl, options.chosenClass, true);
			};

			// Disable "draggable"
			options.ignore.split(',').forEach(function (criteria) {
				find(dragEl, criteria.trim(), _disableDraggable);
			});

			on(ownerDocument, 'dragover', nearestEmptyInsertDetectEvent);
			on(ownerDocument, 'mousemove', nearestEmptyInsertDetectEvent);
			on(ownerDocument, 'touchmove', nearestEmptyInsertDetectEvent);

			if (options.supportPointer) {
				on(ownerDocument, 'pointerup', _this._onDrop);
				// Native D&D triggers pointercancel
				!this.nativeDraggable && on(ownerDocument, 'pointercancel', _this._onDrop);
			} else {
				on(ownerDocument, 'mouseup', _this._onDrop);
				on(ownerDocument, 'touchend', _this._onDrop);
				on(ownerDocument, 'touchcancel', _this._onDrop);
			}

			// Make dragEl draggable (must be before delay for FireFox)
			if (FireFox && this.nativeDraggable) {
				this.options.touchStartThreshold = 4;
				dragEl.draggable = true;
			}

			pluginEvent('delayStart', this, { evt });

			// Delay is impossible for native DnD in Edge or IE
			if (options.delay && (!options.delayOnTouchOnly || touch) && (!this.nativeDraggable || !(Edge || IE11OrLess))) {
				if (Sortable.eventCanceled) {
					this._onDrop();
					return;
				}
				// If the user moves the pointer or let go the click or touch
				// before the delay has been reached:
				// disable the delayed drag
				if (options.supportPointer) {
					on(ownerDocument, 'pointerup', _this._disableDelayedDrag);
					on(ownerDocument, 'pointercancel', _this._disableDelayedDrag);
				} else {
					on(ownerDocument, 'mouseup', _this._disableDelayedDrag);
					on(ownerDocument, 'touchend', _this._disableDelayedDrag);
					on(ownerDocument, 'touchcancel', _this._disableDelayedDrag);
				}
				on(ownerDocument, 'mousemove', _this._delayedDragTouchMoveHandler);
				on(ownerDocument, 'touchmove', _this._delayedDragTouchMoveHandler);
				options.supportPointer && on(ownerDocument, 'pointermove', _this._delayedDragTouchMoveHandler);

				_this._dragStartTimer = setTimeout(dragStartFn, options.delay);
			} else {
				dragStartFn();
			}
		}
	},

	_delayedDragTouchMoveHandler: function (/** TouchEvent|PointerEvent **/e) {
		let touch = e.touches ? e.touches[0] : e;
		if (Math.max(Math.abs(touch.clientX - this._lastX), Math.abs(touch.clientY - this._lastY))
				>= Math.floor(this.options.touchStartThreshold / (this.nativeDraggable && window.devicePixelRatio || 1))
		) {
			this._disableDelayedDrag();
		}
	},

	_disableDelayedDrag: function () {
		dragEl && _disableDraggable(dragEl);
		clearTimeout(this._dragStartTimer);

		this._disableDelayedDragEvents();
	},

	_disableDelayedDragEvents: function () {
		let ownerDocument = this.el.ownerDocument;
		off(ownerDocument, 'mouseup', this._disableDelayedDrag);
		off(ownerDocument, 'touchend', this._disableDelayedDrag);
		off(ownerDocument, 'touchcancel', this._disableDelayedDrag);
		off(ownerDocument, 'pointerup', this._disableDelayedDrag);
		off(ownerDocument, 'pointercancel', this._disableDelayedDrag);
		off(ownerDocument, 'mousemove', this._delayedDragTouchMoveHandler);
		off(ownerDocument, 'touchmove', this._delayedDragTouchMoveHandler);
		off(ownerDocument, 'pointermove', this._delayedDragTouchMoveHandler);
	},

	_triggerDragStart: function (/** Event */evt, /** Touch */touch) {
		touch = touch || (evt.pointerType == 'touch' && evt);

		if (!this.nativeDraggable || touch) {
			if (this.options.supportPointer) {
				on(document, 'pointermove', this._onTouchMove);
			} else if (touch) {
				on(document, 'touchmove', this._onTouchMove);
			} else {
				on(document, 'mousemove', this._onTouchMove);
			}
		} else {
			on(dragEl, 'dragend', this);
			on(rootEl, 'dragstart', this._onDragStart);
		}

		try {
			
			if (document.selection) {
				_nextTick(() => {
					document.selection.empty();
				});
			} else {
				window.getSelection().removeAllRanges();
			}
		} catch (err) {
		}
	},

	_dragStarted: function (fallback, evt) {
		let _this = this;
		awaitingDragStarted = false;
		if (rootEl && dragEl) {
			pluginEvent('dragStarted', this, { evt });

			if (this.nativeDraggable) {
				on(document, 'dragover', _checkOutsideTargetEl);
			}
			let options = this.options;

			// Apply effect
			!fallback && toggleClass(dragEl, options.dragClass, false);
			toggleClass(dragEl, options.ghostClass, true);

			Sortable.active = this;

			fallback && this._appendGhost();

			// Drag start event
			_dispatchEvent({
				sortable: this,
				name: 'start',
				originalEvent: evt
			});
		} else {
			this._nulling();
		}
	},

	_emulateDragOver: function () {
		if (touchEvt) {
			this._lastX = touchEvt.clientX;
			this._lastY = touchEvt.clientY;

			_hideGhostForTarget();

			let target = document.elementFromPoint(touchEvt.clientX, touchEvt.clientY);
			let parent = target;

			while (target && target.shadowRoot) {
				target = target.shadowRoot.elementFromPoint(touchEvt.clientX, touchEvt.clientY);
				if (target === parent) break;
				parent = target;
			}

			dragEl.parentNode[expando]._isOutsideThisEl(target);

			if (parent) {
				do {
					if (parent[expando]) {
						let inserted;

						inserted = parent[expando]._onDragOver({
							clientX: touchEvt.clientX,
							clientY: touchEvt.clientY,
							target: target,
							rootEl: parent
						});

						if (inserted && !this.options.dragoverBubble) {
							break;
						}
					}

					target = parent; // store last element
				}
				/* jshint boss:true */
				while (parent = getParentOrHost(parent));
			}

			_unhideGhostForTarget();
		}
	},


	_onTouchMove: function (/**TouchEvent*/evt) {
		if (tapEvt) {
			let	options = this.options,
				fallbackTolerance = options.fallbackTolerance,
				fallbackOffset = options.fallbackOffset,
				touch = evt.touches ? evt.touches[0] : evt,
				ghostMatrix = ghostEl && matrix(ghostEl, true),
				scaleX = ghostEl && ghostMatrix && ghostMatrix.a,
				scaleY = ghostEl && ghostMatrix && ghostMatrix.d,
				relativeScrollOffset = PositionGhostAbsolutely && ghostRelativeParent && getRelativeScrollOffset(ghostRelativeParent),
				dx = ((touch.clientX - tapEvt.clientX)
						+ fallbackOffset.x) / (scaleX || 1)
						+ (relativeScrollOffset ? (relativeScrollOffset[0] - ghostRelativeParentInitialScroll[0]) : 0) / (scaleX || 1),
				dy = ((touch.clientY - tapEvt.clientY)
						+ fallbackOffset.y) / (scaleY || 1)
						+ (relativeScrollOffset ? (relativeScrollOffset[1] - ghostRelativeParentInitialScroll[1]) : 0) / (scaleY || 1);

			// only set the status to dragging, when we are actually dragging
			if (!Sortable.active && !awaitingDragStarted) {
				if (fallbackTolerance &&
					Math.max(Math.abs(touch.clientX - this._lastX), Math.abs(touch.clientY - this._lastY)) < fallbackTolerance
				) {
					return;
				}
				this._onDragStart(evt, true);
			}

			if (ghostEl) {
				if (ghostMatrix) {
					ghostMatrix.e += dx - (lastDx || 0);
					ghostMatrix.f += dy - (lastDy || 0);
				} else {
					ghostMatrix = {
						a: 1,
						b: 0,
						c: 0,
						d: 1,
						e: dx,
						f: dy
					};
				}

				let cssMatrix = `matrix(${ghostMatrix.a},${ghostMatrix.b},${ghostMatrix.c},${ghostMatrix.d},${ghostMatrix.e},${ghostMatrix.f})`;

				css(ghostEl, 'webkitTransform', cssMatrix);
				css(ghostEl, 'mozTransform', cssMatrix);
				css(ghostEl, 'msTransform', cssMatrix);
				css(ghostEl, 'transform', cssMatrix);

				lastDx = dx;
				lastDy = dy;

				touchEvt = touch;
			}

			evt.cancelable && evt.preventDefault();
		}
	},

	_appendGhost: function () {
		// Bug if using scale(): https://stackoverflow.com/questions/2637058
		// Not being adjusted for
		if (!ghostEl) {
			let container = this.options.fallbackOnBody ? document.body : rootEl,
				rect = getRect(dragEl, true, PositionGhostAbsolutely, true, container),
				options = this.options;

			// Position absolutely
			if (PositionGhostAbsolutely) {
				// Get relatively positioned parent
				ghostRelativeParent = container;

				while (
					css(ghostRelativeParent, 'position') === 'static' &&
					css(ghostRelativeParent, 'transform') === 'none' &&
					ghostRelativeParent !== document
				) {
					ghostRelativeParent = ghostRelativeParent.parentNode;
				}

				if (ghostRelativeParent !== document.body && ghostRelativeParent !== document.documentElement) {
					if (ghostRelativeParent === document) ghostRelativeParent = getWindowScrollingElement();

					rect.top += ghostRelativeParent.scrollTop;
					rect.left += ghostRelativeParent.scrollLeft;
				} else {
					ghostRelativeParent = getWindowScrollingElement();
				}
				ghostRelativeParentInitialScroll = getRelativeScrollOffset(ghostRelativeParent);
			}


			ghostEl = dragEl.cloneNode(true);

			toggleClass(ghostEl, options.ghostClass, false);
			toggleClass(ghostEl, options.fallbackClass, true);
			toggleClass(ghostEl, options.dragClass, true);

			css(ghostEl, 'transition', '');
			css(ghostEl, 'transform', '');

			css(ghostEl, 'box-sizing', 'border-box');
			css(ghostEl, 'margin', 0);
			css(ghostEl, 'top', rect.top);
			css(ghostEl, 'left', rect.left);
			css(ghostEl, 'width', rect.width);
			css(ghostEl, 'height', rect.height);
			css(ghostEl, 'opacity', '0.8');
			css(ghostEl, 'position', (PositionGhostAbsolutely ? 'absolute' : 'fixed'));
			css(ghostEl, 'zIndex', '100000');
			css(ghostEl, 'pointerEvents', 'none');


			Sortable.ghost = ghostEl;

			container.appendChild(ghostEl);

			// Set transform-origin
			css(ghostEl, 'transform-origin', (tapDistanceLeft / parseInt(ghostEl.style.width) * 100) + '% ' + (tapDistanceTop / parseInt(ghostEl.style.height) * 100) + '%');
		}
	},

	_onDragStart: function (/**Event*/evt, /**boolean*/fallback) {
		let _this = this;
		let dataTransfer = evt.dataTransfer;
		let options = _this.options;

		pluginEvent('dragStart', this, { evt });
		if (Sortable.eventCanceled) {
			this._onDrop();
			return;
		}

		pluginEvent('setupClone', this);
		if (!Sortable.eventCanceled) {
			cloneEl = clone(dragEl);
			cloneEl.removeAttribute("id");
			cloneEl.draggable = false;
			cloneEl.style['will-change'] = '';

			this._hideClone();

			toggleClass(cloneEl, this.options.chosenClass, false);
			Sortable.clone = cloneEl;
		}


		// #1143: IFrame support workaround
		_this.cloneId = _nextTick(function() {
			pluginEvent('clone', _this);
			if (Sortable.eventCanceled) return;

			if (!_this.options.removeCloneOnHide) {
				rootEl.insertBefore(cloneEl, dragEl);
			}
			_this._hideClone();

			_dispatchEvent({
				sortable: _this,
				name: 'clone'
			});
		});


		!fallback && toggleClass(dragEl, options.dragClass, true);

		// Set proper drop events
		if (fallback) {
			ignoreNextClick = true;
			_this._loopId = setInterval(_this._emulateDragOver, 50);
		} else {
			// Undo what was set in _prepareDragStart before drag started
			off(document, 'mouseup', _this._onDrop);
			off(document, 'touchend', _this._onDrop);
			off(document, 'touchcancel', _this._onDrop);

			if (dataTransfer) {
				dataTransfer.effectAllowed = 'move';
				options.setData && options.setData.call(_this, dataTransfer, dragEl);
			}

			on(document, 'drop', _this);

			// #1276 fix:
			css(dragEl, 'transform', 'translateZ(0)');
		}

		awaitingDragStarted = true;

		_this._dragStartId = _nextTick(_this._dragStarted.bind(_this, fallback, evt));
		on(document, 'selectstart', _this);

		moved = true;

		window.getSelection().removeAllRanges();

		if (Safari) {
			css(document.body, 'user-select', 'none');
		}
	},


	// Returns true - if no further action is needed (either inserted or another condition)
	_onDragOver: function (/**Event*/evt) {
		let el = this.el,
			target = evt.target,
			dragRect,
			targetRect,
			revert,
			options = this.options,
			group = options.group,
			activeSortable = Sortable.active,
			isOwner = (activeGroup === group),
			canSort = options.sort,
			fromSortable = (putSortable || activeSortable),
			vertical,
			_this = this,
			completedFired = false;

		if (_silent) return;

		// Virtual adapter mode routes over detection through the global
		// key/offset engine instead of moving recycled DOM nodes.
		if (virtualSession && virtualSession.active && this._virtualAdapter) {
			return virtualHandleDragOver(this, evt);
		}

		function dragOverEvent(name, extra) {
			pluginEvent(name, _this, {
				evt,
				isOwner,
				axis: vertical ? 'vertical' : 'horizontal',
				revert,
				dragRect,
				targetRect,
				canSort,
				fromSortable,
				target,
				completed,
				onMove(target, after) {
					return onMove(rootEl, el, dragEl, dragRect, target, getRect(target), evt, after);
				},
				changed,
				...extra
			});
		}

		// Capture animation state
		function capture() {
			dragOverEvent('dragOverAnimationCapture');

			_this.captureAnimationState();
			if (_this !== fromSortable) {
				fromSortable.captureAnimationState();
			}
		}

		// Return invocation when dragEl is inserted (or completed)
		function completed(insertion) {
			dragOverEvent('dragOverCompleted', { insertion });

			if (insertion) {
				// Clones must be hidden before folding animation to capture dragRectAbsolute properly
				if (isOwner) {
					activeSortable._hideClone();
				} else {
					activeSortable._showClone(_this);
				}

				if (_this !== fromSortable) {
					// Set ghost class to new sortable's ghost class
					toggleClass(dragEl, putSortable ? putSortable.options.ghostClass : activeSortable.options.ghostClass, false);
					toggleClass(dragEl, options.ghostClass, true);
				}

				if (putSortable !== _this && _this !== Sortable.active) {
					putSortable = _this;
				} else if (_this === Sortable.active && putSortable) {
					putSortable = null;
				}

				// Animation
				if (fromSortable === _this) {
					_this._ignoreWhileAnimating = target;
				}
				_this.animateAll(function() {
					dragOverEvent('dragOverAnimationComplete');
					_this._ignoreWhileAnimating = null;
				});
				if (_this !== fromSortable) {
					fromSortable.animateAll();
					fromSortable._ignoreWhileAnimating = null;
				}
			}


			// Null lastTarget if it is not inside a previously swapped element
			if ((target === dragEl && !dragEl.animated) || (target === el && !target.animated)) {
				lastTarget = null;
			}

			// no bubbling and not fallback
			if (!options.dragoverBubble && !evt.rootEl && target !== document) {
				dragEl.parentNode[expando]._isOutsideThisEl(evt.target);

				// Do not detect for empty insert if already inserted
				!insertion && nearestEmptyInsertDetectEvent(evt);
			}

			!options.dragoverBubble && evt.stopPropagation && evt.stopPropagation();

			return (completedFired = true);
		}

		// Call when dragEl has been inserted
		function changed() {
			newIndex = index(dragEl);
			newDraggableIndex = index(dragEl, options.draggable);
			_dispatchEvent({
				sortable: _this,
				name: 'change',
				toEl: el,
				newIndex,
				newDraggableIndex,
				originalEvent: evt
			});
		}


		if (evt.preventDefault !== void 0) {
			evt.cancelable && evt.preventDefault();
		}


		target = closest(target, options.draggable, el, true);

		dragOverEvent('dragOver');
		if (Sortable.eventCanceled) return completedFired;

		if (
			dragEl.contains(evt.target) ||
			target.animated && target.animatingX && target.animatingY ||
			_this._ignoreWhileAnimating === target
		) {
			return completed(false);
		}

		ignoreNextClick = false;

		if (activeSortable && !options.disabled &&
			(isOwner
				? canSort || (revert = parentEl !== rootEl) // Reverting item into the original list
				: (
					putSortable === this ||
					(
						(this.lastPutMode = activeGroup.checkPull(this, activeSortable, dragEl, evt)) &&
						group.checkPut(this, activeSortable, dragEl, evt)
					)
				)
			)
		) {
			vertical = this._getDirection(evt, target) === 'vertical';

			dragRect = getRect(dragEl);

			dragOverEvent('dragOverValid');
			if (Sortable.eventCanceled) return completedFired;

			if (revert) {
				parentEl = rootEl; // actualization
				capture();

				this._hideClone();

				dragOverEvent('revert');

				if (!Sortable.eventCanceled) {
					if (nextEl) {
						rootEl.insertBefore(dragEl, nextEl);
					} else {
						rootEl.appendChild(dragEl);
					}
				}

				return completed(true);
			}

			let elLastChild = lastChild(el, options.draggable);

			if (!elLastChild || _ghostIsLast(evt, vertical, this) && !elLastChild.animated) {
				// Insert to end of list

				// If already at end of list: Do not insert
				if (elLastChild === dragEl) {
					return completed(false);
				}

				// if there is a last element, it is the target
				if (elLastChild && el === evt.target) {
					target = elLastChild;
				}

				if (target) {
					targetRect = getRect(target);
				}

				if (onMove(rootEl, el, dragEl, dragRect, target, targetRect, evt, !!target) !== false) {
					capture();
					if (elLastChild && elLastChild.nextSibling) { // the last draggable element is not the last node
						el.insertBefore(dragEl, elLastChild.nextSibling);
					}
					else {
						el.appendChild(dragEl);
					}
					parentEl = el; // actualization

					changed();
					return completed(true);
				}
			}
			else if (elLastChild && _ghostIsFirst(evt, vertical, this)) {
				// Insert to start of list
				let firstChild = getChild(el, 0, options, true);
				if (firstChild === dragEl) {
					return completed(false);
				}
				target = firstChild;
				targetRect = getRect(target);

				if (onMove(rootEl, el, dragEl, dragRect, target, targetRect, evt, false) !== false) {
					capture();
					el.insertBefore(dragEl, firstChild);
					parentEl = el; // actualization

					changed();
					return completed(true);
				}
			}
			else if (target.parentNode === el) {
				targetRect = getRect(target);
				let direction = 0,
					targetBeforeFirstSwap,
					differentLevel = dragEl.parentNode !== el,
					differentRowCol = !_dragElInRowColumn(dragEl.animated && dragEl.toRect || dragRect, target.animated && target.toRect || targetRect, vertical),
					side1 = vertical ? 'top' : 'left',
					scrolledPastTop = isScrolledPast(target, 'top', 'top') || isScrolledPast(dragEl, 'top', 'top'),
					scrollBefore = scrolledPastTop ? scrolledPastTop.scrollTop : void 0;


				if (lastTarget !== target) {
					targetBeforeFirstSwap = targetRect[side1];
					pastFirstInvertThresh = false;
					isCircumstantialInvert = (!differentRowCol && options.invertSwap) || differentLevel;
				}

				direction = _getSwapDirection(
					evt, target, targetRect, vertical,
					differentRowCol ? 1 : options.swapThreshold,
					options.invertedSwapThreshold == null ? options.swapThreshold : options.invertedSwapThreshold,
					isCircumstantialInvert,
					lastTarget === target
				);

				let sibling;

				if (direction !== 0) {
					// Check if target is beside dragEl in respective direction (ignoring hidden elements)
					let dragIndex = index(dragEl);

					do {
						dragIndex -= direction;
						sibling = parentEl.children[dragIndex];
					} while (sibling && (css(sibling, 'display') === 'none' || sibling === ghostEl));
				}
				// If dragEl is already beside target: Do not insert
				if (
					direction === 0 ||
					sibling === target
				) {
					return completed(false);
				}

				lastTarget = target;

				lastDirection = direction;

				let nextSibling = target.nextElementSibling,
					after = false;

				after = direction === 1;

				let moveVector = onMove(rootEl, el, dragEl, dragRect, target, targetRect, evt, after);

				if (moveVector !== false) {
					if (moveVector === 1 || moveVector === -1) {
						after = (moveVector === 1);
					}

					_silent = true;
					setTimeout(_unsilent, 30);

					capture();

					if (after && !nextSibling) {
						el.appendChild(dragEl);
					} else {
						target.parentNode.insertBefore(dragEl, after ? nextSibling : target);
					}

					// Undo chrome's scroll adjustment (has no effect on other browsers)
					if (scrolledPastTop) {
						scrollBy(scrolledPastTop, 0, scrollBefore - scrolledPastTop.scrollTop);
					}

					parentEl = dragEl.parentNode; // actualization

					// must be done before animation
					if (targetBeforeFirstSwap !== undefined && !isCircumstantialInvert) {
						targetMoveDistance = Math.abs(targetBeforeFirstSwap - getRect(target)[side1]);
					}
					changed();

					return completed(true);
				}
			}

			if (el.contains(dragEl)) {
				return completed(false);
			}
		}

		return false;
	},

	_ignoreWhileAnimating: null,

	_offMoveEvents: function() {
		off(document, 'mousemove', this._onTouchMove);
		off(document, 'touchmove', this._onTouchMove);
		off(document, 'pointermove', this._onTouchMove);
		off(document, 'dragover', nearestEmptyInsertDetectEvent);
		off(document, 'mousemove', nearestEmptyInsertDetectEvent);
		off(document, 'touchmove', nearestEmptyInsertDetectEvent);
	},

	_offUpEvents: function () {
		let ownerDocument = this.el.ownerDocument;

		off(ownerDocument, 'mouseup', this._onDrop);
		off(ownerDocument, 'touchend', this._onDrop);
		off(ownerDocument, 'pointerup', this._onDrop);
		off(ownerDocument, 'pointercancel', this._onDrop);
		off(ownerDocument, 'touchcancel', this._onDrop);
		off(document, 'selectstart', this);
	},

	_onDrop: function (/**Event*/evt) {
		// Virtual adapter mode owns commit/cancel for the key-identity session.
		if (virtualSession && virtualSession.active && virtualSession.source === this) {
			return virtualHandleDrop(this, evt);
		}

		let el = this.el,
			options = this.options;

		// Get the index of the dragged element within its parent
		newIndex = index(dragEl);
		newDraggableIndex = index(dragEl, options.draggable);

		pluginEvent('drop', this, {
			evt
		});

		parentEl = dragEl && dragEl.parentNode;

		// Get again after plugin event
		newIndex = index(dragEl);
		newDraggableIndex = index(dragEl, options.draggable);

		if (Sortable.eventCanceled) {
			this._nulling();
			return;
		}

		awaitingDragStarted = false;
		isCircumstantialInvert = false;
		pastFirstInvertThresh = false;

		clearInterval(this._loopId);

		clearTimeout(this._dragStartTimer);

		_cancelNextTick(this.cloneId);
		_cancelNextTick(this._dragStartId);

		// Unbind events
		if (this.nativeDraggable) {
			off(document, 'drop', this);
			off(el, 'dragstart', this._onDragStart);
		}
		this._offMoveEvents();
		this._offUpEvents();


		if (Safari) {
			css(document.body, 'user-select', '');
		}

		css(dragEl, 'transform', '');

		if (evt) {
			if (moved) {
				evt.cancelable && evt.preventDefault();
				!options.dropBubble && evt.stopPropagation();
			}

			ghostEl && ghostEl.parentNode && ghostEl.parentNode.removeChild(ghostEl);

			if (rootEl === parentEl || (putSortable && putSortable.lastPutMode !== 'clone')) {
				// Remove clone(s)
				cloneEl && cloneEl.parentNode && cloneEl.parentNode.removeChild(cloneEl);
			}

			if (dragEl) {
				if (this.nativeDraggable) {
					off(dragEl, 'dragend', this);
				}

				_disableDraggable(dragEl);
				dragEl.style['will-change'] = '';

				// Remove classes
				// ghostClass is added in dragStarted
				if (moved && !awaitingDragStarted) {
					toggleClass(dragEl, putSortable ? putSortable.options.ghostClass : this.options.ghostClass, false);
				}
				toggleClass(dragEl, this.options.chosenClass, false);

				// Drag stop event
				_dispatchEvent({
					sortable: this,
					name: 'unchoose',
					toEl: parentEl,
					newIndex: null,
					newDraggableIndex: null,
					originalEvent: evt
				});


				if (rootEl !== parentEl) {

					if (newIndex >= 0) {
						// Add event
						_dispatchEvent({
							rootEl: parentEl,
							name: 'add',
							toEl: parentEl,
							fromEl: rootEl,
							originalEvent: evt
						});

						// Remove event
						_dispatchEvent({
							sortable: this,
							name: 'remove',
							toEl: parentEl,
							originalEvent: evt
						});

						// drag from one list and drop into another
						_dispatchEvent({
							rootEl: parentEl,
							name: 'sort',
							toEl: parentEl,
							fromEl: rootEl,
							originalEvent: evt
						});

						_dispatchEvent({
							sortable: this,
							name: 'sort',
							toEl: parentEl,
							originalEvent: evt
						});
					}

					putSortable && putSortable.save();
				} else {
					if (newIndex !== oldIndex) {
						if (newIndex >= 0) {
							// drag & drop within the same list
							_dispatchEvent({
								sortable: this,
								name: 'update',
								toEl: parentEl,
								originalEvent: evt
							});

							_dispatchEvent({
								sortable: this,
								name: 'sort',
								toEl: parentEl,
								originalEvent: evt
							});
						}
					}
				}

				if (Sortable.active) {
					/* jshint eqnull:true */
					if (newIndex == null || newIndex === -1) {
						newIndex = oldIndex;
						newDraggableIndex = oldDraggableIndex;
					}

					_dispatchEvent({
						sortable: this,
						name: 'end',
						toEl: parentEl,
						originalEvent: evt
					});

					// Save sorting
					this.save();
				}
			}

		}
		this._nulling();
	},

	_nulling: function() {
		pluginEvent('nulling', this);

		rootEl =
		dragEl =
		parentEl =
		ghostEl =
		nextEl =
		cloneEl =
		lastDownEl =
		cloneHidden =

		tapEvt =
		touchEvt =

		moved =
		newIndex =
		newDraggableIndex =
		oldIndex =
		oldDraggableIndex =

		lastTarget =
		lastDirection =

		putSortable =
		activeGroup =
		Sortable.dragged =
		Sortable.ghost =
		Sortable.clone =
		Sortable.active = null;

		let el = this.el;
		savedInputChecked.forEach(function (checkEl) {
			if (el.contains(checkEl)) {
				checkEl.checked = true;
			}
		});

		savedInputChecked.length =
		lastDx =
		lastDy = 0;
	},

	handleEvent: function (/**Event*/evt) {
		switch (evt.type) {
			case 'drop':
			case 'dragend':
				this._onDrop(evt);
				break;

			case 'dragenter':
			case 'dragover':
				if (dragEl) {
					this._onDragOver(evt);
					_globalDragOver(evt);
				}
				break;

			case 'selectstart':
				evt.preventDefault();
				break;
		}
	},


	/**
	 * Serializes the item into an array of string.
	 * @returns {String[]}
	 */
	toArray: function () {
		let order = [],
			el,
			children = this.el.children,
			i = 0,
			n = children.length,
			options = this.options;

		for (; i < n; i++) {
			el = children[i];
			if (closest(el, options.draggable, this.el, false)) {
				order.push(el.getAttribute(options.dataIdAttr) || _generateId(el));
			}
		}

		return order;
	},


	/**
	 * Sorts the elements according to the array.
	 * @param  {String[]}  order  order of the items
	 */
	sort: function (order, useAnimation) {
		let items = {}, rootEl = this.el;

		this.toArray().forEach(function (id, i) {
			let el = rootEl.children[i];

			if (closest(el, this.options.draggable, rootEl, false)) {
				items[id] = el;
			}
		}, this);

		useAnimation && this.captureAnimationState();
		order.forEach(function (id) {
			if (items[id]) {
				rootEl.removeChild(items[id]);
				rootEl.appendChild(items[id]);
			}
		});
		useAnimation && this.animateAll();
	},


	/**
	 * Save the current sorting
	 */
	save: function () {
		let store = this.options.store;
		store && store.set && store.set(this);
	},


	/**
	 * For each element in the set, get the first element that matches the selector by testing the element itself and traversing up through its ancestors in the DOM tree.
	 * @param   {HTMLElement}  el
	 * @param   {String}       [selector]  default: `options.draggable`
	 * @returns {HTMLElement|null}
	 */
	closest: function (el, selector) {
		return closest(el, selector || this.options.draggable, this.el, false);
	},


	/**
	 * Set/get option
	 * @param   {string} name
	 * @param   {*}      [value]
	 * @returns {*}
	 */
	option: function (name, value) {
		let options = this.options;

		if (value === void 0) {
			return options[name];
		} else {
			let modifiedValue = PluginManager.modifyOption(this, name, value);
			if (typeof modifiedValue !== 'undefined') {
				options[name] = modifiedValue;
			} else {
				options[name] = value;
			}

			if (name === 'group') {
				_prepareGroup(options);
			}
		}
	},


	/**
	 * Destroy
	 */
	destroy: function () {
		pluginEvent('destroy', this);
		let el = this.el;

		el[expando] = null;

		off(el, 'mousedown', this._onTapStart);
		off(el, 'touchstart', this._onTapStart);
		off(el, 'pointerdown', this._onTapStart);

		if (this.nativeDraggable) {
			off(el, 'dragover', this);
			off(el, 'dragenter', this);
		}
		// Remove draggable attributes
		Array.prototype.forEach.call(el.querySelectorAll('[draggable]'), function (el) {
			el.removeAttribute('draggable');
		});

		this._onDrop();

		this._disableDelayedDragEvents();

		sortables.splice(sortables.indexOf(this.el), 1);

		this.el = el = null;
	},

	_hideClone: function() {
		if (!cloneHidden) {
			pluginEvent('hideClone', this);
			if (Sortable.eventCanceled) return;


			css(cloneEl, 'display', 'none');
			if (this.options.removeCloneOnHide && cloneEl.parentNode) {
				cloneEl.parentNode.removeChild(cloneEl);
			}
			cloneHidden = true;
		}
	},

	_showClone: function(putSortable) {
		if (putSortable.lastPutMode !== 'clone') {
			this._hideClone();
			return;
		}


		if (cloneHidden) {
			pluginEvent('showClone', this);
			if (Sortable.eventCanceled) return;

			// show clone at dragEl or original position
			if (dragEl.parentNode == rootEl && !this.options.group.revertClone) {
				rootEl.insertBefore(cloneEl, dragEl);
			} else if (nextEl) {
				rootEl.insertBefore(cloneEl, nextEl);
			} else {
				rootEl.appendChild(cloneEl);
			}

			if (this.options.group.revertClone) {
				this.animate(dragEl, cloneEl);
			}

			css(cloneEl, 'display', '');
			cloneHidden = false;
		}
	}
};

function _globalDragOver(/**Event*/evt) {
	if (evt.dataTransfer) {
		evt.dataTransfer.dropEffect = 'move';
	}
	evt.cancelable && evt.preventDefault();
}

function onMove(fromEl, toEl, dragEl, dragRect, targetEl, targetRect, originalEvent, willInsertAfter) {
	let evt,
		sortable = fromEl[expando],
		onMoveFn = sortable.options.onMove,
		retVal;
	// Support for new CustomEvent feature
	if (window.CustomEvent && !IE11OrLess && !Edge) {
		evt = new CustomEvent('move', {
			bubbles: true,
			cancelable: true
		});
	} else {
		evt = document.createEvent('Event');
		evt.initEvent('move', true, true);
	}

	evt.to = toEl;
	evt.from = fromEl;
	evt.dragged = dragEl;
	evt.draggedRect = dragRect;
	evt.related = targetEl || toEl;
	evt.relatedRect = targetRect || getRect(toEl);
	evt.willInsertAfter = willInsertAfter;

	evt.originalEvent = originalEvent;

	fromEl.dispatchEvent(evt);

	if (onMoveFn) {
		retVal = onMoveFn.call(sortable, evt, originalEvent);
	}

	return retVal;
}

function _disableDraggable(el) {
	el.draggable = false;
}

function _unsilent() {
	_silent = false;
}

function _ghostIsFirst(evt, vertical, sortable) {
	let firstElRect = getRect(getChild(sortable.el, 0, sortable.options, true));
	const childContainingRect = getChildContainingRectFromElement(sortable.el, sortable.options, ghostEl);
	const spacer = 10;

	return vertical ?
		(evt.clientX < childContainingRect.left - spacer || evt.clientY < firstElRect.top && evt.clientX < firstElRect.right) :
		(evt.clientY < childContainingRect.top - spacer || evt.clientY < firstElRect.bottom && evt.clientX < firstElRect.left)
}

function _ghostIsLast(evt, vertical, sortable) {
	const lastElRect = getRect(lastChild(sortable.el, sortable.options.draggable));
	const childContainingRect = getChildContainingRectFromElement(sortable.el, sortable.options, ghostEl);
	const spacer = 10;

	return vertical ?
		(evt.clientX > childContainingRect.right + spacer || evt.clientY > lastElRect.bottom && evt.clientX > lastElRect.left) :
		(evt.clientY > childContainingRect.bottom + spacer || evt.clientX > lastElRect.right && evt.clientY > lastElRect.top);
}

function _getSwapDirection(evt, target, targetRect, vertical, swapThreshold, invertedSwapThreshold, invertSwap, isLastTarget) {
	let mouseOnAxis = vertical ? evt.clientY : evt.clientX,
		targetLength = vertical ? targetRect.height : targetRect.width,
		targetS1 = vertical ? targetRect.top : targetRect.left,
		targetS2 = vertical ? targetRect.bottom : targetRect.right,
		invert = false;


	if (!invertSwap) {
		// Never invert or create dragEl shadow when target movemenet causes mouse to move past the end of regular swapThreshold
		if (isLastTarget && targetMoveDistance < targetLength * swapThreshold) { // multiplied only by swapThreshold because mouse will already be inside target by (1 - threshold) * targetLength / 2
			// check if past first invert threshold on side opposite of lastDirection
			if (!pastFirstInvertThresh &&
				(lastDirection === 1 ?
					(
						mouseOnAxis > targetS1 + targetLength * invertedSwapThreshold / 2
					) :
					(
						mouseOnAxis < targetS2 - targetLength * invertedSwapThreshold / 2
					)
				)
			)
			{
				// past first invert threshold, do not restrict inverted threshold to dragEl shadow
				pastFirstInvertThresh = true;
			}

			if (!pastFirstInvertThresh) {
				// dragEl shadow (target move distance shadow)
				if (
					lastDirection === 1 ?
					(
						mouseOnAxis < targetS1 + targetMoveDistance // over dragEl shadow
					) :
					(
						mouseOnAxis > targetS2 - targetMoveDistance
					)
				)
				{
					return -lastDirection;
				}
			} else {
				invert = true;
			}
		} else {
			// Regular
			if (
				mouseOnAxis > targetS1 + (targetLength * (1 - swapThreshold) / 2) &&
				mouseOnAxis < targetS2 - (targetLength * (1 - swapThreshold) / 2)
			) {
				return _getInsertDirection(target);
			}
		}
	}

	invert = invert || invertSwap;

	if (invert) {
		// Invert of regular
		if (
			mouseOnAxis < targetS1 + (targetLength * invertedSwapThreshold / 2) ||
			mouseOnAxis > targetS2 - (targetLength * invertedSwapThreshold / 2)
		)
		{
			return ((mouseOnAxis > targetS1 + targetLength / 2) ? 1 : -1);
		}
	}

	return 0;
}

/**
 * Gets the direction dragEl must be swapped relative to target in order to make it
 * seem that dragEl has been "inserted" into that element's position
 * @param  {HTMLElement} target       The target whose position dragEl is being inserted at
 * @return {Number}                   Direction dragEl must be swapped
 */
function _getInsertDirection(target) {
	if (index(dragEl) < index(target)) {
		return 1;
	} else {
		return -1;
	}
}


/**
 * Generate id
 * @param   {HTMLElement} el
 * @returns {String}
 * @private
 */
function _generateId(el) {
	let str = el.tagName + el.className + el.src + el.href + el.textContent,
		i = str.length,
		sum = 0;

	while (i--) {
		sum += str.charCodeAt(i);
	}

	return sum.toString(36);
}

function _saveInputCheckedState(root) {
	savedInputChecked.length = 0;

	let inputs = root.getElementsByTagName('input');
	let idx = inputs.length;

	while (idx--) {
		let el = inputs[idx];
		el.checked && savedInputChecked.push(el);
	}
}

function _nextTick(fn) {
	return setTimeout(fn, 0);
}

function _cancelNextTick(id) {
	return clearTimeout(id);
}

// Fixed #973:
if (documentExists) {
	on(document, 'touchmove', function(evt) {
		if ((Sortable.active || awaitingDragStarted) && evt.cancelable) {
			evt.preventDefault();
		}
	});
}


// Export utils
Sortable.utils = {
	on,
	off,
	css,
	find,
	is: function (el, selector) {
		return !!closest(el, selector, el, false);
	},
	extend,
	throttle,
	closest,
	toggleClass,
	clone,
	index,
	nextTick: _nextTick,
	cancelNextTick: _cancelNextTick,
	detectDirection: _detectDirection,
	getChild,
	expando
};


/**
 * Get the Sortable instance of an element
 * @param  {HTMLElement} element The element
 * @return {Sortable|undefined}         The instance of Sortable
 */
Sortable.get = function(element) {
	return element[expando];
};

/**
 * Current virtual-adapter drag session (null when no virtual drag is active).
 * Exposed for application debugging and regression tests.
 * @return {Object|null}
 */
Sortable.getVirtualSession = function() {
	return virtualSession;
};

/**
 * Mount a plugin to Sortable
 * @param  {...SortablePlugin|SortablePlugin[]} plugins       Plugins being mounted
 */
Sortable.mount = function(...plugins) {
	if (plugins[0].constructor === Array) plugins = plugins[0];

	plugins.forEach((plugin) => {
		if (!plugin.prototype || !plugin.prototype.constructor) {
			throw `Sortable: Mounted plugin must be a constructor function, not ${ {}.toString.call(plugin) }`;
		}
		if (plugin.utils) Sortable.utils = { ...Sortable.utils, ...plugin.utils };

		PluginManager.mount(plugin);
	});
};



/**
 * Create sortable instance
 * @param {HTMLElement}  el
 * @param {Object}      [options]
 */
Sortable.create = function (el, options) {
	return new Sortable(el, options);
};


// Export
Sortable.version = version;


export default Sortable;
