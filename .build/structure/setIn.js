"use strict";
var __importDefault = (this && this.__importDefault) || function (mod) {
    return (mod && mod.__esModule) ? mod : { "default": mod };
};
Object.defineProperty(exports, "__esModule", { value: true });
const toPath_1 = __importDefault(require("./toPath"));
/**
 * Check if a key is a valid array index (non-negative integer)
 * Valid: "0", "1", "42"
 * Invalid: "5.1.1", "01", "-1", "foo", "3.14"
 */
const isValidArrayIndex = (key) => {
    const num = Number(key);
    // Check if:
    // 1. It's not NaN
    // 2. It's a non-negative integer
    // 3. The string representation matches (prevents "01" from being treated as 1)
    return !isNaN(num) && Number.isInteger(num) && num >= 0 && String(num) === key;
};
const setInRecursor = (current, index, path, value, destroyArrays) => {
    if (index >= path.length) {
        // end of recursion
        return value;
    }
    const key = path[index];
    // determine type of key
    if (!isValidArrayIndex(key)) {
        // object set
        if (current === undefined || current === null) {
            // recurse
            const result = setInRecursor(undefined, index + 1, path, value, destroyArrays);
            // delete or create an object
            return result === undefined ? undefined : { [key]: result };
        }
        if (Array.isArray(current)) {
            throw new Error("Cannot set a non-numeric property on an array");
        }
        // current exists, so make a copy of all its values, and add/update the new one
        const result = setInRecursor(current[key], index + 1, path, value, destroyArrays);
        if (result === undefined) {
            const numKeys = Object.keys(current).length;
            if (current[key] === undefined && numKeys === 0) {
                // object was already empty
                return undefined;
            }
            if (current[key] !== undefined && numKeys <= 1) {
                // only key we had was the one we are deleting
                if (isValidArrayIndex(path[index - 1]) && !destroyArrays) {
                    // we are in an array, so return an empty object
                    return {};
                }
                else {
                    return undefined;
                }
            }
            // Strings cannot have custom properties, and destructuring converts them to objects
            // with numeric keys. Return the string as-is to preserve field-level error messages.
            if (typeof current === 'string') {
                return current;
            }
            const { [key]: _removed, ...final } = current;
            return final;
        }
        // set result in key
        return {
            ...current,
            [key]: result,
        };
    }
    // array set
    const numericKey = Number(key);
    if (current === undefined || current === null) {
        // recurse
        const result = setInRecursor(undefined, index + 1, path, value, destroyArrays);
        // if nothing returned, delete it
        if (result === undefined) {
            return undefined;
        }
        // create an array
        const array = [];
        array[numericKey] = result;
        return array;
    }
    if (!Array.isArray(current)) {
        // FIX #482: If we have an object but need to set a numeric property,
        // convert it to an array. This can happen when validating both the array
        // as a whole and individual array items (e.g., with ARRAY_ERROR).
        if (typeof current === 'object' && current !== null) {
            // Convert object to array, preserving any existing properties like ARRAY_ERROR
            const array = [];
            Object.keys(current).forEach(k => {
                const idx = Number(k);
                if (!isNaN(idx)) {
                    // Transfer numeric keys as array indices
                    array[idx] = current[k];
                }
                else {
                    // Preserve non-numeric keys (like ARRAY_ERROR) on the array
                    array[k] = current[k];
                }
            });
            current = array;
        }
        else {
            throw new Error("Cannot set a numeric property on an object");
        }
    }
    // recurse
    const existingValue = current[numericKey];
    const result = setInRecursor(existingValue, index + 1, path, value, destroyArrays);
    // current exists, so make a copy of all its values, and add/update the new one
    const array = [...current];
    // FIX #482: Preserve custom properties (like ARRAY_ERROR) from the original array
    Object.keys(current).forEach(k => {
        if (isNaN(Number(k))) {
            array[k] = current[k];
        }
    });
    if (destroyArrays && result === undefined) {
        array.splice(numericKey, 1);
        if (array.length === 0) {
            return undefined;
        }
    }
    else {
        array[numericKey] = result;
    }
    return array;
};
const setIn = (state, key, value, destroyArrays = false) => {
    if (state === undefined || state === null) {
        throw new Error(`Cannot call setIn() with ${String(state)} state`);
    }
    if (key === undefined || key === null) {
        throw new Error(`Cannot call setIn() with ${String(key)} key`);
    }
    // Recursive function needs to accept and return State, but public API should
    // only deal with Objects
    return setInRecursor(state, 0, (0, toPath_1.default)(key), value, destroyArrays);
};
exports.default = setIn;
