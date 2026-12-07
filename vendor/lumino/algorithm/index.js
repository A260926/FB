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
// Copyright (c) Jupyter Development Team.
// Distributed under the terms of the Modified BSD License.
/*-----------------------------------------------------------------------------
| Copyright (c) 2014-2017, PhosphorJS Contributors
|
| Distributed under the terms of the BSD 3-Clause License.
|
| The full license is in the file LICENSE, distributed with this software.
|----------------------------------------------------------------------------*/
/**
 * @packageDocumentation
 * @module algorithm
 */
__exportStar(require("./array"), exports);
__exportStar(require("./chain"), exports);
__exportStar(require("./empty"), exports);
__exportStar(require("./enumerate"), exports);
__exportStar(require("./filter"), exports);
__exportStar(require("./find"), exports);
__exportStar(require("./iter"), exports);
__exportStar(require("./map"), exports);
__exportStar(require("./range"), exports);
__exportStar(require("./reduce"), exports);
__exportStar(require("./repeat"), exports);
__exportStar(require("./retro"), exports);
__exportStar(require("./sort"), exports);
__exportStar(require("./stride"), exports);
__exportStar(require("./string"), exports);
__exportStar(require("./take"), exports);
__exportStar(require("./zip"), exports);
