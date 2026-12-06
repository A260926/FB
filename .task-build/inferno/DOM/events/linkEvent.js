"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.linkEvent = linkEvent;
exports.isLinkEventObject = isLinkEventObject;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
/**
 * Links given data to event as first parameter
 * @param {*} data data to be linked, it will be available in function as first parameter
 * @param {Function} callback Function to be called when event occurs
 * @returns {{data: *, event: Function}}
 */
function linkEvent(data, callback) {
    if ((0, inferno_shared_1.isFunction)(callback)) {
        return { data, event: callback };
    }
    return null; // Return null when event is invalid, to avoid creating unnecessary event handlers
}
// object.event should always be function, otherwise its badly created object.
function isLinkEventObject(o) {
    return !(0, inferno_shared_1.isNull)(o) && typeof o === 'object';
}
