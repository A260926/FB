"use strict";
var __importDefault = (this && this.__importDefault) || function (mod) {
    return (mod && mod.__esModule) ? mod : { "default": mod };
};
Object.defineProperty(exports, "__esModule", { value: true });
const fieldSubscriptionItems_1 = __importDefault(require("./fieldSubscriptionItems"));
const subscriptionFilter_1 = __importDefault(require("./subscriptionFilter"));
const shallowEqualKeys = ["data"];
/**
 * Filters items in a FieldState based on a FieldSubscription
 */
const filterFieldState = (state, previousState, subscription, force) => {
    const result = {
        blur: state.blur,
        change: state.change,
        focus: state.focus,
        name: state.name,
    };
    const different = (0, subscriptionFilter_1.default)(result, state, previousState, subscription, fieldSubscriptionItems_1.default, shallowEqualKeys) || !previousState;
    return different || force ? result : undefined;
};
exports.default = filterFieldState;
