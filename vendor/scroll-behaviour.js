(function (global, factory) {
	typeof exports === 'object' && typeof module !== 'undefined' ? factory(exports) :
	typeof define === 'function' && define.amd ? define(['exports'], factory) :
	(factory((global.MobileDragDrop = global.MobileDragDrop || {})));
}(this, (function (exports) { 'use strict';

function isTopLevelEl(el) {
    return (el === document.body || el === document.documentElement);
}
function getElementViewportOffset(el, axis) {
    var offset;
    if (isTopLevelEl(el)) {
        offset = (axis === 0) ? el.clientLeft : el.clientTop;
    }
    else {
        var bounds = el.getBoundingClientRect();
        offset = (axis === 0) ? bounds.left : bounds.top;
    }
    return offset;
}
function getElementViewportSize(el, axis) {
    var size;
    if (isTopLevelEl(el)) {
        size = (axis === 0) ? window.innerWidth : window.innerHeight;
    }
    else {
        size = (axis === 0) ? el.clientWidth : el.clientHeight;
    }
    return size;
}
function getSetElementScroll(el, axis, scroll) {
    var prop = (axis === 0) ? "scrollLeft" : "scrollTop";
    var isTopLevel = isTopLevelEl(el);
    if (arguments.length === 2) {
        if (isTopLevel) {
            return document.body[prop] || document.documentElement[prop];
        }
        return el[prop];
    }
    if (isTopLevel) {
        document.documentElement[prop] += scroll;
        document.body[prop] += scroll;
    }
    else {
        el[prop] += scroll;
    }
}
function isScrollable(el) {
    var cs = getComputedStyle(el);
    if (el.scrollHeight > el.clientHeight && (cs.overflowY === "scroll" || cs.overflowY === "auto")) {
        return true;
    }
    if (el.scrollWidth > el.clientWidth && (cs.overflowX === "scroll" || cs.overflowX === "auto")) {
        return true;
    }
    return false;
}
function findScrollableParent(el) {
    do {
        if (!el) {
            return undefined;
        }
        if (isScrollable(el)) {
            return el;
        }
        if (el === document.documentElement) {
            return null;
        }
    } while (el = el.parentNode);
    return null;
}
function determineScrollIntention(currentCoordinate, size, threshold) {
    if (currentCoordinate < threshold) {
        return -1;
    }
    else if (size - currentCoordinate < threshold) {
        return 1;
    }
    return 0;
}
function determineDynamicVelocity(scrollIntention, currentCoordinate, size, threshold) {
    if (scrollIntention === -1) {
        return Math.abs(currentCoordinate - threshold);
    }
    else if (scrollIntention === 1) {
        return Math.abs(size - currentCoordinate - threshold);
    }
    return 0;
}
function isScrollEndReached(axis, scrollIntention, scrollBounds) {
    var currentScrollOffset = (axis === 0) ? (scrollBounds.scrollX) : (scrollBounds.scrollY);
    if (scrollIntention === 1) {
        var maxScrollOffset = (axis === 0) ? (scrollBounds.scrollWidth - scrollBounds.width) : (scrollBounds.scrollHeight -
            scrollBounds.height);
        return currentScrollOffset >= maxScrollOffset;
    }
    else if (scrollIntention === -1) {
        return (currentScrollOffset <= 0);
    }
    return true;
}
var _options = {
    threshold: 75,
    velocityFn: function (velocity, threshold) {
        var multiplier = velocity / threshold;
        var easeInCubic = multiplier * multiplier * multiplier;
        return easeInCubic * threshold;
    }
};
var _scrollIntentions = {
    horizontal: 0,
    vertical: 0
};
var _dynamicVelocity = {
    x: 0,
    y: 0
};
var _scrollAnimationFrameId;
var _currentCoordinates;
var _hoveredElement;
var _scrollableParent;
var _translateDragImageFn;
function handleDragImageTranslateOverride(event, currentCoordinates, hoveredElement, translateDragImageFn) {
    _currentCoordinates = currentCoordinates;
    _translateDragImageFn = translateDragImageFn;
    if (_hoveredElement !== hoveredElement) {
        _hoveredElement = hoveredElement;
        _scrollableParent = findScrollableParent(_hoveredElement);
    }
    var performScrollAnimation = updateScrollIntentions(_currentCoordinates, _scrollableParent, _options.threshold, _scrollIntentions, _dynamicVelocity);
    if (performScrollAnimation) {
        scheduleScrollAnimation();
    }
    else if (!!_scrollAnimationFrameId) {
        window.cancelAnimationFrame(_scrollAnimationFrameId);
        _scrollAnimationFrameId = null;
    }
}
function scheduleScrollAnimation() {
    if (!!_scrollAnimationFrameId) {
        return;
    }
    _scrollAnimationFrameId = window.requestAnimationFrame(scrollAnimation);
}
function scrollAnimation() {
    var scrollDiffX = 0, scrollDiffY = 0, isTopLevel = isTopLevelEl(_scrollableParent);
    if (_scrollIntentions.horizontal !== 0) {
        scrollDiffX = Math.round(_options.velocityFn(_dynamicVelocity.x, _options.threshold) * _scrollIntentions.horizontal);
        getSetElementScroll(_scrollableParent, 0, scrollDiffX);
    }
    if (_scrollIntentions.vertical !== 0) {
        scrollDiffY = Math.round(_options.velocityFn(_dynamicVelocity.y, _options.threshold) * _scrollIntentions.vertical);
        getSetElementScroll(_scrollableParent, 1, scrollDiffY);
    }
    if (isTopLevel) {
        _translateDragImageFn(scrollDiffX, scrollDiffY);
    }
    else {
        _translateDragImageFn(0, 0);
    }
    _scrollAnimationFrameId = null;
    if (updateScrollIntentions(_currentCoordinates, _scrollableParent, _options.threshold, _scrollIntentions, _dynamicVelocity)) {
        scheduleScrollAnimation();
    }
}
function updateScrollIntentions(currentCoordinates, scrollableParent, threshold, scrollIntentions, dynamicVelocity) {
    if (!currentCoordinates || !scrollableParent) {
        return false;
    }
    var scrollableParentBounds = {
        x: getElementViewportOffset(scrollableParent, 0),
        y: getElementViewportOffset(scrollableParent, 1),
        width: getElementViewportSize(scrollableParent, 0),
        height: getElementViewportSize(scrollableParent, 1),
        scrollX: getSetElementScroll(scrollableParent, 0),
        scrollY: getSetElementScroll(scrollableParent, 1),
        scrollWidth: scrollableParent.scrollWidth,
        scrollHeight: scrollableParent.scrollHeight
    };
    var currentCoordinatesOffset = {
        x: currentCoordinates.x - scrollableParentBounds.x,
        y: currentCoordinates.y - scrollableParentBounds.y
    };
    scrollIntentions.horizontal = determineScrollIntention(currentCoordinatesOffset.x, scrollableParentBounds.width, threshold);
    scrollIntentions.vertical = determineScrollIntention(currentCoordinatesOffset.y, scrollableParentBounds.height, threshold);
    if (scrollIntentions.horizontal && isScrollEndReached(0, scrollIntentions.horizontal, scrollableParentBounds)) {
        scrollIntentions.horizontal = 0;
    }
    else if (scrollIntentions.horizontal) {
        dynamicVelocity.x = determineDynamicVelocity(scrollIntentions.horizontal, currentCoordinatesOffset.x, scrollableParentBounds.width, threshold);
    }
    if (scrollIntentions.vertical && isScrollEndReached(1, scrollIntentions.vertical, scrollableParentBounds)) {
        scrollIntentions.vertical = 0;
    }
    else if (scrollIntentions.vertical) {
        dynamicVelocity.y = determineDynamicVelocity(scrollIntentions.vertical, currentCoordinatesOffset.y, scrollableParentBounds.height, threshold);
    }
    return !!(scrollIntentions.horizontal || scrollIntentions.vertical);
}
var scrollBehaviourDragImageTranslateOverride = handleDragImageTranslateOverride;

// ---------------------------------------------------------------------------
// Scroll chain override
//
// Unlike the single-container hook above, the chain hook works per axis. Each
// animation frame has one flat `velocity` CSS-pixel budget per active axis;
// the innermost overflow:auto/scroll ancestor whose client edge band contains
// the saved touch point decides direction, then the budget is relayed outward
// through the real DOM ancestor chain to document.scrollingElement. Every layer
// consumes only its own real scroll difference and passes the residual on.
// ---------------------------------------------------------------------------
function isPositiveFiniteNumber(value) {
    return typeof value === "number" && isFinite(value) && value > 0;
}
function createScrollChainOverride(options) {
    var settings = options || {};
    var threshold = isPositiveFiniteNumber(settings.threshold) ? settings.threshold : 60;
    var velocity = isPositiveFiniteNumber(settings.velocity) ? settings.velocity : 16;

    var state = {
        alive: false,
        frameId: null,
        point: null,
        hoveredElement: null
    };

    function rootElement() {
        return document.scrollingElement || document.documentElement;
    }
    function axisScrollProp(axis) {
        return axis === 0 ? "scrollLeft" : "scrollTop";
    }
    function axisClientSizeProp(axis) {
        return axis === 0 ? "clientWidth" : "clientHeight";
    }
    function axisScrollSizeProp(axis) {
        return axis === 0 ? "scrollWidth" : "scrollHeight";
    }
    function axisOverflowValue(el, axis) {
        var cs = getComputedStyle(el);
        return axis === 0 ? cs.overflowX : cs.overflowY;
    }
    function axisOverscrollValue(el, axis) {
        var cs = getComputedStyle(el);
        var value = axis === 0 ? cs.overscrollBehaviorX : cs.overscrollBehaviorY;
        if (!value) {
            value = cs.overscrollBehavior;
        }
        return value;
    }
    function isChainOverflow(value) {
        return value === "auto" || value === "scroll";
    }
    // Border-excluded client box in viewport (client) coordinates. The document
    // root owns the visual viewport box (window.inner*); body is never a second
    // root in standards mode.
    function getClientBox(el, axis) {
        if (el === rootElement()) {
            return axis === 0
                ? { start: 0, size: window.innerWidth }
                : { start: 0, size: window.innerHeight };
        }
        var bounds = el.getBoundingClientRect();
        if (axis === 0) {
            return { start: bounds.left + el.clientLeft, size: el.clientWidth };
        }
        return { start: bounds.top + el.clientTop, size: el.clientHeight };
    }
    // Edge band intention for one axis. The point must be inside the client box;
    // distance to an edge must be strictly smaller than threshold. Overlapping
    // bands pick the nearer edge; an exact tie means no scrolling.
    function determineEdgeIntent(relativeCoordinate, size) {
        if (!isFinite(relativeCoordinate) || !isFinite(size) || size <= 0) {
            return 0;
        }
        if (relativeCoordinate < 0 || relativeCoordinate > size) {
            return 0;
        }
        var distanceToStart = relativeCoordinate;
        var distanceToEnd = size - relativeCoordinate;
        var inStartBand = distanceToStart < threshold;
        var inEndBand = distanceToEnd < threshold;
        if (inStartBand && inEndBand) {
            if (distanceToStart < distanceToEnd) {
                return -1;
            }
            if (distanceToEnd < distanceToStart) {
                return 1;
            }
            return 0;
        }
        if (inStartBand) {
            return -1;
        }
        if (inEndBand) {
            return 1;
        }
        return 0;
    }
    function resolveHitElement(x, y) {
        var hit = null;
        try {
            // The drag image carries pointer-events:none, so it never enters the
            // hit test; elementFromPoint reports the real card/container under
            // the unchanged client touch point.
            hit = document.elementFromPoint(x, y);
        }
        catch (error) {
            hit = null;
        }
        return hit || state.hoveredElement || null;
    }
    // Chain for one axis: every real ancestor whose overflow on this axis is
    // auto/scroll (innermost first), terminating at document.scrollingElement,
    // which is visited exactly once. overflow:hidden ancestors are excluded and
    // body is not appended as a second root.
    function buildChain(hitElement, axis) {
        var chain = [];
        var root = rootElement();
        var el = hitElement;
        while (el && el.nodeType === 1) {
            if (el !== document.body || root === document.body) {
                if (isChainOverflow(axisOverflowValue(el, axis))) {
                    chain.push(el);
                }
            }
            if (el === root) {
                break;
            }
            el = el.parentNode;
        }
        if (chain.indexOf(root) === -1) {
            chain.push(root);
        }
        return chain;
    }
    function evaluateAxis(axis, point) {
        var hitElement = resolveHitElement(point.x, point.y);
        if (!hitElement) {
            return { intent: 0, chain: [], rootDelta: 0 };
        }
        var chain = buildChain(hitElement, axis);
        var innermost = chain[0];
        var box = getClientBox(innermost, axis);
        var coordinate = axis === 0 ? point.x : point.y;
        var intent = determineEdgeIntent(coordinate - box.start, box.size);
        return { intent: intent, chain: chain, rootDelta: 0 };
    }
    // Relay one axis's single frame budget through the chain. Returns the signed
    // real scroll delta consumed by the document root (used for drag-image page
    // compensation).
    function relayAxis(axis, point) {
        var evaluation = evaluateAxis(axis, point);
        var intent = evaluation.intent;
        if (intent === 0) {
            return 0;
        }
        var chain = evaluation.chain;
        var root = rootElement();
        var remainingBudget = velocity;
        var rootDelta = 0;
        for (var i = 0; i < chain.length && remainingBudget > 0; i++) {
            var node = chain[i];
            var prop = axisScrollProp(axis);
            var before = node[prop] || 0;
            var maxScroll = node[axisScrollSizeProp(axis)] - node[axisClientSizeProp(axis)];
            if (!isFinite(maxScroll) || maxScroll < 0) {
                maxScroll = 0;
            }
            var capacity = intent > 0 ? Math.max(0, maxScroll - before) : Math.max(0, before);
            var wanted = Math.min(remainingBudget, capacity);
            if (wanted > 0) {
                node[prop] = before + intent * wanted;
            }
            // Measure the REAL scroll difference: layout clamping or rounding
            // may move the node less than requested; only that difference is
            // consumed and only the leftover is relayed.
            var after = node[prop] || 0;
            var realDelta = after - before;
            var consumed = Math.abs(realDelta);
            if (node === root) {
                rootDelta = realDelta;
            }
            remainingBudget = Math.max(0, remainingBudget - consumed);
            var overscroll = axisOverscrollValue(node, axis);
            if (overscroll === "contain" || overscroll === "none") {
                // A scroll barrier consumes its own available part above and then
                // cuts the residual for this axis; the other axis is handled
                // independently and is unaffected.
                remainingBudget = 0;
            }
        }
        return rootDelta;
    }
    // The production drag image lives directly under body and is positioned in
    // page coordinates by the controller. Only actual document-root scrolling
    // moves it relative to the viewport, so nudge its existing translate by the
    // root's measured delta to keep the original grab point on the same client
    // touch. Inner/outer scrolling does not move a body-level ghost and gets no
    // compensation. We deliberately do not feed these deltas through the
    // controller's translate callback: that callback also shifts the
    // controller's client hit-test hotspot, which must stay at the original
    // touch point for stationary frames.
    function compensateDragImage(rootDeltaX, rootDeltaY) {
        if ((!rootDeltaX || rootDeltaX === 0) && (!rootDeltaY || rootDeltaY === 0)) {
            return;
        }
        var ghost = null;
        try {
            ghost = document.querySelector(".dnd-poly-drag-image");
        }
        catch (error) {
            ghost = null;
        }
        if (!ghost || !ghost.style) {
            return;
        }
        var properties = ["transform", "-webkit-transform"];
        for (var i = 0; i < properties.length; i++) {
            var prop = properties[i];
            var value = ghost.style[prop] || "";
            var match = /translate3d\(\s*(-?\d+(?:\.\d+)?)px\s*,\s*(-?\d+(?:\.\d+)?)px\s*,/.exec(value)
                || /translate\(\s*(-?\d+(?:\.\d+)?)px\s*,\s*(-?\d+(?:\.\d+)?)px\s*\)/.exec(value);
            if (!match) {
                continue;
            }
            var nextX = parseFloat(match[1]) + (rootDeltaX || 0);
            var nextY = parseFloat(match[2]) + (rootDeltaY || 0);
            var suffix = value.replace(/translate3d\([^)]*\)\s*/g, "").replace(/translate\([^)]*\)\s*/g, "");
            ghost.style[prop] = "translate3d(" + nextX + "px," + nextY + "px, 0)" + (suffix ? " " + suffix : "");
        }
    }
    function hasActiveIntent(axis, point) {
        return evaluateAxis(axis, point).intent !== 0;
    }
    function scheduleFrame() {
        if (state.frameId !== null) {
            return;
        }
        state.frameId = window.requestAnimationFrame(runFrame);
    }
    function runFrame() {
        state.frameId = null;
        if (!state.alive || !state.point) {
            return;
        }
        var point = state.point;
        var rootDeltaX = relayAxis(0, point);
        var rootDeltaY = relayAxis(1, point);
        compensateDragImage(rootDeltaX, rootDeltaY);
        // Re-read layout/hit/boxes for the next frame; keep the loop alive only
        // while a fresh edge intention exists on at least one axis.
        if (hasActiveIntent(0, point) || hasActiveIntent(1, point)) {
            scheduleFrame();
        }
    }
    function releaseGesture() {
        state.alive = false;
        state.point = null;
        state.hoveredElement = null;
        if (state.frameId !== null) {
            try {
                window.cancelAnimationFrame(state.frameId);
            }
            catch (error) {
            }
            state.frameId = null;
        }
    }
    function scrollChainOverride(event, currentCoordinates, hoveredElement, translateDragImageFn) {
        // The production controller calls the hook with four undefined/empty
        // arguments when the gesture ends (touchend/touchcancel). Release the
        // frame loop so the next drag starts a fresh chain.
        if (!currentCoordinates || typeof currentCoordinates.x !== "number" || typeof currentCoordinates.y !== "number") {
            releaseGesture();
            return;
        }
        state.alive = true;
        state.point = { x: currentCoordinates.x, y: currentCoordinates.y };
        state.hoveredElement = hoveredElement || null;
        // The callback is part of the shared override signature; chain
        // compensation is handled inside the frame for coordinate stability.
        state.translateDragImageFn = typeof translateDragImageFn === "function" ? translateDragImageFn : null;
        scheduleFrame();
    }
    return scrollChainOverride;
}

exports.scrollBehaviourDragImageTranslateOverride = scrollBehaviourDragImageTranslateOverride;
exports.createScrollChainOverride = createScrollChainOverride;

Object.defineProperty(exports, '__esModule', { value: true });

})));
//# sourceMappingURL=scroll-behaviour.js.map
