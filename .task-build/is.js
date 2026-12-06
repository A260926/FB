"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.array = void 0;
exports.primitive = primitive;
exports.array = Array.isArray;
function primitive(s) {
    return (typeof s === "string" ||
        typeof s === "number" ||
        s instanceof String ||
        s instanceof Number);
}
