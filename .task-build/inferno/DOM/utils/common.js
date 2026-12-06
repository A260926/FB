"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.options = exports.renderCheck = exports.NO_ANIMATIONS = exports.AnimationQueues = exports.activeMoveAnimations = exports.moveAnimations = exports.Fragment = exports.EMPTY_OBJ = void 0;
exports.childFlagsToBit = childFlagsToBit;
exports.getChildFlags = getChildFlags;
exports.updateMoveHooks = updateMoveHooks;
exports.setMoveAnimations = setMoveAnimations;
exports.normalizeEventName = normalizeEventName;
exports.appendChild = appendChild;
exports.insertOrAppend = insertOrAppend;
exports.documentCreateElement = documentCreateElement;
exports.replaceChild = replaceChild;
exports.removeChild = removeChild;
exports.callAll = callAll;
exports.findDOMFromVNode = findDOMFromVNode;
exports.findElementFromVNode = findElementFromVNode;
exports.callAllAnimationHooks = callAllAnimationHooks;
exports.clearVNodeDOM = clearVNodeDOM;
exports.appendVNodeDOM = appendVNodeDOM;
exports.deferRemoval = deferRemoval;
exports.removeVNodeDOM = removeVNodeDOM;
exports.moveVNodeDOM = moveVNodeDOM;
exports.getComponentName = getComponentName;
exports.createDerivedState = createDerivedState;
exports.setTextContent = setTextContent;
exports.isLastValueSameLinkEvent = isLastValueSameLinkEvent;
exports.mergeUnsetProperties = mergeUnsetProperties;
exports.safeCall1 = safeCall1;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
const inferno_vnode_flags_1 = require("../../../inferno-vnode-flags/index.js");
const linkEvent_1 = require("../events/linkEvent");
// We need EMPTY_OBJ defined in one place.
// It's used for comparison, so we can't inline it into shared
exports.EMPTY_OBJ = {};
// @ts-expect-error hack for fragment type
exports.Fragment = '$F';
// The VNodeFlags child bit of each ChildFlags value, at the index of the value
const childBits = [];
childBits[inferno_vnode_flags_1.ChildFlags.UnknownChildren] = inferno_vnode_flags_1.VNodeFlags.Unknown;
childBits[inferno_vnode_flags_1.ChildFlags.HasInvalidChildren] = inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren;
childBits[inferno_vnode_flags_1.ChildFlags.HasVNodeChildren] = inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren;
childBits[inferno_vnode_flags_1.ChildFlags.HasNonKeyedChildren] = inferno_vnode_flags_1.VNodeFlags.HasNonKeyedChildren;
childBits[inferno_vnode_flags_1.ChildFlags.HasKeyedChildren] = inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren;
childBits[inferno_vnode_flags_1.ChildFlags.HasTextChildren] = inferno_vnode_flags_1.VNodeFlags.HasTextChildren;
// The deprecated factories take the shape of the children as ChildFlags, an omitted value is HasInvalidChildren
function childFlagsToBit(childFlags) {
    const bit = childBits[childFlags === void 0 ? inferno_vnode_flags_1.ChildFlags.HasInvalidChildren : childFlags];
    if (process.env.NODE_ENV !== 'production') {
        if (bit === void 0) {
            (0, inferno_shared_1.throwError)(`${childFlags} is not a ChildFlags value.`);
        }
    }
    return bit;
}
// The shape of the children is kept in bits of flags, and code that tests it uses those bits.
// This converts them back to the ChildFlags value that the deprecated factories take.
function getChildFlags(vNode) {
    return childBits.indexOf(vNode.flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask);
}
// The adapter while inferno-animation is installed, and while it is active. The reconciler tests
// these variables: a null check of a variable is the cheapest test in every JIT tier, and a bundler
// that sees no call to setMoveAnimations removes the tests altogether.
exports.moveAnimations = null;
exports.activeMoveAnimations = null;
// A patched function component has a move hook, which it may not have had before
function updateMoveHooks(lastVNode, nextVNode) {
    const lastRef = lastVNode.ref;
    if ((0, inferno_shared_1.isNullOrUndef)(lastRef) ||
        !(0, inferno_shared_1.isFunction)(lastRef.onComponentWillMove)) {
        exports.moveAnimations.updateHooks(lastRef, nextVNode.ref);
    }
}
// Returns false when another copy of inferno-animation is installed already
function setMoveAnimations(adapter, active) {
    if (exports.moveAnimations !== null && exports.moveAnimations !== adapter) {
        return false;
    }
    exports.moveAnimations = adapter;
    exports.activeMoveAnimations = active ? adapter : null;
    return true;
}
// One per commit. The arrays are created by the first hook queued in them.
class AnimationQueues {
    constructor() {
        this.componentDidAppear = null;
        this.componentWillDisappear = null;
    }
}
exports.AnimationQueues = AnimationQueues;
// Given to the children of a component that animates its own appearance or removal: their appear
// and leave hooks do not run. Nothing is ever queued in it.
exports.NO_ANIMATIONS = new AnimationQueues();
if (process.env.NODE_ENV !== 'production') {
    Object.freeze(exports.EMPTY_OBJ);
}
function normalizeEventName(name) {
    return name.substring(2).toLowerCase();
}
function appendChild(parentDOM, dom) {
    parentDOM.appendChild(dom);
}
function insertOrAppend(parentDOM, newNode, nextNode) {
    if ((0, inferno_shared_1.isNull)(nextNode)) {
        appendChild(parentDOM, newNode);
    }
    else {
        parentDOM.insertBefore(newNode, nextNode);
    }
}
function documentCreateElement(tag, isSVG) {
    if (isSVG) {
        return document.createElementNS('http://www.w3.org/2000/svg', tag);
    }
    return document.createElement(tag);
}
function replaceChild(parentDOM, newDom, lastDom) {
    parentDOM.replaceChild(newDom, lastDom);
}
function removeChild(parentDOM, childNode) {
    parentDOM.removeChild(childNode);
}
function callAll(arrayFn) {
    for (let i = 0, len = arrayFn.length; i < len; ++i) {
        const fn = arrayFn[i];
        fn();
    }
}
function findChildVNode(vNode, startEdge, flags) {
    const children = vNode.children;
    if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) !== 0) {
        return children.$LI;
    }
    if ((flags & inferno_vnode_flags_1.VNodeFlags.Fragment) !== 0) {
        return (flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) !== 0
            ? children
            : children[startEdge ? 0 : children.length - 1];
    }
    return children;
}
function findDOMFromVNode(vNode, startEdge) {
    let flags;
    let v = vNode;
    while (!(0, inferno_shared_1.isNullOrUndef)(v)) {
        flags = v.flags;
        if ((flags & inferno_vnode_flags_1.VNodeFlags.DOMRef) !== 0) {
            return v.dom;
        }
        v = findChildVNode(v, startEdge, flags);
    }
    return null;
}
// The first Element of a vNode's rendered output, or null when that output starts with text, a
// placeholder or a portal. Appear, leave and move animations need an element to animate.
function findElementFromVNode(vNode) {
    while (!(0, inferno_shared_1.isNullOrUndef)(vNode)) {
        const flags = vNode.flags;
        if (flags & inferno_vnode_flags_1.VNodeFlags.Element) {
            return vNode.dom;
        }
        if (flags & inferno_vnode_flags_1.VNodeFlags.DOMRef) {
            return null;
        }
        if (flags & inferno_vnode_flags_1.VNodeFlags.Fragment && flags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren) {
            const children = vNode.children;
            for (let i = 0, len = children.length; i < len; ++i) {
                const dom = findElementFromVNode(children[i]);
                if (dom !== null) {
                    return dom;
                }
            }
            return null;
        }
        vNode = findChildVNode(vNode, true, flags);
    }
    return null;
}
function callAllAnimationHooks(animationQueue, callback) {
    if (animationQueue === null) {
        return;
    }
    let synchronous = true;
    let animationsLeft = animationQueue.length;
    // Picking from the top because it is faster, invocation order should be irrelevant
    // since all animations are to be run, and we can't predict the order in which they complete.
    let fn;
    while ((fn = animationQueue.pop()) !== undefined) {
        fn(() => {
            if (--animationsLeft <= 0 && (0, inferno_shared_1.isFunction)(callback)) {
                callback(synchronous);
            }
        });
    }
    synchronous = false;
}
function clearVNodeDOM(vNode, parentDOM, deferredRemoval) {
    while (!(0, inferno_shared_1.isNullOrUndef)(vNode)) {
        const flags = vNode.flags;
        if (flags & inferno_vnode_flags_1.VNodeFlags.DOMRef) {
            // On deferred removals the node might disappear because of later operations
            if (!deferredRemoval || vNode.dom.parentNode === parentDOM) {
                removeChild(parentDOM, vNode.dom);
            }
            return;
        }
        const children = vNode.children;
        if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) !== 0) {
            vNode = children.$LI;
        }
        if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) !== 0) {
            vNode = children;
        }
        if ((flags & inferno_vnode_flags_1.VNodeFlags.Fragment) !== 0) {
            if ((flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) !== 0) {
                vNode = children;
            }
            else {
                for (let i = 0, len = children.length; i < len; ++i) {
                    const child = children[i];
                    clearVNodeDOM(child, parentDOM, deferredRemoval);
                }
                return;
            }
        }
    }
}
// Appends all DOM nodes of the vNode to parentDOM, moving them from their current parent
function appendVNodeDOM(vNode, parentDOM) {
    while (!(0, inferno_shared_1.isNullOrUndef)(vNode)) {
        const flags = vNode.flags;
        if ((flags & inferno_vnode_flags_1.VNodeFlags.DOMRef) !== 0) {
            appendChild(parentDOM, vNode.dom);
            return;
        }
        const children = vNode.children;
        if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) !== 0) {
            vNode = children.$LI;
        }
        if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) !== 0) {
            vNode = children;
        }
        if ((flags & inferno_vnode_flags_1.VNodeFlags.Fragment) !== 0) {
            if ((flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) !== 0) {
                vNode = children;
            }
            else {
                for (let i = 0, len = children.length; i < len; ++i) {
                    const child = children[i];
                    appendVNodeDOM(child, parentDOM);
                }
                return;
            }
        }
    }
}
function createDeferComponentClassRemovalCallback(vNode, parentDOM) {
    return deferRemoval(parentDOM, () => clearVNodeDOM(vNode, parentDOM, true));
}
// A completion may be invoked more than once, or after a later patch removed its DOM.
function deferRemoval(parent, callback) {
    let completed = false;
    return (synchronous) => {
        if (completed)
            return;
        completed = true;
        if (!synchronous && exports.activeMoveAnimations !== null) {
            exports.activeMoveAnimations.remove(parent, callback);
        }
        else {
            callback();
        }
    };
}
function removeVNodeDOM(vNode, parentDOM, animations) {
    const hooks = animations.componentWillDisappear;
    if (hooks !== null) {
        // The leave hooks queued while unmounting vNode belong to this removal.
        // Wait until animations are finished before removing actual dom nodes
        animations.componentWillDisappear = null;
        callAllAnimationHooks(hooks, createDeferComponentClassRemovalCallback(vNode, parentDOM));
    }
    else {
        clearVNodeDOM(vNode, parentDOM, false);
    }
}
// Reconciliation owns DOM placement. Animation hooks measure before patching,
// so animated and ordinary nodes follow exactly the same insertion order.
function moveVNodeDOM(vNode, parentDOM, nextNode) {
    while (!(0, inferno_shared_1.isNullOrUndef)(vNode)) {
        const flags = vNode.flags;
        if (flags & inferno_vnode_flags_1.VNodeFlags.DOMRef) {
            insertOrAppend(parentDOM, vNode.dom, nextNode);
            return;
        }
        const children = vNode.children;
        if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) {
            vNode = children.$LI;
        }
        else if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) {
            vNode = children;
        }
        else if (flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) {
            vNode = children;
        }
        else {
            for (let i = 0, len = children.length; i < len; ++i) {
                const child = children[i];
                moveVNodeDOM(child, parentDOM, nextNode);
            }
            return;
        }
    }
}
// Takes the component type (class, function or forwardRef object), not an instance
function getComponentName(component) {
    // Only a forwardRef object has render, it has no name of its own
    const render = component.render;
    return (component.displayName ||
        component.name ||
        render?.displayName ||
        render?.name ||
        component.constructor.name);
}
function createDerivedState(instance, nextProps, state) {
    if ((0, inferno_shared_1.isFunction)(instance.constructor.getDerivedStateFromProps)) {
        return {
            ...state,
            ...instance.constructor.getDerivedStateFromProps(nextProps, state),
        };
    }
    return state;
}
exports.renderCheck = {
    v: false,
};
exports.options = {
    createVNode: null,
};
function setTextContent(dom, children) {
    dom.textContent = children;
}
// Calling this function assumes, nextValue is linkEvent
function isLastValueSameLinkEvent(lastValue, nextValue) {
    return ((0, linkEvent_1.isLinkEventObject)(lastValue) &&
        lastValue.event === nextValue.event &&
        lastValue.data === nextValue.data);
}
function mergeUnsetProperties(to, from) {
    for (const propName in from) {
        // @ts-expect-error merge objects
        if ((0, inferno_shared_1.isUndefined)(to[propName])) {
            // @ts-expect-error merge objects
            to[propName] = from[propName];
        }
    }
    // @ts-expect-error merge objects
    return to;
}
function safeCall1(method, arg1) {
    return (0, inferno_shared_1.isFunction)(method) && (method(arg1), true);
}
