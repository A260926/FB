"use strict";
var __importDefault = (this && this.__importDefault) || function (mod) {
    return (mod && mod.__esModule) ? mod : { "default": mod };
};
Object.defineProperty(exports, "__esModule", { value: true });
const toPath_1 = __importDefault(require("./toPath"));
const getIn = (state, complexKey) => {
    // Intentionally using iteration rather than recursion
    const path = (0, toPath_1.default)(complexKey);
    let current = state;
    for (let i = 0; i < path.length; i++) {
        const key = path[i];
        if (current === undefined ||
            current === null ||
            typeof current !== "object" ||
            (Array.isArray(current) && isNaN(Number(key)))) {
            return undefined;
        }
        current = current[key];
    }
    return current;
};
exports.default = getIn;
