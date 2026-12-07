(function () {
    var captionPlaceholder = {};
    var keyedStateDomDataKey = ko.utils.domData.nextKey();

    function applyToObject(object, predicate, defaultValue) {
        var predicateType = typeof predicate;
        if (predicateType == "function")    // Given a function; run it against the data value
            return predicate(object);
        else if (predicateType == "string") // Given a string; treat it as a property name on the data value
            return object[predicate];
        else                                // Given no optionsText arg; use the data value itself
            return defaultValue;
    }

    // Returns the accessor supplied for optionsKey, or undefined if optionsKey isn't in use.
    // A key accessor is either a property name or a function that derives a key from the option value.
    function getKeyAccessor(allBindings) {
        if (!allBindings['has']('optionsKey'))
            return undefined;
        var accessor = ko.utils.unwrapObservable(allBindings.get('optionsKey'));
        return accessor === null || accessor === undefined ? undefined : accessor;
    }

    // The value that an option actually carries. Without optionsValue this is the array entry itself;
    // with optionsValue it is the result of applying optionsValue to the entry.
    function getEntryValue(arrayEntry, allBindings) {
        return ko.utils.unwrapObservable(applyToObject(arrayEntry, allBindings.get('optionsValue'), arrayEntry));
    }

    function readRawKey(value, keyAccessor) {
        var key = typeof keyAccessor === 'function'
            ? keyAccessor(value)
            : value[keyAccessor];
        return ko.utils.unwrapObservable(key);
    }

    function isValidKey(key) {
        return (typeof key === 'string' && key.length > 0) ||
               (typeof key === 'number' && isFinite(key));
    }

    // Type is part of a key's identity, so the number 1 and the string '1' are different keys.
    function keyToken(key) {
        return typeof key === 'number' ? 'n:' + key : 's:' + key;
    }

    function validateKeyAccessor(keyAccessor) {
        if (typeof keyAccessor !== 'function' && typeof keyAccessor !== 'string')
            throw new Error("optionsKey must be a property name or a function");
    }

    function strictKeyForValue(value, keyAccessor) {
        var key;
        try {
            key = readRawKey(value, keyAccessor);
        } catch (e) {
            throw new Error("Unable to read optionsKey: " + (e && e.message ? e.message : e));
        }
        if (!isValidKey(key))
            throw new Error("optionsKey must return a non-empty string or a finite number");
        return key;
    }

    // Reads a model value's key without letting a bad key abort the whole binding. A null/undefined
    // model value represents the empty (caption) selection and has no key.
    function modelKeyInfo(value, keyAccessor) {
        if (value === null || value === undefined)
            return null;
        try {
            var key = readRawKey(value, keyAccessor);
            return isValidKey(key) ? { key: key, token: keyToken(key) } : null;
        } catch (e) {
            return null;
        }
    }

    // Builds the effective catalog (caption excluded) in option order and validates it. This runs
    // before any option nodes or selection state are touched, so a bad key or duplicate leaves the
    // select exactly as it was.
    function buildKeyedState(filteredArray, allBindings) {
        var keyAccessor = getKeyAccessor(allBindings);
        if (keyAccessor === undefined)
            return null;
        validateKeyAccessor(keyAccessor);

        var records = [],
            lookup = {},
            captionIndex = -1;

        for (var i = 0; i < filteredArray.length; i++) {
            var arrayEntry = filteredArray[i];
            if (arrayEntry === captionPlaceholder) {
                // The caption is its own empty selection; keys are never read from it.
                captionIndex = i;
                records.push({ index: i, entry: arrayEntry, caption: true, value: undefined, key: undefined, token: null });
                continue;
            }

            var value = getEntryValue(arrayEntry, allBindings),
                key = strictKeyForValue(value, keyAccessor),
                token = keyToken(key);

            if (lookup[token]) {
                throw new Error("Duplicate optionsKey value: " + (typeof key === 'number' ? key : "'" + key + "'"));
            }

            var record = { index: i, entry: arrayEntry, caption: false, value: value, key: key, token: token };
            lookup[token] = record;
            records.push(record);
        }

        return {
            records: records,
            lookup: lookup,
            captionIndex: captionIndex,
            keyAccessor: keyAccessor,
            mappingInProgress: false
        };
    }

    function fallbackRecord(state) {
        if (state.captionIndex >= 0)
            return state.records[state.captionIndex];
        return state.records.length ? state.records[0] : null;
    }

    function planSingleSelection(state, modelValue, allowUnset) {
        var selectedRecord = fallbackRecord(state),
            value = selectedRecord && !selectedRecord.caption ? selectedRecord.value : undefined,
            writeValue = false,
            info = modelKeyInfo(modelValue, state.keyAccessor);

        if (info) {
            var record = state.lookup[info.token];
            if (record) {
                selectedRecord = record;
                value = record.value;
                writeValue = modelValue !== value;
            } else if (allowUnset) {
                // Keep the caller's object and show no selection until the key returns.
                selectedRecord = null;
                value = modelValue;
            } else {
                // Fall back to the catalog's caption (empty selection) or its first entry and
                // hand the model over to that fallback value, exactly like the legacy path.
                writeValue = modelValue !== value;
            }
        } else if (modelValue === undefined || modelValue === null || modelValue === '') {
            // A blank value means the caption (empty selection) when one is present, matching the
            // legacy select value semantics.
            if (state.captionIndex >= 0) {
                selectedRecord = state.records[state.captionIndex];
                value = undefined;
                writeValue = !allowUnset && modelValue !== undefined;
            } else if (!allowUnset) {
                writeValue = modelValue !== value;
            } else {
                selectedRecord = null;
            }
        } else if (!allowUnset) {
            // A non-empty model object with an invalid or missing key is treated like a key that
            // isn't in the catalog.
            writeValue = modelValue !== value;
        } else {
            selectedRecord = null;
            value = undefined;
        }

        return {
            mode: 'single',
            selectedRecord: selectedRecord,
            value: value,
            writeValue: writeValue
        };
    }

    function sameValuesByIdentity(a, b) {
        if (!a || typeof a.length !== 'number' || a.length !== b.length)
            return false;
        for (var i = 0; i < b.length; i++) {
            if (a[i] !== b[i])
                return false;
        }
        return true;
    }

    function planMultipleSelection(state, modelValue) {
        var selectedTokens = {},
            values = [],
            isArray = !!(modelValue && typeof modelValue.length === 'number');

        if (isArray) {
            for (var i = 0; i < modelValue.length; i++) {
                var info = modelKeyInfo(modelValue[i], state.keyAccessor);
                if (!info || selectedTokens[info.token])
                    continue;                       // Each key appears at most once, in the model's order.
                var record = state.lookup[info.token];
                if (!record)
                    continue;                       // The catalog no longer contains this key.
                selectedTokens[info.token] = true;
                values.push(record.value);          // Hand over to the catalog's current object.
            }
        }

        return {
            mode: 'multiple',
            selectedTokens: selectedTokens,
            values: values,
            applyToDom: isArray,
            writeValues: isArray && !sameValuesByIdentity(modelValue, values)
        };
    }

    function applyPlanToDom(element, state, plan) {
        if (!state || !plan)
            return;

        if (plan.mode === 'single') {
            var index = plan.selectedRecord ? plan.selectedRecord.index : -1;
            if (element.selectedIndex !== index)
                element.selectedIndex = index;
        } else if (plan.applyToDom) {
            var options = element.options,
                recordCount = Math.min(options.length, state.records.length);
            for (var i = 0; i < recordCount; i++) {
                var record = state.records[i],
                    isSelected = !record.caption && !!plan.selectedTokens[record.token];
                if (options[i].selected !== isSelected)
                    ko.utils.setOptionNodeSelectionState(options[i], isSelected);
            }
        }
    }

    function readModelBinding(allBindings, bindingKey) {
        var property = ko.dependencyDetection.ignore(function () {
                return allBindings.get(bindingKey);
            }),
            value = ko.utils.peekObservable(property);
        return { property: property, value: value };
    }

    function allowUnsetEnabled(allBindings) {
        return allBindings.get('valueAllowUnset') && allBindings['has']('value');
    }

    function commitPlan(allBindings, plan, property, bindingKey) {
        if (plan.mode === 'single') {
            if (plan.writeValue) {
                ko.dependencyDetection.ignore(function () {
                    ko.expressionRewriting.writeValueToProperty(property, allBindings, bindingKey, plan.value, true);
                });
            }
        } else if (plan.writeValues) {
            ko.dependencyDetection.ignore(function () {
                ko.expressionRewriting.writeValueToProperty(property, allBindings, bindingKey, plan.values, true);
            });
        }
    }

    function planForElement(state, element, allBindings) {
        if (element.multiple) {
            if (!allBindings['has']('selectedOptions'))
                return null;
            return planMultipleSelection(state, readModelBinding(allBindings, 'selectedOptions').value);
        }
        if (!allBindings['has']('value'))
            return null;
        return planSingleSelection(state, readModelBinding(allBindings, 'value').value, allowUnsetEnabled(allBindings));
    }

    function syncKeyedSelection(element, allBindings, state, commit) {
        if (!state)
            return null;

        var bindingKey = element.multiple ? 'selectedOptions' : 'value',
            plan = planForElement(state, element, allBindings);
        if (!plan)
            return null;

        applyPlanToDom(element, state, plan);
        if (commit)
            commitPlan(allBindings, plan, readModelBinding(allBindings, bindingKey).property, bindingKey);
        return plan;
    }

    // Called for each newly created option (whole-array refresh) and for an option rebuilt because
    // optionsText read an observable. During a whole-array mapping the record is already present;
    // a single-option rebuild re-reads the option's actual value and key and validates it first.
    function updateKeyedRecordFromOption(state, arrayEntry, option) {
        if (arrayEntry === captionPlaceholder)
            return;
        for (var i = 0; i < state.records.length; i++) {
            var record = state.records[i];
            if (record.entry !== arrayEntry || record.caption)
                continue;

            var value = ko.selectExtensions.readValue(option),
                key = strictKeyForValue(value, state.keyAccessor),
                token = keyToken(key);

            if (record.token !== token) {
                if (state.lookup[token] && state.lookup[token] !== record) {
                    // Restore the old mapping before reporting the conflict.
                    state.lookup[record.token] = record;
                    throw new Error("Duplicate optionsKey value: " + (typeof key === 'number' ? key : "'" + key + "'"));
                }
                if (record.token && state.lookup[record.token] === record)
                    delete state.lookup[record.token];
                state.lookup[token] = record;
            }
            record.value = value;
            record.key = key;
            record.token = token;
            return;
        }
    }

    function optionShouldBeSelected(state, plan, arrayEntry) {
        if (!plan)
            return false;
        if (plan.mode === 'single')
            return !!(plan.selectedRecord && plan.selectedRecord.entry === arrayEntry);
        for (var i = 0; i < state.records.length; i++) {
            var record = state.records[i];
            if (record.entry === arrayEntry)
                return !record.caption && !!plan.selectedTokens[record.token];
        }
        return false;
    }

    // During an optionsText-driven single-option rebuild the replacement option is checked against
    // the catalog before it is swapped in, so a bad key never leaves a half-updated control.
    function checkRebuiltOptionKey(element, arrayEntry, option) {
        var state = ko.utils.domData.get(element, keyedStateDomDataKey);
        if (!state || state.mappingInProgress || arrayEntry === captionPlaceholder)
            return;
        for (var i = 0; i < state.records.length; i++) {
            var record = state.records[i];
            if (record.caption || record.entry !== arrayEntry)
                continue;
            var key = strictKeyForValue(ko.selectExtensions.readValue(option), state.keyAccessor),
                token = keyToken(key);
            if (token !== record.token && state.lookup[token] && state.lookup[token] !== record) {
                throw new Error("Duplicate optionsKey value: " + (typeof key === 'number' ? key : "'" + key + "'"));
            }
            return;
        }
    }

    ko.bindingHandlers['options'] = {
        'init': function(element) {
            if (ko.utils.tagNameLower(element) !== "select")
                throw new Error("options binding applies only to SELECT elements");

            // Remove all existing <option>s.
            while (element.length > 0) {
                element.remove(0);
            }

            // Ensures that the binding processor doesn't try to bind the options
            return { 'controlsDescendantBindings': true };
        },
        'update': function (element, valueAccessor, allBindings) {
            function selectedOptions() {
                return ko.utils.arrayFilter(element.options, function (node) { return node.selected; });
            }

            var selectWasPreviouslyEmpty = element.length == 0,
                multiple = element.multiple,
                previousScrollTop = (!selectWasPreviouslyEmpty && multiple) ? element.scrollTop : null,
                unwrappedArray = ko.utils.unwrapObservable(valueAccessor()),
                valueAllowUnset = allBindings.get('valueAllowUnset') && allBindings['has']('value'),
                includeDestroyed = allBindings.get('optionsIncludeDestroyed'),
                arrayToDomNodeChildrenOptions = {},
                keyedState = null,
                keyed = getKeyAccessor(allBindings) !== undefined,
                keyedSelection = keyed && (multiple
                    ? allBindings['has']('selectedOptions')
                    : allBindings['has']('value')),
                captionValue,
                filteredArray,
                previousSelectedValues = [];

            if (!valueAllowUnset && !keyedSelection) {
                if (multiple) {
                    previousSelectedValues = ko.utils.arrayMap(selectedOptions(), ko.selectExtensions.readValue);
                } else if (element.selectedIndex >= 0) {
                    previousSelectedValues.push(ko.selectExtensions.readValue(element.options[element.selectedIndex]));
                }
            }

            if (unwrappedArray) {
                if (typeof unwrappedArray.length == "undefined") // Coerce single value into array
                    unwrappedArray = [unwrappedArray];

                // Filter out any entries marked as destroyed
                filteredArray = ko.utils.arrayFilter(unwrappedArray, function(item) {
                    return includeDestroyed || item === undefined || item === null || !ko.utils.unwrapObservable(item['_destroy']);
                });

                // If caption is included, add it to the array
                if (allBindings['has']('optionsCaption')) {
                    captionValue = ko.utils.unwrapObservable(allBindings.get('optionsCaption'));
                    // If caption value is null or undefined, don't show a caption
                    if (captionValue !== null && captionValue !== undefined) {
                        filteredArray.unshift(captionPlaceholder);
                    }
                }
            } else {
                // If a falsy value is provided (e.g., null), we'll simply empty the select element
            }

            // Validate the keyed catalog before anything is mapped to the DOM or written to the model.
            // A throw here leaves the old option nodes and the old selection state untouched.
            if (keyed && filteredArray) {
                keyedState = buildKeyedState(filteredArray, allBindings);
                keyedState.mappingInProgress = true;
                ko.utils.domData.set(element, keyedStateDomDataKey, keyedState);
            } else {
                ko.utils.domData.set(element, keyedStateDomDataKey, undefined);
            }

            // The following functions can run at two different times:
            // The first is when the whole array is being updated directly from this binding handler.
            // The second is when an observable value for a specific array entry is updated.
            // oldOptions will be empty in the first case, but will be filled with the previously generated option in the second.
            var itemUpdate = false;
            function optionForArrayItem(arrayEntry, index, oldOptions) {
                if (oldOptions.length) {
                    previousSelectedValues = !valueAllowUnset && !keyedSelection && oldOptions[0].selected ? [ ko.selectExtensions.readValue(oldOptions[0]) ] : [];
                    itemUpdate = true;
                }
                var option = element.ownerDocument.createElement("option");
                if (arrayEntry === captionPlaceholder) {
                    ko.utils.setTextContent(option, allBindings.get('optionsCaption'));
                    ko.selectExtensions.writeValue(option, undefined);
                } else {
                    // Apply a value to the option element
                    var optionValue = applyToObject(arrayEntry, allBindings.get('optionsValue'), arrayEntry);
                    ko.selectExtensions.writeValue(option, ko.utils.unwrapObservable(optionValue));

                    // Apply some text to the option element
                    var optionText = applyToObject(arrayEntry, allBindings.get('optionsText'), optionValue);
                    ko.utils.setTextContent(option, optionText);

                    if (keyed && oldOptions.length)
                        checkRebuiltOptionKey(element, arrayEntry, option);
                }
                return [option];
            }

            // By using a beforeRemove callback, we delay the removal until after new items are added. This fixes a selection
            // problem in IE<=8 and Firefox. See https://github.com/knockout/knockout/issues/1208
            arrayToDomNodeChildrenOptions['beforeRemove'] =
                function (option) {
                    element.removeChild(option);
                };

            function setSelectionCallback(arrayEntry, newOptions) {
                if (itemUpdate && valueAllowUnset) {
                    // The model value is authoritative, so make sure its value is the one selected
                    ko.bindingEvent.notify(element, ko.bindingEvent.childrenComplete);
                } else if (previousSelectedValues.length) {
                    // IE6 doesn't like us to assign selection to OPTION nodes before they're added to the document.
                    // That's why we first added them without selection. Now it's time to set the selection.
                    var isSelected = ko.utils.arrayIndexOf(previousSelectedValues, ko.selectExtensions.readValue(newOptions[0])) >= 0;
                    ko.utils.setOptionNodeSelectionState(newOptions[0], isSelected);

                    // If this option was changed from being selected during a single-item update, notify the change
                    if (itemUpdate && !isSelected) {
                        ko.dependencyDetection.ignore(ko.utils.triggerEvent, null, [element, "change"]);
                    }
                }
            }

            function keyedCallback(arrayEntry, newOptions) {
                var state = ko.utils.domData.get(element, keyedStateDomDataKey);
                if (!state)
                    return;

                if (state.mappingInProgress) {
                    // While the whole catalog is being mapped, records already reflect the array.
                    // Mark this option as selected according to the current model, so a rebuilt
                    // selected option stays selected even before the final reconciliation.
                    var plan = planForElement(state, element, allBindings);
                    if (plan)
                        ko.utils.setOptionNodeSelectionState(newOptions[0], optionShouldBeSelected(state, plan, arrayEntry));
                } else {
                    // A single option was rebuilt (optionsText read an observable). Refresh its
                    // record, then reconcile the whole selection and hand the model over to the
                    // catalog's current objects.
                    updateKeyedRecordFromOption(state, arrayEntry, newOptions[0]);
                    if (itemUpdate && valueAllowUnset) {
                        ko.bindingEvent.notify(element, ko.bindingEvent.childrenComplete);
                    } else {
                        syncKeyedSelection(element, allBindings, state, true);
                    }
                }
            }

            var callback = keyedSelection
                ? function (arrayEntry, newOptions) {
                    keyedCallback(arrayEntry, newOptions);
                    if (allBindings['has']('optionsAfterRender') && typeof allBindings.get('optionsAfterRender') == "function") {
                        ko.dependencyDetection.ignore(allBindings.get('optionsAfterRender'), null, [newOptions[0], arrayEntry !== captionPlaceholder ? arrayEntry : undefined]);
                    }
                }
                : setSelectionCallback;
            if (!keyedSelection && allBindings['has']('optionsAfterRender') && typeof allBindings.get('optionsAfterRender') == "function") {
                callback = function(arrayEntry, newOptions) {
                    setSelectionCallback(arrayEntry, newOptions);
                    ko.dependencyDetection.ignore(allBindings.get('optionsAfterRender'), null, [newOptions[0], arrayEntry !== captionPlaceholder ? arrayEntry : undefined]);
                };
            }

            ko.utils.setDomNodeChildrenFromArrayMapping(element, filteredArray, optionForArrayItem, arrayToDomNodeChildrenOptions, callback);

            if (keyedState) {
                keyedState.mappingInProgress = false;
                if (keyedSelection) {
                    // The catalog, not the current option node order, drives selection during a refresh.
                    syncKeyedSelection(element, allBindings, keyedState, true);
                }
            }

            if (!valueAllowUnset && !keyedSelection) {
                // Determine if the selection has changed as a result of updating the options list
                var selectionChanged;
                if (multiple) {
                    // For a multiple-select box, compare the new selection count to the previous one
                    // But if nothing was selected before, the selection can't have changed
                    selectionChanged = previousSelectedValues.length && selectedOptions().length < previousSelectedValues.length;
                } else {
                    // For a single-select box, compare the current value to the previous value
                    // But if nothing was selected before or nothing is selected now, just look for a change in selection
                    selectionChanged = (previousSelectedValues.length && element.selectedIndex >= 0)
                        ? (ko.selectExtensions.readValue(element.options[element.selectedIndex]) !== previousSelectedValues[0])
                        : (previousSelectedValues.length || element.selectedIndex >= 0);
                }

                // Ensure consistency between model value and selected option.
                // If the dropdown was changed so that selection is no longer the same,
                // notify the value or selectedOptions binding.
                if (selectionChanged) {
                    ko.dependencyDetection.ignore(ko.utils.triggerEvent, null, [element, "change"]);
                }
            }

            if (valueAllowUnset || ko.computedContext.isInitial()) {
                ko.bindingEvent.notify(element, ko.bindingEvent.childrenComplete);
            }

            // Workaround for IE bug
            ko.utils.ensureSelectElementIsRenderedCorrectly(element);

            if (previousScrollTop && Math.abs(previousScrollTop - element.scrollTop) > 20)
                element.scrollTop = previousScrollTop;
        }
    };
    ko.bindingHandlers['options'].optionValueDomDataKey = ko.utils.domData.nextKey();

    // Helpers used by the value and selectedOptions bindings. They only act when the options binding
    // on this element is using optionsKey and has finished validating/mapping its catalog.
    function getKeyedStateForElement(element) {
        var state = ko.utils.domData.get(element, keyedStateDomDataKey);
        return state && !state.mappingInProgress ? state : null;
    }

    ko.bindingHandlers['options'].resolveKeyedValue = function (element, allBindings, modelValue) {
        var state = getKeyedStateForElement(element);
        if (!state || element.multiple || !allBindings['has']('value') || getKeyAccessor(allBindings) === undefined)
            return null;
        return planSingleSelection(state, modelValue, allowUnsetEnabled(allBindings));
    };

    ko.bindingHandlers['options'].resolveKeyedSelectedValues = function (element, allBindings, modelValue) {
        var state = getKeyedStateForElement(element);
        if (!state || !element.multiple || !allBindings['has']('selectedOptions'))
            return null;
        return planMultipleSelection(state, modelValue);
    };

    ko.bindingHandlers['options'].applyKeyedPlan = function (element, plan) {
        var state = getKeyedStateForElement(element);
        if (state && plan)
            applyPlanToDom(element, state, plan);
    };
})();
