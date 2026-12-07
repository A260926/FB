"use strict";
var __importDefault = (this && this.__importDefault) || function (mod) {
    return (mod && mod.__esModule) ? mod : { "default": mod };
};
Object.defineProperty(exports, "__esModule", { value: true });
exports.default = filterFormState;
const formSubscriptionItems_1 = __importDefault(require("./formSubscriptionItems"));
const subscriptionFilter_1 = __importDefault(require("./subscriptionFilter"));
const shallowEqualKeys = ["touched", "visited"];
/**
 * Filters items in a FormState based on a FormSubscription
 */
function filterFormState(state, previousState, subscription, force) {
    const result = {};
    const different = (0, subscriptionFilter_1.default)(result, state, previousState, subscription, formSubscriptionItems_1.default, shallowEqualKeys) || !previousState;
    return different || force ? result : undefined;
}
