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
exports.Fragment = exports.jsx = exports.styleModule = exports.propsModule = exports.eventListenersModule = exports.datasetModule = exports.classModule = exports.attributesModule = exports.fragment = exports.h = exports.toVNode = exports.primitive = exports.array = exports.attachTo = exports.vnode = exports.thunk = exports.init = exports.currentOwnerDocument = exports.withEnclosingOwnerDocument = exports.withOwnerDocument = exports.htmlDomApi = void 0;
// core
var htmldomapi_1 = require("./htmldomapi");
Object.defineProperty(exports, "htmlDomApi", { enumerable: true, get: function () { return htmldomapi_1.htmlDomApi; } });
Object.defineProperty(exports, "withOwnerDocument", { enumerable: true, get: function () { return htmldomapi_1.withOwnerDocument; } });
Object.defineProperty(exports, "withEnclosingOwnerDocument", { enumerable: true, get: function () { return htmldomapi_1.withEnclosingOwnerDocument; } });
Object.defineProperty(exports, "currentOwnerDocument", { enumerable: true, get: function () { return htmldomapi_1.currentOwnerDocument; } });
var init_1 = require("./init");
Object.defineProperty(exports, "init", { enumerable: true, get: function () { return init_1.init; } });
var thunk_1 = require("./thunk");
Object.defineProperty(exports, "thunk", { enumerable: true, get: function () { return thunk_1.thunk; } });
var vnode_1 = require("./vnode");
Object.defineProperty(exports, "vnode", { enumerable: true, get: function () { return vnode_1.vnode; } });
// helpers
var attachto_1 = require("./helpers/attachto");
Object.defineProperty(exports, "attachTo", { enumerable: true, get: function () { return attachto_1.attachTo; } });
var is_1 = require("./is");
Object.defineProperty(exports, "array", { enumerable: true, get: function () { return is_1.array; } });
Object.defineProperty(exports, "primitive", { enumerable: true, get: function () { return is_1.primitive; } });
var tovnode_1 = require("./tovnode");
Object.defineProperty(exports, "toVNode", { enumerable: true, get: function () { return tovnode_1.toVNode; } });
var h_1 = require("./h");
Object.defineProperty(exports, "h", { enumerable: true, get: function () { return h_1.h; } });
Object.defineProperty(exports, "fragment", { enumerable: true, get: function () { return h_1.fragment; } });
// types
__exportStar(require("./hooks"), exports);
// modules
var attributes_1 = require("./modules/attributes");
Object.defineProperty(exports, "attributesModule", { enumerable: true, get: function () { return attributes_1.attributesModule; } });
var class_1 = require("./modules/class");
Object.defineProperty(exports, "classModule", { enumerable: true, get: function () { return class_1.classModule; } });
var dataset_1 = require("./modules/dataset");
Object.defineProperty(exports, "datasetModule", { enumerable: true, get: function () { return dataset_1.datasetModule; } });
var eventlisteners_1 = require("./modules/eventlisteners");
Object.defineProperty(exports, "eventListenersModule", { enumerable: true, get: function () { return eventlisteners_1.eventListenersModule; } });
var props_1 = require("./modules/props");
Object.defineProperty(exports, "propsModule", { enumerable: true, get: function () { return props_1.propsModule; } });
var style_1 = require("./modules/style");
Object.defineProperty(exports, "styleModule", { enumerable: true, get: function () { return style_1.styleModule; } });
// JSX
var jsx_1 = require("./jsx");
Object.defineProperty(exports, "jsx", { enumerable: true, get: function () { return jsx_1.jsx; } });
Object.defineProperty(exports, "Fragment", { enumerable: true, get: function () { return jsx_1.Fragment; } });
