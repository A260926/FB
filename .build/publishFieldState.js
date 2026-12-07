"use strict";
var __importDefault = (this && this.__importDefault) || function (mod) {
    return (mod && mod.__esModule) ? mod : { "default": mod };
};
Object.defineProperty(exports, "__esModule", { value: true });
const getIn_1 = __importDefault(require("./structure/getIn"));
const constants_1 = require("./constants");
/**
 * Converts internal field state to published field state
 */
function publishFieldState(formState, field, validationPending = false) {
    const { errors, initialValues, lastSubmittedValues, submitErrors, submitFailed, submitSucceeded, submitting, values, } = formState;
    const { active, blur, change, data, focus, modified, modifiedSinceLastSubmit, name, touched, validating, visited, } = field;
    const value = (0, getIn_1.default)(values, name);
    let error = errors ? (0, getIn_1.default)(errors, name) : undefined;
    if (error && error[constants_1.ARRAY_ERROR]) {
        error = error[constants_1.ARRAY_ERROR];
    }
    const submitError = submitErrors && (0, getIn_1.default)(submitErrors, name);
    const initial = initialValues && (0, getIn_1.default)(initialValues, name);
    const pristine = field.isEqual(initial, value);
    const dirtySinceLastSubmit = !!(lastSubmittedValues &&
        !field.isEqual((0, getIn_1.default)(lastSubmittedValues, name), value));
    const valid = !error && !submitError;
    return {
        active,
        blur,
        change,
        data,
        dirty: !pristine,
        dirtySinceLastSubmit,
        error,
        focus,
        initial,
        invalid: !valid,
        length: Array.isArray(value) ? value.length : undefined,
        modified,
        modifiedSinceLastSubmit,
        name,
        pristine,
        submitError,
        submitFailed,
        submitSucceeded,
        submitting,
        touched,
        valid,
        value,
        visited,
        validating,
        validationPending,
    };
}
exports.default = publishFieldState;
