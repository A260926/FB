"use strict";
var __createBinding = (this && this.__createBinding) || (Object.create ? (function(o, m, k, k2) {
    if (k2 === undefined) k2 = k;
    var desc = Object.getOwnPropertyDescriptor(m, k);
    if (!desc || ("get" in desc ? !m.__esModule : desc.writable || desc.configurable)) {
      desc = { enumerable: true, get: function() { return m[k]; } };
    }
    Object.defineProperty(o, k2, desc);
}) : (function(o, m, k, k2) {
    if (k2 === undefined) k2 = k;
    o[k2] = m[k];
}));
var __exportStar = (this && this.__exportStar) || function(m, exports) {
    for (var p in m) if (p !== "default" && !Object.prototype.hasOwnProperty.call(exports, p)) __createBinding(exports, m, p);
};
Object.defineProperty(exports, "__esModule", { value: true });
exports._MA = exports._RFC = exports.renderInternal = exports._MP = exports._MR = exports._MFCC = exports._ME = exports._MCCC = exports._M = exports._HI = exports._FE = exports._CI = exports._CRH = exports.version = exports.rerender = exports.render = exports.options = exports.normalizeProps = exports.newVNode = exports.newTextVNode = exports.newFragment = exports.newComponentVNode = exports.linkEvent = exports.getFlagsForElementVnode = exports.getChildFlags = exports.findDOMFromVNode = exports.directClone = exports.forwardRef = exports.createVNode = exports.createTextVNode = exports.createRenderer = exports.createRef = exports.createPortal = exports.createFragment = exports.createComponentVNode = exports.EMPTY_OBJ = exports.Fragment = exports.Component = exports.AnimationQueues = void 0;
const inferno_shared_1 = require("../inferno-shared/index.js");
const implementation_1 = require("./core/implementation");
Object.defineProperty(exports, "createComponentVNode", { enumerable: true, get: function () { return implementation_1.createComponentVNode; } });
Object.defineProperty(exports, "createFragment", { enumerable: true, get: function () { return implementation_1.createFragment; } });
Object.defineProperty(exports, "createPortal", { enumerable: true, get: function () { return implementation_1.createPortal; } });
Object.defineProperty(exports, "createTextVNode", { enumerable: true, get: function () { return implementation_1.createTextVNode; } });
Object.defineProperty(exports, "createVNode", { enumerable: true, get: function () { return implementation_1.createVNode; } });
Object.defineProperty(exports, "directClone", { enumerable: true, get: function () { return implementation_1.directClone; } });
Object.defineProperty(exports, "getFlagsForElementVnode", { enumerable: true, get: function () { return implementation_1.getFlagsForElementVnode; } });
Object.defineProperty(exports, "newComponentVNode", { enumerable: true, get: function () { return implementation_1.newComponentVNode; } });
Object.defineProperty(exports, "newFragment", { enumerable: true, get: function () { return implementation_1.newFragment; } });
Object.defineProperty(exports, "newTextVNode", { enumerable: true, get: function () { return implementation_1.newTextVNode; } });
Object.defineProperty(exports, "newVNode", { enumerable: true, get: function () { return implementation_1.newVNode; } });
Object.defineProperty(exports, "normalizeProps", { enumerable: true, get: function () { return implementation_1.normalizeProps; } });
Object.defineProperty(exports, "_HI", { enumerable: true, get: function () { return implementation_1.normalizeRoot; } });
const linkEvent_1 = require("./DOM/events/linkEvent");
Object.defineProperty(exports, "linkEvent", { enumerable: true, get: function () { return linkEvent_1.linkEvent; } });
const rendering_1 = require("./DOM/rendering");
Object.defineProperty(exports, "_CRH", { enumerable: true, get: function () { return rendering_1.callRenderHooks; } });
Object.defineProperty(exports, "renderInternal", { enumerable: true, get: function () { return rendering_1.renderInternal; } });
Object.defineProperty(exports, "createRenderer", { enumerable: true, get: function () { return rendering_1.createRenderer; } });
Object.defineProperty(exports, "render", { enumerable: true, get: function () { return rendering_1.render; } });
const common_1 = require("./DOM/utils/common");
Object.defineProperty(exports, "AnimationQueues", { enumerable: true, get: function () { return common_1.AnimationQueues; } });
Object.defineProperty(exports, "EMPTY_OBJ", { enumerable: true, get: function () { return common_1.EMPTY_OBJ; } });
Object.defineProperty(exports, "findDOMFromVNode", { enumerable: true, get: function () { return common_1.findDOMFromVNode; } });
Object.defineProperty(exports, "_FE", { enumerable: true, get: function () { return common_1.findElementFromVNode; } });
Object.defineProperty(exports, "Fragment", { enumerable: true, get: function () { return common_1.Fragment; } });
Object.defineProperty(exports, "getChildFlags", { enumerable: true, get: function () { return common_1.getChildFlags; } });
Object.defineProperty(exports, "options", { enumerable: true, get: function () { return common_1.options; } });
Object.defineProperty(exports, "_MA", { enumerable: true, get: function () { return common_1.setMoveAnimations; } });
const component_1 = require("./core/component");
Object.defineProperty(exports, "Component", { enumerable: true, get: function () { return component_1.Component; } });
Object.defineProperty(exports, "rerender", { enumerable: true, get: function () { return component_1.rerender; } });
const props_1 = require("./DOM/props");
Object.defineProperty(exports, "_MP", { enumerable: true, get: function () { return props_1.mountProps; } });
const componentUtil_1 = require("./DOM/utils/componentUtil");
Object.defineProperty(exports, "_CI", { enumerable: true, get: function () { return componentUtil_1.createClassComponentInstance; } });
Object.defineProperty(exports, "_RFC", { enumerable: true, get: function () { return componentUtil_1.renderFunctionalComponent; } });
const mounting_1 = require("./DOM/mounting");
Object.defineProperty(exports, "_M", { enumerable: true, get: function () { return mounting_1.mount; } });
Object.defineProperty(exports, "_MCCC", { enumerable: true, get: function () { return mounting_1.mountClassComponentCallbacks; } });
Object.defineProperty(exports, "_ME", { enumerable: true, get: function () { return mounting_1.mountElement; } });
Object.defineProperty(exports, "_MFCC", { enumerable: true, get: function () { return mounting_1.mountFunctionalComponentCallbacks; } });
const refs_1 = require("./core/refs");
Object.defineProperty(exports, "createRef", { enumerable: true, get: function () { return refs_1.createRef; } });
Object.defineProperty(exports, "forwardRef", { enumerable: true, get: function () { return refs_1.forwardRef; } });
Object.defineProperty(exports, "_MR", { enumerable: true, get: function () { return refs_1.mountRef; } });
__exportStar(require("./core/types"), exports);
if (process.env.NODE_ENV !== 'production') {
    const skipWarnings = typeof SKIP_INFERNO_WARNINGS !== 'undefined' ||
        (typeof process === 'object' &&
            (process.env?.SKIP_INFERNO_WARNINGS !== undefined ||
                process.env?.JEST_WORKER_ID !== undefined));
    if (!skipWarnings) {
        const testFunc = function testFn() { };
        if (!(testFunc.name || testFunc.toString()).includes('testFn')) {
            (0, inferno_shared_1.warning)("It looks like you're using a minified copy of the development build " +
                'of Inferno. When deploying Inferno apps to production, make sure to use ' +
                'the production build which skips development warnings and is faster. ' +
                'See https://infernojs.org for more details.');
        }
    }
}
const version = process.env.INFERNO_VERSION;
exports.version = version;
