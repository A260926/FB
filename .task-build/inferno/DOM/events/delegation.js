"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.syntheticEvents = void 0;
exports.unmountSyntheticEvents = unmountSyntheticEvents;
exports.handleSyntheticEvent = handleSyntheticEvent;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
const common_1 = require("./../utils/common");
const linkEvent_1 = require("./linkEvent");
const ancestry_1 = require("./ancestry");
const delegatedEventNames = [
    'onClick',
    'onDblClick',
    'onFocusIn',
    'onFocusOut',
    'onKeyDown',
    'onKeyPress',
    'onKeyUp',
    'onMouseDown',
    'onMouseMove',
    'onMouseUp',
    'onTouchEnd',
    'onTouchMove',
    'onTouchStart',
];
/*
 * A prop is looked up here once, and its record carries the bookkeeping, so mounting and unmounting
 * a handler does not look the name up again. The table has no prototype: props named like
 * Object.prototype members ("toString", "constructor") are not events, and a name that is not here
 * is a miss without a prototype chain lookup.
 */
exports.syntheticEvents = Object.create(null);
// The same records in bit order, for walking the bits of an $EV
const delegatedEvents = [];
for (let i = 0, len = delegatedEventNames.length; i < len; ++i) {
    const name = delegatedEventNames[i];
    const event = {
        count: 0,
        listener: null,
        type: (0, common_1.normalizeEventName)(name),
        bit: 1 << i,
        prop: '$' + name,
    };
    exports.syntheticEvents[name] = event;
    delegatedEvents.push(event);
}
/*
 * An element keeps its handlers in its own properties, $onClick and so on, and its $EV has a bit
 * set for each event it registered. The element has no spare in-object slots, so the first added
 * property allocates a property array with room for three: $EV and one or two handlers fit there,
 * and the element needs no object of its own for them. A handler property is read only when its
 * bit is set, so only $EV needs a default on Node.prototype, see rendering.ts.
 */
function updateOrAddSyntheticEvent(event, handler, dom) {
    const bits = dom.$EV;
    if ((bits & event.bit) === 0) {
        dom.$EV = bits | event.bit;
        if (++event.count === 1) {
            event.listener = attachEventToDocument(event);
        }
    }
    dom[event.prop] = handler;
}
function releaseDelegatedEvent(event) {
    if (--event.count === 0) {
        document.removeEventListener(event.type, event.listener);
        event.listener = null;
    }
}
function unmountSyntheticEvent(event, dom) {
    const bits = dom.$EV;
    if ((bits & event.bit) !== 0) {
        dom.$EV = bits & ~event.bit;
        releaseDelegatedEvent(event);
        dom[event.prop] = null;
    }
}
// Releases the handlers an unmounted element registered, bits is its $EV and not 0
function unmountSyntheticEvents(dom, bits) {
    dom.$EV = 0;
    // Only the set bits, lowest first: bits & -bits is the lowest one, and clz32 gives its index
    do {
        const event = delegatedEvents[31 - Math.clz32(bits & -bits)];
        bits &= bits - 1;
        releaseDelegatedEvent(event);
        dom[event.prop] = null;
    } while (bits !== 0);
}
function handleSyntheticEvent(event, lastEvent, nextEvent, dom) {
    if ((0, inferno_shared_1.isFunction)(nextEvent)) {
        updateOrAddSyntheticEvent(event, nextEvent, dom);
    }
    else if ((0, linkEvent_1.isLinkEventObject)(nextEvent)) {
        if ((0, common_1.isLastValueSameLinkEvent)(lastEvent, nextEvent)) {
            return;
        }
        updateOrAddSyntheticEvent(event, nextEvent, dom);
    }
    else {
        unmountSyntheticEvent(event, dom);
    }
}
// TODO: When browsers fully support event.composedPath we could loop it through instead of using parentNode property
function getTargetNode(event) {
    return (0, inferno_shared_1.isFunction)(event.composedPath)
        ? event.composedPath()[0]
        : event.target;
}
function dispatchEvents(event, isClick, bit, prop, eventData) {
    const target = getTargetNode(event);
    // Pin the dispatch to the render root that owns the original target. Portal jumps stay inside
    // this source tree, so target containers, other applications and roots rendered into during a
    // handler never join the synthetic chain.
    const dispatchRoot = (0, ancestry_1.getDispatchRoot)(target);
    // Snapshot the full logical chain before any handler runs. A handler may setState and replace
    // the current node, or render synchronously into another root; the running dispatch keeps the
    // ancestry it started with instead of following a mutated tree.
    const chain = [];
    let node = target;
    while (!(0, inferno_shared_1.isNull)(node)) {
        chain.push(node);
        node = (0, ancestry_1.getLogicalParent)(node, dispatchRoot);
    }
    for (let i = 0; i < chain.length; ++i) {
        const dom = chain[i];
        // Html Nodes can be nested fe: span inside button in that scenario browser does not handle disabled attribute on parent,
        // because the event listener is on document.body
        // Don't process clicks on disabled elements
        if (isClick && dom.disabled) {
            return;
        }
        // Nodes without handlers get $EV from Node.prototype. The handler is read only when the bit is
        // set, and then it is a function or a linkEvent object
        if ((dom.$EV & bit) !== 0) {
            const currentEvent = dom[prop];
            // linkEvent object
            eventData.dom = dom;
            if (currentEvent.event) {
                currentEvent.event(currentEvent.data, event);
            }
            else {
                currentEvent(event);
            }
            if (event.cancelBubble) {
                return;
            }
        }
    }
}
function stopPropagation() {
    this.cancelBubble = true;
    if (!this.immediatePropagationStopped) {
        this.stopImmediatePropagation();
    }
}
function isDefaultPrevented() {
    return this.defaultPrevented;
}
function isPropagationStopped() {
    return this.cancelBubble;
}
function extendEventProperties(event) {
    // Event data needs to be an object to save reference to currentTarget getter
    const eventData = {
        dom: document,
    };
    event.isDefaultPrevented = isDefaultPrevented;
    event.isPropagationStopped = isPropagationStopped;
    event.stopPropagation = stopPropagation;
    Object.defineProperty(event, 'currentTarget', {
        configurable: true,
        get: function get() {
            return eventData.dom;
        },
    });
    return eventData;
}
function rootEvent(delegatedEvent) {
    const type = delegatedEvent.type;
    const isClick = type === 'click' || type === 'dblclick';
    const bit = delegatedEvent.bit;
    const prop = delegatedEvent.prop;
    return function (event) {
        dispatchEvents(event, isClick, bit, prop, extendEventProperties(event));
    };
}
function attachEventToDocument(delegatedEvent) {
    const attachedEvent = rootEvent(delegatedEvent);
    document.addEventListener(delegatedEvent.type, attachedEvent);
    return attachedEvent;
}
