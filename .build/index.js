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
exports.UNSAFE_warning = exports.UNSAFE_invariant = exports.UNSAFE_getResolveToMatches = exports.UNSAFE_decodePath = exports.UNSAFE_convertRouteMatchToUiMatch = exports.UNSAFE_convertRoutesToDataRoutes = exports.UNSAFE_ErrorResponseImpl = exports.UNSAFE_DeferredData = exports.parsePath = exports.createPath = exports.createMemoryHistory = exports.createHashHistory = exports.createBrowserHistory = exports.Action = exports.stripBasename = exports.resolveTo = exports.resolvePath = exports.replace = exports.redirectDocument = exports.redirect = exports.normalizePathname = exports.matchRoutes = exports.matchPath = exports.json = exports.joinPaths = exports.isRouteErrorResponse = exports.getToPathname = exports.generatePath = exports.defer = exports.data = exports.AbortedDeferredError = void 0;
var utils_1 = require("./utils");
Object.defineProperty(exports, "AbortedDeferredError", { enumerable: true, get: function () { return utils_1.AbortedDeferredError; } });
Object.defineProperty(exports, "data", { enumerable: true, get: function () { return utils_1.data; } });
Object.defineProperty(exports, "defer", { enumerable: true, get: function () { return utils_1.defer; } });
Object.defineProperty(exports, "generatePath", { enumerable: true, get: function () { return utils_1.generatePath; } });
Object.defineProperty(exports, "getToPathname", { enumerable: true, get: function () { return utils_1.getToPathname; } });
Object.defineProperty(exports, "isRouteErrorResponse", { enumerable: true, get: function () { return utils_1.isRouteErrorResponse; } });
Object.defineProperty(exports, "joinPaths", { enumerable: true, get: function () { return utils_1.joinPaths; } });
Object.defineProperty(exports, "json", { enumerable: true, get: function () { return utils_1.json; } });
Object.defineProperty(exports, "matchPath", { enumerable: true, get: function () { return utils_1.matchPath; } });
Object.defineProperty(exports, "matchRoutes", { enumerable: true, get: function () { return utils_1.matchRoutes; } });
Object.defineProperty(exports, "normalizePathname", { enumerable: true, get: function () { return utils_1.normalizePathname; } });
Object.defineProperty(exports, "redirect", { enumerable: true, get: function () { return utils_1.redirect; } });
Object.defineProperty(exports, "redirectDocument", { enumerable: true, get: function () { return utils_1.redirectDocument; } });
Object.defineProperty(exports, "replace", { enumerable: true, get: function () { return utils_1.replace; } });
Object.defineProperty(exports, "resolvePath", { enumerable: true, get: function () { return utils_1.resolvePath; } });
Object.defineProperty(exports, "resolveTo", { enumerable: true, get: function () { return utils_1.resolveTo; } });
Object.defineProperty(exports, "stripBasename", { enumerable: true, get: function () { return utils_1.stripBasename; } });
var history_1 = require("./history");
Object.defineProperty(exports, "Action", { enumerable: true, get: function () { return history_1.Action; } });
Object.defineProperty(exports, "createBrowserHistory", { enumerable: true, get: function () { return history_1.createBrowserHistory; } });
Object.defineProperty(exports, "createHashHistory", { enumerable: true, get: function () { return history_1.createHashHistory; } });
Object.defineProperty(exports, "createMemoryHistory", { enumerable: true, get: function () { return history_1.createMemoryHistory; } });
Object.defineProperty(exports, "createPath", { enumerable: true, get: function () { return history_1.createPath; } });
Object.defineProperty(exports, "parsePath", { enumerable: true, get: function () { return history_1.parsePath; } });
__exportStar(require("./router"), exports);
var utils_2 = require("./utils");
Object.defineProperty(exports, "UNSAFE_DeferredData", { enumerable: true, get: function () { return utils_2.DeferredData; } });
Object.defineProperty(exports, "UNSAFE_ErrorResponseImpl", { enumerable: true, get: function () { return utils_2.ErrorResponseImpl; } });
Object.defineProperty(exports, "UNSAFE_convertRoutesToDataRoutes", { enumerable: true, get: function () { return utils_2.convertRoutesToDataRoutes; } });
Object.defineProperty(exports, "UNSAFE_convertRouteMatchToUiMatch", { enumerable: true, get: function () { return utils_2.convertRouteMatchToUiMatch; } });
Object.defineProperty(exports, "UNSAFE_decodePath", { enumerable: true, get: function () { return utils_2.decodePath; } });
Object.defineProperty(exports, "UNSAFE_getResolveToMatches", { enumerable: true, get: function () { return utils_2.getResolveToMatches; } });
var history_2 = require("./history");
Object.defineProperty(exports, "UNSAFE_invariant", { enumerable: true, get: function () { return history_2.invariant; } });
Object.defineProperty(exports, "UNSAFE_warning", { enumerable: true, get: function () { return history_2.warning; } });
