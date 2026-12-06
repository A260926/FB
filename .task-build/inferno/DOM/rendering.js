"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.callRenderHooks = callRenderHooks;
exports.renderInternal = renderInternal;
exports.render = render;
exports.createRenderer = createRenderer;
const inferno_shared_1 = require("../../inferno-shared/index.js");
const implementation_1 = require("../core/implementation");
const mounting_1 = require("./mounting");
const patching_1 = require("./patching");
const unmounting_1 = require("./unmounting");
const common_1 = require("./utils/common");
const ancestry_1 = require("./events/ancestry");
const hasDocumentAvailable = typeof document !== 'undefined';
if (process.env.NODE_ENV !== 'production') {
    if (hasDocumentAvailable && !document.body) {
        (0, inferno_shared_1.warning)('Inferno warning: you cannot initialize inferno without "document.body". Wait on "DOMContentLoaded" event, add script to bottom of body, or use async/defer attributes on script tag.');
    }
}
let documentBody = null;
if (hasDocumentAvailable) {
    documentBody = document.body;
    /*
     * Defining $EV and $V properties on Node.prototype
     * fixes v8 "wrong map" de-optimization
     */
    if (window.Node) {
        const nodePrototype = Node.prototype;
        nodePrototype.$EV = 0;
        nodePrototype.$V = null;
    }
}
// Runs what a render queued after the DOM is ready, hydration uses it too
function callRenderHooks(lifecycle, animations) {
    (0, common_1.callAll)(lifecycle);
    (0, common_1.callAllAnimationHooks)(animations.componentDidAppear);
}
// noinspection JSUnusedAssignment
function renderInternal(input, parentDOM, callback, context) {
    // Development warning
    if (process.env.NODE_ENV !== 'production') {
        if (documentBody === parentDOM) {
            (0, inferno_shared_1.throwError)('you cannot render() to the "document.body". Use an empty element as a container instead.');
        }
        if ((0, inferno_shared_1.isInvalid)(parentDOM)) {
            (0, inferno_shared_1.throwError)(`render target ( DOM ) is mandatory, received ${parentDOM === null ? 'null' : typeof parentDOM}`);
        }
    }
    const lifecycle = [];
    const animations = new common_1.AnimationQueues();
    const rootInput = parentDOM.$V;
    common_1.renderCheck.v = true;
    if ((0, inferno_shared_1.isNullOrUndef)(rootInput)) {
        if (!(0, inferno_shared_1.isNullOrUndef)(input)) {
            if ((0, implementation_1.mustCloneVNode)(input, null)) {
                input = (0, implementation_1.directClone)(input);
            }
            // The render root identity stamps every element mounted into this container, so a
            // delegated dispatch can keep to its own source tree across portals and shared targets
            (0, ancestry_1.registerRoot)(parentDOM);
            (0, mounting_1.mount)(input, parentDOM, context, false, null, lifecycle, animations);
            parentDOM.$V = input;
        }
    }
    else {
        if ((0, inferno_shared_1.isNullOrUndef)(input)) {
            (0, unmounting_1.remove)(rootInput, parentDOM, animations);
            parentDOM.$V = null;
            // The whole source tree is gone: detach its identity so nodes kept alive by foreign code
            // can no longer resolve back to this render root
            (0, ancestry_1.unregisterRoot)(parentDOM);
        }
        else {
            if ((0, implementation_1.mustCloneVNode)(input, rootInput)) {
                input = (0, implementation_1.directClone)(input);
            }
            (0, patching_1.patch)(rootInput, input, parentDOM, context, false, null, lifecycle, animations);
            parentDOM.$V = input;
        }
    }
    callRenderHooks(lifecycle, animations);
    common_1.renderCheck.v = false;
    if ((0, inferno_shared_1.isFunction)(callback)) {
        callback();
    }
}
function render(input, parentDOM, callback = null, context = common_1.EMPTY_OBJ) {
    renderInternal(input, parentDOM, callback, context);
}
function createRenderer(parentDOM) {
    return function renderer(lastInput, nextInput, callback, context) {
        if (!parentDOM) {
            parentDOM = lastInput;
        }
        render(nextInput, parentDOM, callback, context);
    };
}
