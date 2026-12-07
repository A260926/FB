"use strict";
var __importDefault = (this && this.__importDefault) || function (mod) {
    return (mod && mod.__esModule) ? mod : { "default": mod };
};
Object.defineProperty(exports, "__esModule", { value: true });
exports.default = subscriptionFilter;
const shallowEqual_1 = __importDefault(require("./shallowEqual"));
function subscriptionFilter(dest, src, previous, subscription, keys, shallowEqualKeys) {
    let different = false;
    keys.forEach((key) => {
        if (subscription[key]) {
            dest[key] = src[key];
            if (!previous ||
                (~shallowEqualKeys.indexOf(key)
                    ? !(0, shallowEqual_1.default)(src[key], previous[key])
                    : src[key] !== previous[key])) {
                different = true;
            }
        }
    });
    return different;
}
