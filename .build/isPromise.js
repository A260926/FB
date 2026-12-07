"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.default = (obj) => !!obj &&
    (typeof obj === "object" || typeof obj === "function") &&
    typeof obj.then === "function";
