"use strict";
var __importDefault = (this && this.__importDefault) || function (mod) {
    return (mod && mod.__esModule) ? mod : { "default": mod };
};
Object.defineProperty(exports, "__esModule", { value: true });
exports.configOptions = exports.version = void 0;
const getIn_1 = __importDefault(require("./structure/getIn"));
const setIn_1 = __importDefault(require("./structure/setIn"));
const publishFieldState_1 = __importDefault(require("./publishFieldState"));
const filterFieldState_1 = __importDefault(require("./filterFieldState"));
const filterFormState_1 = __importDefault(require("./filterFormState"));
const memoize_1 = __importDefault(require("./memoize"));
const isPromise_1 = __importDefault(require("./isPromise"));
const shallowEqual_1 = __importDefault(require("./shallowEqual"));
const constants_1 = require("./constants");
var version_1 = require("./version");
Object.defineProperty(exports, "version", { enumerable: true, get: function () { return version_1.version; } });
exports.configOptions = [
    "debug",
    "initialValues",
    "keepDirtyOnReinitialize",
    "mutators",
    "onSubmit",
    "validate",
    "validateOnBlur",
    "callbackScheduler",
    "ignoreUnregister",
];
const tripleEquals = (a, b) => a === b;
const hasAnyError = (errors) => {
    return Object.keys(errors).some((key) => {
        const value = errors[key];
        if (value && typeof value === "object" && !(value instanceof Error)) {
            return hasAnyError(value);
        }
        return typeof value !== "undefined";
    });
};
function convertToExternalFormState({ active, dirtySinceLastSubmit, modifiedSinceLastSubmit, error, errors, initialValues, pristine, submitting, submitFailed, submitSucceeded, submitError, submitErrors, valid, validating, values, }, validationPending) {
    return {
        active: active,
        dirty: !pristine,
        dirtySinceLastSubmit,
        modifiedSinceLastSubmit,
        error,
        errors,
        hasSubmitErrors: !!(submitError ||
            (submitErrors && hasAnyError(submitErrors))),
        hasValidationErrors: !!(error || (errors && hasAnyError(errors))),
        invalid: !valid,
        initialValues: initialValues,
        pristine,
        submitting,
        submitFailed,
        submitSucceeded,
        submitError,
        submitErrors,
        valid,
        validating: validating > 0,
        validationPending,
        values,
    };
}
function notifySubscriber(subscriber, subscription, state, lastState, filter, force) {
    const notification = filter(state, lastState, subscription, force);
    if (notification) {
        subscriber(notification);
        return true;
    }
    return false;
}
function notify({ entries }, state, lastState, filter, force) {
    Object.keys(entries).forEach((key) => {
        const entry = entries[Number(key)];
        // istanbul ignore next
        if (entry) {
            const { subscription, subscriber, notified } = entry;
            if (notifySubscriber(subscriber, subscription, state, lastState, filter, force || !notified)) {
                entry.notified = true;
            }
        }
    });
}
function createForm(config) {
    if (!config) {
        throw new Error("No config specified");
    }
    let { debug, destroyOnUnregister, keepDirtyOnReinitialize, initialValues, mutators, onSubmit, validate, validateOnBlur, callbackScheduler, ignoreUnregister, } = config;
    if (!onSubmit) {
        throw new Error("No onSubmit function specified");
    }
    const state = {
        subscribers: { index: 0, entries: {} },
        fieldSubscribers: Object.create(null),
        fields: Object.create(null),
        formState: {
            asyncErrors: {},
            dirtySinceLastSubmit: false,
            modifiedSinceLastSubmit: false,
            errors: {},
            initialValues: initialValues && { ...initialValues },
            pristine: true,
            submitting: false,
            submitFailed: false,
            submitSucceeded: false,
            resetWhileSubmitting: false,
            valid: true,
            validating: 0,
            values: (initialValues ? { ...initialValues } : {}),
        },
        lastFormState: undefined,
    };
    let inBatch = 0;
    let validationPaused = false;
    let validationBlocked = false;
    let preventNotificationWhileValidationPaused = false;
    let nextFieldInstanceId = 0;
    let nextValidationJobId = 0;
    // Bumped by every validation round that runs the form-level validate.
    // A record-level job is current only for the generation it was started in;
    // a newer round (even a field-scoped one) supersedes it.
    let formValidationGeneration = 0;
    const validationJobs = {};
    const getFormValidationPending = () => Object.keys(validationJobs).some((id) => {
        const job = validationJobs[Number(id)];
        return !!job && !job.settled && job.isCurrent();
    });
    const getFieldValidationPending = (field) => Object.keys(validationJobs).some((id) => {
        const job = validationJobs[Number(id)];
        return (!!job &&
            !job.settled &&
            job.kind === "field" &&
            job.name === field.name &&
            job.isCurrent());
    });
    const startValidationJob = (options) => {
        const id = ++nextValidationJobId;
        const job = {
            id,
            kind: options.kind,
            name: options.name,
            settled: false,
            chain: undefined,
            isCurrent: options.isCurrent,
        };
        // Internal counter keeps `formState.validating` (and the published
        // `validating` boolean) meaning "a Promise is still outstanding",
        // including superseded jobs that have not settled yet.
        state.formState.validating++;
        job.chain = options.promise.then((value) => {
            options.onSettled({ fulfilled: true, value });
        }, (reason) => {
            options.onSettled({ fulfilled: false, reason });
            // Propagate rejection to the submit barrier; the terminal catch below
            // only prevents unhandled-rejection warnings when nobody is awaiting.
            throw reason;
        });
        job.chain.catch(() => {
            // Settlement bookkeeping (counters/notifications) already ran in
            // onSettled; this handler just marks the chain as handled.
        });
        validationJobs[id] = job;
        return job;
    };
    const finishValidationJob = (job) => {
        if (job.settled) {
            return;
        }
        job.settled = true;
        delete validationJobs[job.id];
        if (state.formState.validating > 0) {
            state.formState.validating--;
        }
    };
    const pendingAsyncCallbacks = [];
    let asyncCallbacksScheduled = false;
    const scheduleAsyncCallbacks = () => {
        if (!asyncCallbacksScheduled && pendingAsyncCallbacks.length > 0) {
            asyncCallbacksScheduled = true;
            const scheduler = callbackScheduler || ((callback) => setTimeout(callback, 0));
            scheduler(() => {
                const callbacks = [...pendingAsyncCallbacks];
                pendingAsyncCallbacks.length = 0;
                asyncCallbacksScheduled = false;
                callbacks.forEach(callback => callback());
            });
        }
    };
    const executeCallback = (callback, isAsync) => {
        if (isAsync) {
            pendingAsyncCallbacks.push(callback);
            scheduleAsyncCallbacks();
        }
        else {
            callback();
        }
    };
    const changeValue = (state, name, mutate) => {
        const before = (0, getIn_1.default)(state.formState.values, name);
        const after = mutate(before);
        state.formState.values = ((0, setIn_1.default)(state.formState.values, name, after) || {});
    };
    const renameField = (state, from, to) => {
        if (state.fields[from]) {
            state.fields = Object.assign(Object.create(null), state.fields, {
                [to]: {
                    ...state.fields[from],
                    name: to,
                    // rebind event handlers
                    blur: () => api.blur(to),
                    change: (value) => api.change(to, value),
                    focus: () => api.focus(to),
                    lastFieldState: undefined,
                },
            });
            delete state.fields[from];
            state.fieldSubscribers = Object.assign(Object.create(null), state.fieldSubscribers, {
                [to]: state.fieldSubscribers[from],
            });
            delete state.fieldSubscribers[from];
            const value = (0, getIn_1.default)(state.formState.values, from);
            state.formState.values =
                ((0, setIn_1.default)(state.formState.values, from, undefined) || {});
            state.formState.values = ((0, setIn_1.default)(state.formState.values, to, value) || {});
            delete state.lastFormState;
        }
    };
    // bind state to mutators
    const getMutatorApi = (key) => (...args) => {
        // istanbul ignore next
        if (mutators) {
            // ^^ causes branch coverage warning, but needed to appease the Flow gods
            const mutatableState = {
                formState: state.formState,
                fields: state.fields,
                fieldSubscribers: state.fieldSubscribers,
                lastFormState: state.lastFormState,
            };
            const returnValue = mutators[key](args, mutatableState, {
                changeValue,
                getIn: getIn_1.default,
                renameField,
                resetFieldState: api.resetFieldState,
                setIn: setIn_1.default,
                shallowEqual: shallowEqual_1.default,
            });
            state.formState = mutatableState.formState;
            state.fields = mutatableState.fields;
            state.fieldSubscribers = mutatableState.fieldSubscribers;
            state.lastFormState = mutatableState.lastFormState;
            runValidation(undefined, () => {
                notifyFieldListeners(undefined);
                notifyFormListeners();
            });
            return returnValue;
        }
    };
    const mutatorsApi = mutators
        ? Object.keys(mutators).reduce((result, key) => {
            result[key] = getMutatorApi(key);
            return result;
        }, {})
        : {};
    const runRecordLevelValidation = (setErrors, round) => {
        const jobs = [];
        if (validate) {
            const errorsOrPromise = validate({ ...state.formState.values }); // clone to avoid writing
            if ((0, isPromise_1.default)(errorsOrPromise)) {
                const formGeneration = round.formGeneration;
                const job = startValidationJob({
                    kind: "record",
                    promise: errorsOrPromise,
                    // Only the newest form validation round may write record errors.
                    isCurrent: () => formValidationGeneration === formGeneration,
                    onSettled: (outcome) => {
                        finishValidationJob(job);
                        if (outcome.fulfilled) {
                            setErrors(outcome.value, true);
                        }
                        round.onAsyncSettled();
                    },
                });
                jobs.push(job);
            }
            else {
                setErrors(errorsOrPromise, false);
            }
        }
        return jobs;
    };
    const getValidators = (field) => {
        if (!field || !field.validators) {
            return [];
        }
        return Object.keys(field.validators).reduce((result, index) => {
            const validator = field.validators[Number(index)]();
            if (validator) {
                result.push(validator);
            }
            return result;
        }, []);
    };
    const runFieldLevelValidation = (field, setError, round) => {
        const jobs = [];
        const validators = getValidators(field);
        if (validators.length) {
            let error;
            // Bump validation key once per validation run (all validators share same key).
            // This is the per-field generation that invalidates only this field's
            // previous in-flight results; other fields' generations are untouched.
            field.asyncValidationKey++;
            const fieldValidationKey = field.asyncValidationKey;
            field.instanceId = field.instanceId ?? ++nextFieldInstanceId;
            const fieldInstanceId = field.instanceId;
            round.fieldGenerations[field.name] = fieldValidationKey;
            round.fieldInstances[field.name] = fieldInstanceId;
            validators.forEach((validator) => {
                const errorOrPromise = validator((0, getIn_1.default)(state.formState.values, field.name), state.formState.values, validator.length === 0 || validator.length === 3
                    ? (0, publishFieldState_1.default)(state.formState, field, getFieldValidationPending(field))
                    : undefined);
                if (errorOrPromise && (0, isPromise_1.default)(errorOrPromise)) {
                    // Track async validation with per-field counter (counts every
                    // outstanding Promise for this field instance, superseded ones
                    // included, so `validating` keeps its "Promise still pending" meaning).
                    field.asyncValidationCount++;
                    field.validating = true;
                    const job = startValidationJob({
                        kind: "field",
                        name: field.name,
                        promise: errorOrPromise,
                        // A field job is current only while the same registered instance
                        // still owns the generation this run started. Unregister/
                        // re-register with the same name or a newer run for this field
                        // invalidates it; independent fields are unaffected.
                        isCurrent: () => {
                            const currentField = state.fields[field.name];
                            return (!!currentField &&
                                currentField.instanceId === fieldInstanceId &&
                                currentField.asyncValidationKey === fieldValidationKey);
                        },
                        onSettled: (outcome) => {
                            finishValidationJob(job);
                            const currentField = state.fields[field.name];
                            const sameInstance = !!currentField && currentField.instanceId === fieldInstanceId;
                            // Decrement the outstanding counter on the live instance when
                            // possible (change/blur spread copies carry the count forward);
                            // otherwise settle the captured (possibly unregistered) field.
                            const counterField = sameInstance
                                ? currentField
                                : field;
                            if (counterField.asyncValidationCount > 0) {
                                counterField.asyncValidationCount--;
                            }
                            if (counterField.asyncValidationCount === 0) {
                                counterField.validating = false;
                            }
                            if (outcome.fulfilled) {
                                // Only apply the error if this validation hasn't been
                                // superseded by a newer run for the same field instance.
                                if (sameInstance &&
                                    currentField.asyncValidationKey === fieldValidationKey) {
                                    setError(outcome.value);
                                }
                            }
                            round.onAsyncSettled();
                        },
                    });
                    jobs.push(job);
                }
                else if (!error) {
                    // first registered validator wins
                    error = errorOrPromise;
                }
            });
            setError(error);
        }
        return jobs;
    };
    const runValidation = (fieldChanged, callback) => {
        if (validationPaused) {
            validationBlocked = true;
            callback();
            return;
        }
        const { fields, formState } = state;
        const safeFields = { ...fields };
        let fieldKeys = Object.keys(safeFields);
        if (!validate &&
            !fieldKeys.some((key) => getValidators(safeFields[key]).length)) {
            callback();
            return; // no validation rules
        }
        // pare down field keys to actually validate
        let limitedFieldLevelValidation = false;
        if (fieldChanged) {
            const changedField = safeFields[fieldChanged];
            if (changedField) {
                const { validateFields } = changedField;
                if (validateFields) {
                    limitedFieldLevelValidation = true;
                    fieldKeys = validateFields.length
                        ? validateFields.concat(fieldChanged)
                        : [fieldChanged];
                }
            }
        }
        let recordLevelErrors = {};
        let asyncRecordLevelErrors = {};
        const fieldLevelErrors = {};
        // Per-field generation captured by THIS round, used to keep a stale round's
        // async flush from writing fields that a newer run already owns.
        const roundFieldGenerations = {};
        const roundFieldInstances = {};
        const formGeneration = validate ? ++formValidationGeneration : formValidationGeneration;
        const processErrors = (afterAsync) => {
            const recordCurrent = !afterAsync ||
                formGeneration === 0 ||
                formValidationGeneration === formGeneration;
            // Whether a field target of this round still owns the generation the
            // round started for it. Fields without validators have no captured
            // generation and are reconciled through the record-level merge.
            const isFieldCurrentForRound = (name) => {
                const generation = roundFieldGenerations[name];
                const liveField = fields[name];
                return (generation === undefined ||
                    (!!liveField &&
                        liveField.instanceId === roundFieldInstances[name] &&
                        liveField.asyncValidationKey === generation));
            };
            // A fully current round can run the historical whole-round reconciliation
            // (which clears record errors no longer present in the newest result).
            // A round interleaved with newer rounds for some of its targets instead
            // merges only its still-current contributions into the live errors.
            const wholeRoundCurrent = !afterAsync ||
                (recordCurrent && fieldKeys.every((name) => isFieldCurrentForRound(name)));
            let merged;
            if (!afterAsync) {
                // Synchronous phase keeps the historical merge exactly.
                merged = {
                    ...(limitedFieldLevelValidation ? formState.errors : {}),
                    ...recordLevelErrors,
                    ...formState.asyncErrors,
                };
            }
            else if (wholeRoundCurrent) {
                // Fully current async round: same merge as the original implementation.
                merged = {
                    ...(limitedFieldLevelValidation ? formState.errors : {}),
                    ...recordLevelErrors,
                    ...asyncRecordLevelErrors,
                };
            }
            else {
                // Interleaved/stale round: build on the live published errors and layer
                // only this round's still-current record result.
                merged = { ...formState.errors };
                if (recordCurrent) {
                    merged = {
                        ...merged,
                        ...recordLevelErrors,
                        ...asyncRecordLevelErrors,
                    };
                }
            }
            const forEachError = (fn) => {
                fieldKeys.forEach((name) => {
                    if (fields[name]) {
                        // make sure field is still registered
                        if (afterAsync && !wholeRoundCurrent && !isFieldCurrentForRound(name)) {
                            // A newer run owns this field; leave the live error untouched.
                            return;
                        }
                        // field-level errors take precedent over record-level errors
                        const recordLevelError = (0, getIn_1.default)(recordLevelErrors, name);
                        const asyncRecordLevelError = afterAsync
                            ? (0, getIn_1.default)(asyncRecordLevelErrors, name)
                            : undefined;
                        const errorFromParent = (0, getIn_1.default)(merged, name);
                        const hasFieldLevelValidation = getValidators(safeFields[name])
                            .length;
                        const fieldLevelError = fieldLevelErrors[name];
                        let resolvedError;
                        if (afterAsync && !wholeRoundCurrent && !recordCurrent) {
                            // This round's form validation was superseded by a newer round;
                            // only this round's still-current field result may be applied,
                            // and a falsy/undefined field result must not drag stale record
                            // errors back into the live state.
                            resolvedError =
                                hasFieldLevelValidation && fieldLevelError
                                    ? fieldLevelError
                                    : undefined;
                            if (resolvedError === undefined) {
                                return;
                            }
                        }
                        else {
                            resolvedError =
                                (hasFieldLevelValidation && fieldLevelError) ||
                                    (validate && (asyncRecordLevelError || recordLevelError)) ||
                                    (!recordLevelError && !limitedFieldLevelValidation
                                        ? errorFromParent
                                        : undefined);
                        }
                        fn(name, resolvedError);
                    }
                });
            };
            forEachError((name, error) => {
                merged = (0, setIn_1.default)(merged, name, error) || {};
            });
            forEachError((name, error) => {
                if (error && error[constants_1.ARRAY_ERROR]) {
                    const existing = (0, getIn_1.default)(merged, name);
                    const copy = [...existing];
                    copy[constants_1.ARRAY_ERROR] = error[constants_1.ARRAY_ERROR];
                    merged = (0, setIn_1.default)(merged, name, copy) || {};
                }
            });
            if (!(0, shallowEqual_1.default)(formState.errors, merged)) {
                formState.errors = merged;
            }
            if (afterAsync && recordCurrent) {
                formState.asyncErrors = asyncRecordLevelErrors;
            }
            // The dedicated FORM_ERROR slot follows the synchronous record result of
            // the latest round; a stale round must not overwrite it.
            if (!afterAsync || recordCurrent) {
                formState.error = recordLevelErrors[constants_1.FORM_ERROR];
            }
        };
        // Every async job settlement (fulfilled or rejected, current or superseded)
        // funnels through here: apply whatever is still valid, merge errors and
        // pump the same notification callback the synchronous path uses.
        const handleAsyncSettled = () => {
            processErrors(true);
            callback();
            // If the last outstanding Promise just drained and the last published
            // form state still reported validating, force a form notification so the
            // validating -> false transition is never missed (the round callback may
            // itself be routed through an async callback scheduler).
            if (state.formState.validating === 0 &&
                state.lastFormState &&
                state.lastFormState.validating) {
                notifyFormListeners();
            }
        };
        const roundMeta = {
            fieldGenerations: roundFieldGenerations,
            fieldInstances: roundFieldInstances,
            onAsyncSettled: handleAsyncSettled,
        };
        const jobs = [
            ...runRecordLevelValidation((errors, wasAsync) => {
                if (wasAsync) {
                    asyncRecordLevelErrors = errors || {};
                }
                else {
                    recordLevelErrors = errors || {};
                }
            }, { formGeneration, onAsyncSettled: handleAsyncSettled }),
            ...fieldKeys.reduce((result, name) => {
                const field = fields[name];
                if (!field) {
                    return result;
                }
                return result.concat(runFieldLevelValidation(field, (error) => {
                    fieldLevelErrors[name] = error;
                }, roundMeta));
            }, []),
        ];
        const hasAsyncValidations = jobs.length > 0;
        if (hasAsyncValidations) {
            // Jobs already incremented formState.validating while starting; notify
            // once so subscribers see validating/validationPending with the running
            // work before the synchronous errors are published.
            callback();
        }
        // process sync errors
        processErrors(false);
        // sync errors have been set. notify listeners while we wait for others
        callback();
    };
    const notifyFieldListeners = (name) => {
        if (inBatch) {
            return;
        }
        const { fields, fieldSubscribers, formState } = state;
        const safeFields = { ...fields };
        const notifyField = (name) => {
            const field = safeFields[name];
            const fieldState = (0, publishFieldState_1.default)(formState, field, getFieldValidationPending(field));
            const { lastFieldState } = field;
            field.lastFieldState = fieldState;
            const fieldSubscriber = fieldSubscribers[name];
            if (fieldSubscriber) {
                notify(fieldSubscriber, fieldState, lastFieldState, filterFieldState_1.default, lastFieldState === undefined);
            }
        };
        if (name) {
            notifyField(name);
        }
        else {
            Object.keys(safeFields).forEach(notifyField);
        }
    };
    const markAllFieldsTouched = () => {
        Object.keys(state.fields).forEach((key) => {
            state.fields[key].touched = true;
        });
    };
    const hasSyncErrors = () => !!(state.formState.error || hasAnyError(state.formState.errors));
    const calculateNextFormState = () => {
        const { fields, formState, lastFormState } = state;
        const safeFields = { ...fields };
        const safeFieldKeys = Object.keys(safeFields);
        // calculate dirty/pristine
        let foundDirty = false;
        const dirtyFields = safeFieldKeys.reduce((result, key) => {
            const dirty = !safeFields[key].isEqual((0, getIn_1.default)(formState.values, key), (0, getIn_1.default)(formState.initialValues || {}, key));
            if (dirty) {
                foundDirty = true;
                result[key] = true;
            }
            return result;
        }, {});
        // FIX #487: For unregistered fields, check if their values differ from initialValues
        // This handles cases like FieldArray where the array itself isn't registered
        if (!foundDirty) {
            // Dedupe keys using Set to avoid duplicate checks
            const allKeys = new Set([
                ...Object.keys(formState.values || {}),
                ...Object.keys(formState.initialValues || {})
            ]);
            for (const key of allKeys) {
                if (!safeFields[key]) {
                    const currentValue = formState.values?.[key];
                    const initialValue = formState.initialValues?.[key];
                    if (!(0, shallowEqual_1.default)(currentValue, initialValue)) {
                        foundDirty = true;
                        break;
                    }
                }
            }
        }
        const dirtyFieldsSinceLastSubmit = safeFieldKeys.reduce((result, key) => {
            // istanbul ignore next
            const nonNullLastSubmittedValues = formState.lastSubmittedValues || {}; // || {} is for flow, but causes branch coverage complaint
            if (!safeFields[key].isEqual((0, getIn_1.default)(formState.values, key), (0, getIn_1.default)(nonNullLastSubmittedValues, key))) {
                result[key] = true;
            }
            return result;
        }, {});
        formState.pristine = !foundDirty;
        formState.dirtySinceLastSubmit = !!(formState.lastSubmittedValues &&
            Object.values(dirtyFieldsSinceLastSubmit).some((value) => value));
        formState.modifiedSinceLastSubmit = !!(formState.lastSubmittedValues &&
            // Object.values would treat values as mixed (facebook/flow#2221)
            Object.keys(safeFields).some((value) => safeFields[value].modifiedSinceLastSubmit));
        formState.valid =
            !formState.error &&
                !formState.submitError &&
                !hasAnyError(formState.errors) &&
                !(formState.submitErrors && hasAnyError(formState.submitErrors));
        const nextFormState = convertToExternalFormState(formState, getFormValidationPending());
        const { modified, touched, visited } = safeFieldKeys.reduce((result, key) => {
            result.modified[key] = safeFields[key].modified;
            result.touched[key] = safeFields[key].touched;
            result.visited[key] = safeFields[key].visited;
            return result;
        }, { modified: {}, touched: {}, visited: {} });
        nextFormState.dirtyFields =
            lastFormState && (0, shallowEqual_1.default)(lastFormState.dirtyFields, dirtyFields)
                ? lastFormState.dirtyFields
                : dirtyFields;
        nextFormState.dirtyFieldsSinceLastSubmit =
            lastFormState &&
                (0, shallowEqual_1.default)(lastFormState.dirtyFieldsSinceLastSubmit, dirtyFieldsSinceLastSubmit)
                ? lastFormState.dirtyFieldsSinceLastSubmit
                : dirtyFieldsSinceLastSubmit;
        nextFormState.modified =
            lastFormState && (0, shallowEqual_1.default)(lastFormState.modified, modified)
                ? lastFormState.modified
                : modified;
        nextFormState.touched =
            lastFormState && (0, shallowEqual_1.default)(lastFormState.touched, touched)
                ? lastFormState.touched
                : touched;
        nextFormState.visited =
            lastFormState && (0, shallowEqual_1.default)(lastFormState.visited, visited)
                ? lastFormState.visited
                : visited;
        return lastFormState && (0, shallowEqual_1.default)(lastFormState, nextFormState)
            ? lastFormState
            : nextFormState;
    };
    const callDebug = () => debug &&
        process.env.NODE_ENV !== "production" &&
        debug(calculateNextFormState(), Object.keys(state.fields).reduce((result, key) => {
            result[key] = state.fields[key];
            return result;
        }, {}));
    let notifying = false;
    let scheduleNotification = false;
    const notifyFormListeners = () => {
        if (notifying) {
            scheduleNotification = true;
        }
        else {
            notifying = true;
            callDebug();
            if (!inBatch &&
                !(validationPaused && preventNotificationWhileValidationPaused)) {
                const { lastFormState } = state;
                const nextFormState = calculateNextFormState();
                if (nextFormState !== lastFormState) {
                    state.lastFormState = nextFormState;
                    notify(state.subscribers, nextFormState, lastFormState, filterFormState_1.default);
                }
            }
            notifying = false;
            if (scheduleNotification) {
                scheduleNotification = false;
                notifyFormListeners();
            }
        }
    };
    const beforeSubmit = () => Object.keys(state.fields).some((name) => state.fields[name].beforeSubmit &&
        state.fields[name].beforeSubmit() === false);
    const afterSubmit = () => Object.keys(state.fields).forEach((name) => state.fields[name].afterSubmit && state.fields[name].afterSubmit());
    const resetModifiedAfterSubmit = () => Object.keys(state.fields).forEach((key) => (state.fields[key].modifiedSinceLastSubmit = false));
    // generate initial errors
    runValidation(undefined, () => {
        notifyFormListeners();
    });
    const api = {
        batch: (fn) => {
            inBatch++;
            fn();
            inBatch--;
            notifyFieldListeners(undefined);
            notifyFormListeners();
        },
        blur: (name) => {
            const { fields, formState } = state;
            const previous = fields[name];
            if (previous) {
                // can only blur registered fields
                delete formState.active;
                fields[name] = {
                    ...previous,
                    active: false,
                    touched: true,
                };
                if (validateOnBlur) {
                    runValidation(name, () => {
                        notifyFieldListeners(undefined);
                        notifyFormListeners();
                    });
                }
                else {
                    notifyFieldListeners(undefined);
                    notifyFormListeners();
                }
            }
        },
        change: (name, value) => {
            const { fields, formState } = state;
            if ((0, getIn_1.default)(formState.values, name) !== value) {
                changeValue(state, name, () => value);
                const previous = fields[name];
                if (previous) {
                    // only track modified for registered fields
                    fields[name] = {
                        ...previous,
                        modified: true,
                        modifiedSinceLastSubmit: !!formState.lastSubmittedValues,
                    };
                }
                if (validateOnBlur) {
                    notifyFieldListeners(undefined);
                    notifyFormListeners();
                }
                else {
                    runValidation(name, () => {
                        notifyFieldListeners(undefined);
                        notifyFormListeners();
                    });
                }
            }
        },
        get destroyOnUnregister() {
            return !!destroyOnUnregister;
        },
        set destroyOnUnregister(value) {
            destroyOnUnregister = value;
        },
        get ignoreUnregister() {
            return !!ignoreUnregister;
        },
        set ignoreUnregister(value) {
            ignoreUnregister = value;
        },
        focus: (name) => {
            const field = state.fields[name];
            if (field && !field.active) {
                state.formState.active = name;
                field.active = true;
                field.visited = true;
                notifyFieldListeners(undefined);
                notifyFormListeners();
            }
        },
        mutators: mutatorsApi,
        getFieldState: (name) => {
            const field = state.fields[name];
            return field && field.lastFieldState;
        },
        getRegisteredFields: () => Object.keys(state.fields),
        getState: () => calculateNextFormState(),
        initialize: (data) => {
            const { fields, formState } = state;
            const safeFields = { ...fields };
            const values = typeof data === "function" ? data(formState.values) : data;
            if (!keepDirtyOnReinitialize) {
                formState.values = values;
            }
            // save dirty values
            const savedDirtyValues = keepDirtyOnReinitialize
                ? Object.keys(safeFields).reduce((result, key) => {
                    const field = safeFields[key];
                    const pristine = field.isEqual((0, getIn_1.default)(formState.values, key), (0, getIn_1.default)(formState.initialValues || {}, key));
                    if (!pristine) {
                        // Check if any other registered field is a child of this field
                        // e.g., if key is "customers" and "customers[0].firstName" exists, skip "customers"
                        const hasChildFields = Object.keys(safeFields).some((otherKey) => otherKey !== key && (otherKey.startsWith(key + '[') || otherKey.startsWith(key + '.')));
                        if (!hasChildFields) {
                            result[key] = (0, getIn_1.default)(formState.values, key);
                        }
                    }
                    return result;
                }, {})
                : {};
            // update initialValues and values
            formState.initialValues = values;
            formState.values = values;
            Object.keys(savedDirtyValues).forEach((key) => {
                formState.values =
                    (0, setIn_1.default)(formState.values, key, savedDirtyValues[key]) || {};
            });
            // Recalculate modified flag for all fields based on new initialValues
            Object.keys(safeFields).forEach((key) => {
                const field = safeFields[key];
                const currentValue = (0, getIn_1.default)(formState.values, key);
                const initialValue = (0, getIn_1.default)(formState.initialValues || {}, key);
                const pristine = field.isEqual(currentValue, initialValue);
                field.modified = !pristine;
            });
            runValidation(undefined, () => {
                notifyFieldListeners(undefined);
                notifyFormListeners();
            });
        },
        isValidationPaused: () => validationPaused,
        pauseValidation: (preventNotification = true) => {
            validationPaused = true;
            preventNotificationWhileValidationPaused = preventNotification;
        },
        registerField: (name, subscriber, subscription = {}, fieldConfig) => {
            if (!state.fieldSubscribers[name]) {
                state.fieldSubscribers[name] = { index: 0, entries: {} };
            }
            const index = state.fieldSubscribers[name].index++;
            // save field subscriber callback
            state.fieldSubscribers[name].entries[index] = {
                subscriber: (0, memoize_1.default)(subscriber),
                subscription: subscription,
                notified: false,
            };
            // create initial field state if not exists
            const field = state.fields[name] || {
                active: false,
                afterSubmit: fieldConfig && fieldConfig.afterSubmit,
                beforeSubmit: fieldConfig && fieldConfig.beforeSubmit,
                data: (fieldConfig && fieldConfig.data) || {},
                isEqual: tripleEquals,
                lastFieldState: undefined,
                modified: false,
                modifiedSinceLastSubmit: false,
                name: name,
                touched: false,
                valid: true,
                validateFields: fieldConfig && fieldConfig.validateFields,
                validators: {},
                validating: false,
                asyncValidationCount: 0,
                asyncValidationKey: 0,
                instanceId: undefined,
                visited: false,
                blur: () => api.blur(name),
                change: (value) => api.change(name, value),
                focus: () => api.focus(name),
            };
            // Mutators can create a field in order to keep the field states
            // We must update this field when registerField is called afterwards
            if (typeof field.blur !== 'function')
                field.blur = () => api.blur(name);
            if (typeof field.change !== 'function')
                field.change = (value) => api.change(name, value);
            if (typeof field.focus !== 'function')
                field.focus = () => api.focus(name);
            field.isEqual =
                (fieldConfig && fieldConfig.isEqual) ||
                    (state.fields[name] && state.fields[name].isEqual) ||
                    tripleEquals;
            // Ensure instanceId and async validation counters exist (for fields created by mutators)
            field.instanceId = field.instanceId ?? ++nextFieldInstanceId;
            field.asyncValidationCount = field.asyncValidationCount ?? 0;
            field.asyncValidationKey = field.asyncValidationKey ?? 0;
            state.fields[name] = field;
            let haveValidator = false;
            const silent = fieldConfig && fieldConfig.silent;
            const isAsync = fieldConfig && fieldConfig.async;
            const notify = () => {
                const callback = () => {
                    if (silent && state.fields[name]) {
                        notifyFieldListeners(name);
                    }
                    else {
                        notifyFormListeners();
                        notifyFieldListeners(undefined);
                    }
                };
                executeCallback(callback, !!isAsync);
            };
            if (fieldConfig) {
                haveValidator = !!(fieldConfig.getValidator && fieldConfig.getValidator());
                if (fieldConfig.getValidator) {
                    state.fields[name].validators[index] = fieldConfig.getValidator;
                }
                const noValueInFormState = (0, getIn_1.default)(state.formState.values, name) === undefined;
                const currentValue = (0, getIn_1.default)(state.formState.values, name);
                const currentInitialValue = (0, getIn_1.default)(state.formState.initialValues, name);
                if (fieldConfig.initialValue !== undefined &&
                    (noValueInFormState ||
                        currentValue === currentInitialValue)
                // only initialize if we don't yet have any value for this field
                ) {
                    state.formState.initialValues = (0, setIn_1.default)(state.formState.initialValues || {}, name, fieldConfig.initialValue);
                    state.formState.values = ((0, setIn_1.default)(state.formState.values || {}, name, fieldConfig.initialValue) || {});
                    runValidation(undefined, notify);
                }
                else if (
                // Fix #988: Update initialValue when field's initialValue prop changes
                // (e.g., after submit when the "saved" value changes)
                // but don't overwrite user's current value
                fieldConfig.initialValue !== undefined &&
                    fieldConfig.initialValue !== currentInitialValue &&
                    currentValue !== undefined) {
                    state.formState.initialValues = (0, setIn_1.default)(state.formState.initialValues || {}, name, fieldConfig.initialValue);
                    // Re-run validation since dirty state may have changed
                    runValidation(undefined, notify);
                }
                // only use defaultValue if we don't yet have any value for this field
                if (fieldConfig.defaultValue !== undefined &&
                    fieldConfig.initialValue === undefined &&
                    (0, getIn_1.default)(state.formState.initialValues, name) === undefined &&
                    noValueInFormState) {
                    state.formState.values = ((0, setIn_1.default)(state.formState.values || {}, name, fieldConfig.defaultValue) || {});
                }
            }
            if (haveValidator) {
                runValidation(undefined, notify);
            }
            else {
                notify();
            }
            return () => {
                let validatorRemoved = false;
                // istanbul ignore next
                if (state.fields[name] && state.fields[name].validators) {
                    // state.fields[name] may have been removed by a mutator (e.g., renameField #191)
                    validatorRemoved = !!(state.fields[name].validators[index] &&
                        state.fields[name].validators[index]());
                    delete state.fields[name].validators[index];
                }
                let hasFieldSubscribers = !!state.fieldSubscribers[name];
                if (hasFieldSubscribers && state.fieldSubscribers[name].entries) {
                    // state.fieldSubscribers[name] may have been removed by a mutator (e.g., renameField #191)
                    delete state.fieldSubscribers[name].entries[index];
                }
                let lastOne = hasFieldSubscribers &&
                    state.fieldSubscribers[name] &&
                    state.fieldSubscribers[name].entries &&
                    !Object.keys(state.fieldSubscribers[name].entries).length;
                if (lastOne) {
                    delete state.fieldSubscribers[name];
                    delete state.fields[name];
                    if (validatorRemoved) {
                        state.formState.errors =
                            (0, setIn_1.default)(state.formState.errors, name, undefined) || {};
                    }
                    if (destroyOnUnregister && !ignoreUnregister) {
                        state.formState.values =
                            (0, setIn_1.default)(state.formState.values, name, undefined, true) || {};
                    }
                }
                if (!silent) {
                    if (validatorRemoved) {
                        runValidation(undefined, () => {
                            notifyFormListeners();
                            notifyFieldListeners(undefined);
                        });
                    }
                    else if (lastOne) {
                        // values or errors may have changed
                        notifyFormListeners();
                    }
                }
            };
        },
        reset: (initialValues = state.formState.initialValues) => {
            if (state.formState.submitting) {
                state.formState.resetWhileSubmitting = true;
            }
            state.formState.submitFailed = false;
            state.formState.submitSucceeded = false;
            delete state.formState.submitError;
            delete state.formState.submitErrors;
            delete state.formState.lastSubmittedValues;
            api.initialize((initialValues || {}));
        },
        /**
         * Resets all field flags (e.g. touched, visited, etc.) to their initial state
         */
        resetFieldState: (name) => {
            const field = state.fields[name];
            state.fields[name] = {
                ...field,
                ...{
                    active: false,
                    lastFieldState: undefined,
                    modified: false,
                    touched: false,
                    valid: true,
                    validating: false,
                    // Preserve instanceId, asyncValidationCount but bump key to invalidate in-flight validations
                    instanceId: field.instanceId ?? ++nextFieldInstanceId,
                    asyncValidationCount: field.asyncValidationCount ?? 0,
                    asyncValidationKey: (field.asyncValidationKey ?? 0) + 1,
                    visited: false,
                },
            };
            runValidation(undefined, () => {
                notifyFieldListeners(undefined);
                notifyFormListeners();
            });
        },
        /**
         * Returns the form to a clean slate; that is:
         * - Clear all values
         * - Resets all fields to their initial state
         */
        restart: (initialValues = state.formState.initialValues) => {
            api.batch(() => {
                for (const name in state.fields) {
                    const field = state.fields[name];
                    state.fields[name] = {
                        ...field,
                        ...{
                            active: false,
                            lastFieldState: undefined,
                            modified: false,
                            modifiedSinceLastSubmit: false,
                            touched: false,
                            valid: true,
                            validating: false,
                            // Preserve instanceId, asyncValidationCount but bump key to invalidate in-flight validations
                            instanceId: field.instanceId ?? ++nextFieldInstanceId,
                            asyncValidationCount: field.asyncValidationCount ?? 0,
                            asyncValidationKey: (field.asyncValidationKey ?? 0) + 1,
                            visited: false,
                        },
                    };
                }
                api.reset((initialValues || {}));
            });
        },
        resumeValidation: () => {
            validationPaused = false;
            preventNotificationWhileValidationPaused = false;
            if (validationBlocked) {
                // validation was attempted while it was paused, so run it now
                runValidation(undefined, () => {
                    notifyFieldListeners(undefined);
                    notifyFormListeners();
                });
            }
            validationBlocked = false;
        },
        setConfig: (name, value) => {
            switch (name) {
                case "debug":
                    debug = (typeof value === "function" ? value : undefined);
                    break;
                case "destroyOnUnregister":
                    destroyOnUnregister = value;
                    break;
                case "ignoreUnregister":
                    ignoreUnregister = value;
                    break;
                case "initialValues":
                    api.initialize(value);
                    break;
                case "keepDirtyOnReinitialize":
                    keepDirtyOnReinitialize = value;
                    break;
                case "mutators":
                    mutators = value;
                    if (value) {
                        Object.keys(mutatorsApi).forEach((key) => {
                            if (!(key in value)) {
                                delete mutatorsApi[key];
                            }
                        });
                        Object.keys(value).forEach((key) => {
                            mutatorsApi[key] = getMutatorApi(key);
                        });
                    }
                    else {
                        Object.keys(mutatorsApi).forEach((key) => {
                            delete mutatorsApi[key];
                        });
                    }
                    break;
                case "onSubmit":
                    onSubmit = value;
                    break;
                case "validate":
                    validate = value;
                    runValidation(undefined, () => {
                        notifyFieldListeners(undefined);
                        notifyFormListeners();
                    });
                    break;
                case "validateOnBlur":
                    validateOnBlur = value;
                    break;
                case "callbackScheduler":
                    callbackScheduler = value;
                    break;
                default:
                    throw new Error("Unrecognised option " + name);
            }
        },
        setCallbackScheduler: (scheduler) => {
            callbackScheduler = scheduler;
        },
        submit: () => {
            const { formState } = state;
            if (formState.submitting) {
                return Promise.resolve(undefined);
            }
            formState.lastSubmittedValues = { ...formState.values };
            // Call beforeSubmit first to allow fields to format values (e.g., formatOnBlur)
            // before validation runs. This ensures that when submitting via Enter key,
            // the formatOnBlur logic runs before checking for sync errors.
            const submitIsBlocked = beforeSubmit();
            if (submitIsBlocked) {
                return Promise.resolve(undefined);
            }
            if (hasSyncErrors()) {
                markAllFieldsTouched();
                resetModifiedAfterSubmit();
                state.formState.submitFailed = true;
                notifyFormListeners();
                notifyFieldListeners(undefined);
                return Promise.resolve(undefined);
            }
            // Only clear submit errors if we're actually proceeding with submission
            delete formState.submitErrors;
            delete formState.submitError;
            // Wait only for validation work whose results are still current for the
            // present values -- the exact set reported by `validationPending`.
            // Superseded jobs (e.g. a previous username request whose Promise never
            // resolves) stay in `validationJobs` for `validating` but must not block
            // submitting the current value. The latest round of form-level validate
            // is always current until a newer round starts, so it still blocks.
            const currentValidationJobs = Object.keys(validationJobs)
                .map((key) => validationJobs[Number(key)])
                .filter((job) => job && !job.settled && job.isCurrent());
            if (currentValidationJobs.length) {
                // still waiting on still-valid async validation to complete...
                return Promise.all(currentValidationJobs.map((job) => job.chain)).then(() => api.submit(), (err) => {
                    console.error(err);
                    return undefined;
                });
            }
            let resolvePromise;
            let completeCalled = false;
            const complete = (errors) => {
                formState.submitting = false;
                const { resetWhileSubmitting } = formState;
                if (resetWhileSubmitting) {
                    formState.resetWhileSubmitting = false;
                }
                if (errors && hasAnyError(errors)) {
                    formState.submitFailed = true;
                    formState.submitSucceeded = false;
                    formState.submitErrors = errors;
                    formState.submitError = errors[constants_1.FORM_ERROR];
                    markAllFieldsTouched();
                }
                else {
                    if (!resetWhileSubmitting) {
                        formState.submitFailed = false;
                        formState.submitSucceeded = true;
                    }
                    afterSubmit();
                }
                notifyFormListeners();
                notifyFieldListeners(undefined);
                completeCalled = true;
                if (resolvePromise) {
                    resolvePromise(errors);
                }
                return errors;
            };
            formState.submitting = true;
            formState.submitFailed = false;
            formState.submitSucceeded = false;
            formState.lastSubmittedValues = { ...formState.values };
            resetModifiedAfterSubmit();
            // onSubmit is either sync, callback or async with a Promise
            const result = onSubmit(formState.values, api, complete);
            if (!completeCalled) {
                if (result && (0, isPromise_1.default)(result)) {
                    // onSubmit is async with a Promise
                    notifyFormListeners(); // let everyone know we are submitting
                    notifyFieldListeners(undefined); // notify fields also
                    return result.then((value) => {
                        complete(value);
                        return value;
                    }, (error) => {
                        complete(undefined);
                        throw error;
                    });
                }
                else if (onSubmit.length >= 3) {
                    // must be async, so we should return a Promise
                    notifyFormListeners(); // let everyone know we are submitting
                    notifyFieldListeners(undefined); // notify fields also
                    return new Promise((resolve) => {
                        resolvePromise = resolve;
                    });
                }
                else {
                    // onSubmit is sync
                    complete(result);
                }
            }
            return Promise.resolve(undefined);
        },
        subscribe: (subscriber, subscription) => {
            if (!subscriber) {
                throw new Error("No callback given.");
            }
            if (!subscription) {
                throw new Error("No subscription provided. What values do you want to listen to?");
            }
            const memoized = (0, memoize_1.default)(subscriber);
            const { subscribers } = state;
            const index = subscribers.index++;
            subscribers.entries[index] = {
                subscriber: memoized,
                subscription: subscription,
                notified: false,
            };
            const nextFormState = calculateNextFormState();
            notifySubscriber(memoized, subscription, nextFormState, nextFormState, filterFormState_1.default, true);
            return () => {
                delete subscribers.entries[index];
            };
        },
        // useSyncExternalStore compatible APIs
        subscribeFieldState: (name, onChange, subscription) => {
            // Subscribe to field changes using the existing registerField mechanism
            return api.registerField(name, onChange, subscription);
        },
        getFieldSnapshot: (name) => {
            const field = state.fields[name];
            if (!field) {
                return undefined;
            }
            return (0, publishFieldState_1.default)(state.formState, field, getFieldValidationPending(field));
        },
        subscribeFormState: (onChange, subscription) => {
            // Subscribe to form changes using the existing subscribe mechanism
            return api.subscribe(onChange, subscription);
        },
        getFormSnapshot: () => {
            return calculateNextFormState();
        },
    };
    return api;
}
exports.default = createForm;
