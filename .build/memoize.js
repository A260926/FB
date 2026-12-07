"use strict";
var __importDefault = (this && this.__importDefault) || function (mod) {
    return (mod && mod.__esModule) ? mod : { "default": mod };
};
Object.defineProperty(exports, "__esModule", { value: true });
const shallowEqual_1 = __importDefault(require("./shallowEqual"));
const memoize = (fn) => {
    let lastArgs;
    let lastResult;
    return ((...args) => {
        if (!lastArgs ||
            args.length !== lastArgs.length ||
            args.some((arg, index) => !(0, shallowEqual_1.default)(lastArgs[index], arg))) {
            lastArgs = args;
            lastResult = fn(...args);
        }
        return lastResult;
    });
};
exports.default = memoize;
