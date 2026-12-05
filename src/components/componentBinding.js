(function(undefined) {
    var componentLoadingOperationUniqueId = 0;

    ko.bindingHandlers['component'] = {
        'init': function(element, valueAccessor, ignored1, ignored2, bindingContext) {
            var currentViewModel,
                currentLoadingOperationId,
                afterRenderSub,
                disposeAssociatedComponentViewModel = function () {
                    var currentViewModelDispose = currentViewModel && currentViewModel['dispose'];
                    if (typeof currentViewModelDispose === 'function') {
                        currentViewModelDispose.call(currentViewModel);
                    }
                    if (afterRenderSub) {
                        afterRenderSub.dispose();
                    }
                    afterRenderSub = null;
                    currentViewModel = null;
                    // Any in-flight loading operation is no longer relevant, so make sure we ignore its completion
                    currentLoadingOperationId = null;
                },
                originalChildNodes = ko.utils.makeArray(ko.virtualElements.childNodes(element)),
                slotSupport = ko.components._slotSupport,
                slotRegistry = new slotSupport['SlotRegistry'](element, bindingContext);

            // Move the caller's nodes into a detached keeper. They are bound lazily (only once the
            // loaded component template turns out to contain slot outlets), in the caller's own
            // binding context, so control-flow bindings around declarations stay alive for the
            // lifetime of the component. Slotless components keep the legacy binding behaviour.
            var keeper = slotRegistry.keeper;
            for (var i = 0; i < originalChildNodes.length; i++) {
                keeper.appendChild(originalChildNodes[i]);
            }
            var defaultSlotNodes = slotSupport['getDefaultSlotNodes'](originalChildNodes);
            if (defaultSlotNodes.length) {
                slotRegistry.registerSlot(slotSupport['defaultSlotName'], defaultSlotNodes, bindingContext);
            }

            ko.virtualElements.emptyNode(element);
            ko.utils.domNodeDisposal.addDisposeCallback(element, disposeAssociatedComponentViewModel);

            ko.computed(function () {
                var value = ko.utils.unwrapObservable(valueAccessor()),
                    componentName, componentParams;

                if (typeof value === 'string') {
                    componentName = value;
                } else {
                    componentName = ko.utils.unwrapObservable(value['name']);
                    componentParams = ko.utils.unwrapObservable(value['params']);
                }

                if (!componentName) {
                    throw new Error('No component name specified');
                }

                var asyncContext = ko.bindingEvent.startPossiblyAsyncContentBinding(element, bindingContext);

                var loadingOperationId = currentLoadingOperationId = ++componentLoadingOperationUniqueId;
                ko.components.get(componentName, function(componentDefinition) {
                    // If this is not the current load operation for this element, ignore it.
                    if (currentLoadingOperationId !== loadingOperationId) {
                        return;
                    }

                    // Clean up previous state
                    disposeAssociatedComponentViewModel();

                    // Instantiate and bind new component. Implicitly this cleans any old DOM nodes.
                    if (!componentDefinition) {
                        throw new Error('Unknown component \'' + componentName + '\'');
                    }

                    // Salvage live projected content (and its bindings) before the old template DOM is
                    // removed, so surviving slots are not recreated by the child's own redraw.
                    slotRegistry.salvageProjectedNodes();
                    slotRegistry.beginRender();
                    cloneTemplateIntoElement(componentName, componentDefinition, element);

                    // Only components whose template contains slot outlets need the caller's nodes
                    // bound in the caller context (and the slot machinery active at all).
                    var usesSlots = slotRegistry.usesSlots(componentDefinition['template']);
                    if (usesSlots) {
                        slotRegistry.ensureKeeperBound();
                    }

                    var componentInfo = {
                        'element': element,
                        'templateNodes': originalChildNodes
                    };

                    var componentViewModel = createViewModel(componentDefinition, componentParams, componentInfo),
                        childBindingContext = asyncContext['createChildContext'](componentViewModel, {
                            'extend': function(ctx) {
                                ctx['$component'] = componentViewModel;
                                ctx['$componentTemplateNodes'] = originalChildNodes;
                                // Lets every slot outlet inside the template find the registry of this
                                // component, including outlets rendered by virtual (comment) elements.
                                ctx[slotSupport['registryContextKey']] = slotRegistry;
                            }
                        });

                    if (componentViewModel && componentViewModel['koDescendantsComplete']) {
                        afterRenderSub = ko.bindingEvent.subscribe(element, ko.bindingEvent.descendantsComplete, componentViewModel['koDescendantsComplete'], componentViewModel);
                    }

                    currentViewModel = componentViewModel;
                    ko.applyBindingsToDescendants(childBindingContext, element);
                    slotRegistry.pruneOrphans();
                });
            }, null, { disposeWhenNodeIsRemoved: element });

            return { 'controlsDescendantBindings': true };
        }
    };

    ko.virtualElements.allowedBindings['component'] = true;

    function cloneTemplateIntoElement(componentName, componentDefinition, element) {
        var template = componentDefinition['template'];
        if (!template) {
            throw new Error('Component \'' + componentName + '\' has no template');
        }

        var clonedNodesArray = ko.utils.cloneNodes(template);
        ko.virtualElements.setDomNodeChildren(element, clonedNodesArray);
    }

    function createViewModel(componentDefinition, componentParams, componentInfo) {
        var componentViewModelFactory = componentDefinition['createViewModel'];
        return componentViewModelFactory
            ? componentViewModelFactory.call(componentDefinition, componentParams, componentInfo)
            : componentParams; // Template-only component
    }

})();
