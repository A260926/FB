"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.Component = void 0;
exports.rerender = rerender;
const inferno_shared_1 = require("../../inferno-shared/index.js");
const patching_1 = require("../DOM/patching");
const common_1 = require("../DOM/utils/common");
const COMPONENTS_QUEUE = [];
const nextTick = Promise.resolve().then.bind(Promise.resolve());
let microTaskPending = false;
function queueStateChanges(component, newState, callback, force) {
    const pending = component.$PS;
    if ((0, inferno_shared_1.isFunction)(newState)) {
        newState = newState(pending ? { ...component.state, ...pending } : component.state, component.props, component.context);
    }
    if ((0, inferno_shared_1.isNullOrUndef)(pending)) {
        component.$PS = newState;
    }
    else {
        for (const stateKey in newState) {
            pending[stateKey] = newState[stateKey];
        }
    }
    if (!component.$BR) {
        if (!common_1.renderCheck.v) {
            if (COMPONENTS_QUEUE.length === 0) {
                applyState(component, force);
                if ((0, inferno_shared_1.isFunction)(callback)) {
                    callback.call(component);
                }
                return;
            }
        }
        if (!COMPONENTS_QUEUE.includes(component)) {
            COMPONENTS_QUEUE.push(component);
        }
        if (force) {
            component.$F = true;
        }
        if (!microTaskPending) {
            microTaskPending = true;
            nextTick(rerender);
        }
        if ((0, inferno_shared_1.isFunction)(callback)) {
            let QU = component.$QU;
            if (!QU) {
                QU = component.$QU = [];
            }
            QU.push(callback);
        }
    }
    else if ((0, inferno_shared_1.isFunction)(callback)) {
        component.$L.push(callback.bind(component));
    }
}
function callSetStateCallbacks(component) {
    const queue = component.$QU;
    // Not cached: a callback that calls setState can push another callback to the queue
    for (let i = 0; i < queue.length; ++i) {
        const callback = queue[i];
        callback.call(component);
    }
    component.$QU = null;
}
function rerender() {
    let component;
    microTaskPending = false;
    while ((component = COMPONENTS_QUEUE.shift())) {
        if (!component.$UN) {
            const force = component.$F;
            component.$F = false;
            applyState(component, force);
            if (component.$QU) {
                callSetStateCallbacks(component);
            }
        }
    }
}
function applyState(component, force) {
    if (force || !component.$BR) {
        const pendingState = component.$PS;
        component.$PS = null;
        const lifecycle = [];
        const animations = new common_1.AnimationQueues();
        common_1.renderCheck.v = true;
        (0, patching_1.updateClassComponent)(component, { ...component.state, ...pendingState }, component.props, (0, common_1.findDOMFromVNode)(component.$LI, true).parentNode, component.context, component.$SVG, force, null, lifecycle, animations);
        (0, common_1.callAll)(lifecycle);
        (0, common_1.callAllAnimationHooks)(animations.componentDidAppear);
        common_1.renderCheck.v = false;
    }
    else {
        component.state = component.$PS;
        component.$PS = null;
    }
}
class Component {
    constructor(props, context) {
        // Public
        this.state = null;
        // Internal properties
        this.$BR = false; // BLOCK RENDER
        this.$BS = true; // BLOCK STATE
        this.$PS = null; // PENDING STATE (PARTIAL or FULL)
        this.$LI = null; // LAST INPUT
        this.$UN = false; // UNMOUNTED
        this.$CX = null; // CHILDCONTEXT
        this.$QU = null; // QUEUE
        this.$N = false; // Uses new lifecycle API Flag
        this.$L = null; // Current lifecycle of this component
        this.$SVG = false; // Flag to keep track if component is inside SVG tree
        this.$F = false; // Force update flag
        this.props = (props || common_1.EMPTY_OBJ);
        this.context = context || common_1.EMPTY_OBJ; // context should not be mutable
    }
    forceUpdate(callback) {
        if (this.$UN) {
            return;
        }
        // Do not allow double render during force update
        queueStateChanges(this, {}, callback, true);
    }
    setState(newState, callback) {
        if (this.$UN) {
            return;
        }
        if (!this.$BS) {
            queueStateChanges(this, newState, callback, false);
        }
        else {
            // Development warning
            if (process.env.NODE_ENV !== 'production') {
                (0, inferno_shared_1.throwError)('cannot update state via setState() in constructor. Instead, assign to `this.state` directly or define a `state = {};`');
            }
        }
    }
    /* eslint-disable */
    // @ts-ignore
    render(props, state, context) {
        return null;
    }
}
exports.Component = Component;
Component.defaultProps = null;
