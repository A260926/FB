(function (undefined) {
    // Named-slot support for the component binding.
    //
    // Caller-side slot declarations live in the component element's child nodes. They are bound with
    // the caller's own binding context inside a detached "keeper" element so that surrounding control
    // flow bindings (if/foreach/...) can add and remove declarations reactively. Component-template
    // slot outlets project clones of the declared nodes, still bound against the caller's context,
    // optionally extended with an explicit $slot value supplied by the child component.

    var registryDomDataKey = ko.utils.domData.nextKey(),
        registryContextKey = ko.utils.createSymbolOrString('_ko_slotRegistry'),
        defaultSlotName = '$default';

    function isVirtualSlotDeclaration(node) {
        return (node.nodeType === 8) && ko.virtualElements.hasBindingValue(node);
    }

    function isVirtualEndComment(node) {
        if (node.nodeType !== 8 || ko.virtualElements.hasBindingValue(node)) {
            return false;
        }
        var text = node.nodeValue != null ? node.nodeValue : node.text;
        return /^\s*\/ko\s*$/.test(text);
    }

    function getBindingsString(node) {
        if (node.nodeType === 1) {
            return node.getAttribute('data-bind');
        }
        if (isVirtualSlotDeclaration(node)) {
            return ko.virtualElements.virtualNodeBindingValue(node);
        }
        return null;
    }

    function hasSlotBinding(node) {
        // Purely syntactic detection: a node declares a slot when its (unevaluated) bindings include
        // a "slot" key. Evaluating here would fail for expressions whose context only exists later
        // (for example $parent inside a foreach that has not been bound yet).
        var bindingsString = getBindingsString(node);
        if (!bindingsString) {
            return false;
        }
        var keyValueArray = ko.expressionRewriting.parseObjectLiteral(bindingsString);
        return ko.expressionRewriting.keyValueArrayContainsKey(keyValueArray, 'slot');
    }

    function getDeclarationNodes(node) {
        if (node.nodeType === 8) {
            return ko.utils.makeArray(ko.virtualElements.childNodes(node));
        }
        // <template> elements expose their contents through .content; other elements use childNodes.
        if (node.nodeName && node.nodeName.toLowerCase() === 'template' && node.content) {
            return ko.utils.makeArray(node.content.childNodes);
        }
        return ko.utils.makeArray(node.childNodes);
    }

    function getDefaultSlotNodes(allNodes) {
        // The default slot receives every caller node that is not part of an explicit slot
        // declaration. A virtual (comment) slot declaration excludes its whole comment range.
        var result = [], i = 0;
        while (i < allNodes.length) {
            var node = allNodes[i];

            if (node.nodeType === 8 && ko.virtualElements.hasBindingValue(node) && hasSlotBinding(node)) {
                i++;
                var depth = 1;
                while (i < allNodes.length && depth > 0) {
                    var inner = allNodes[i];
                    if (inner.nodeType === 8 && ko.virtualElements.hasBindingValue(inner)) {
                        depth++;
                    } else if (isVirtualEndComment(inner)) {
                        depth--;
                        if (depth === 0) {
                            break;
                        }
                    }
                    i++;
                }
                i++; // skip the matching end comment
                continue;
            }

            if (node.nodeType === 1 && hasSlotBinding(node)) {
                i++;
                continue;
            }

            if (node.nodeType === 3 && !ko.utils.stringTrim(node.nodeValue)) {
                i++;
                continue;
            }

            result.push(node);
            i++;
        }
        return result;
    }

    function findRegistry(node, bindingContext) {
        // The binding context carries the registry of the component being rendered. This also works
        // for virtual (comment) component elements, whose rendered nodes are siblings rather than
        // DOM descendants and therefore cannot be reached by walking parent nodes.
        if (bindingContext && bindingContext[registryContextKey]) {
            return bindingContext[registryContextKey];
        }

        // Fallback for content bound without the context marker (e.g. slot declarations in the keeper).
        var current = node;
        while (current) {
            var registry = ko.utils.domData.get(current, registryDomDataKey);
            if (registry) {
                return registry;
            }
            current = current.parentNode;
        }
        return null;
    }

    function templateContainsSlotOutlet(nodes) {
        // Deep scan of a component template for any element or virtual (comment) node carrying a
        // "slot" outlet binding. Only such components need their caller nodes bound in the keeper.
        for (var i = 0; i < nodes.length; i++) {
            var node = nodes[i];
            if (node.nodeType === 1) {
                if (hasSlotBinding(node)) {
                    return true;
                }
                if (node.childNodes && node.childNodes.length && templateContainsSlotOutlet(node.childNodes)) {
                    return true;
                }
            } else if (node.nodeType === 8 && ko.virtualElements.hasBindingValue(node) && hasSlotBinding(node)) {
                return true;
            }
        }
        return false;
    }

    function SlotRegistry(hostElement, outerContext) {
        this.hostElement = hostElement;
        this.outerContext = outerContext;
        this.registrations = {};       // slotName -> array of { nodes, outerContext }
        this.versionSignals = {};      // slotName -> observable bumped on register/unregister
        this.outletInstances = {};     // slotName -> array of OutletInstance in document order
        this.keeper = hostElement.ownerDocument.createElement('div');
        this.keeperBound = false;      // the keeper is only bound once a loaded template uses outlets

        ko.utils.domData.set(hostElement, registryDomDataKey, this);
        ko.utils.domData.set(this.keeper, registryDomDataKey, this);

        var self = this;
        ko.utils.domNodeDisposal.addDisposeCallback(hostElement, function () {
            self.dispose();
        });
    }

    SlotRegistry.prototype.usesSlots = function (templateNodes) {
        return templateContainsSlotOutlet(ko.utils.makeArray(templateNodes));
    };

    SlotRegistry.prototype.ensureKeeperBound = function () {
        // Bind the caller's nodes in the caller's own binding context, lazily: components without
        // slot outlets keep the legacy behaviour where $componentTemplateNodes are bound later by
        // the template binding in the child context.
        if (!this.keeperBound) {
            this.keeperBound = true;
            ko.applyBindingsToDescendants(this.outerContext, this.keeper);
        }
    };

    SlotRegistry.prototype.versionSignal = function (slotName) {
        if (!this.versionSignals[slotName]) {
            this.versionSignals[slotName] = ko.observable(0);
        }
        return this.versionSignals[slotName];
    };

    SlotRegistry.prototype.registerSlot = function (slotName, nodes, bindingContext) {
        var registration = { 'nodes': nodes, 'outerContext': bindingContext };
        if (!this.registrations[slotName]) {
            this.registrations[slotName] = [];
        }
        this.registrations[slotName].push(registration);
        this.versionSignal(slotName)(this.versionSignal(slotName)() + 1);
        return registration;
    };

    SlotRegistry.prototype.unregisterSlot = function (slotName, registration) {
        var list = this.registrations[slotName];
        if (list) {
            ko.utils.arrayRemoveItem(list, registration);
            if (!list.length) {
                delete this.registrations[slotName];
            }
            this.versionSignal(slotName)(this.versionSignal(slotName)() + 1);
        }
    };

    SlotRegistry.prototype.currentSlot = function (slotName) {
        // Reading the version signal inside an outlet computed creates the dependency that drives
        // fallback <-> projection switching when declarations are added or removed.
        this.versionSignal(slotName)();
        var list = this.registrations[slotName];
        return list && list.length ? list[0] : null;
    };

    SlotRegistry.prototype.claimOutlet = function (slotName, outletElement) {
        var list = this.outletInstances[slotName] || (this.outletInstances[slotName] = []);
        var instance = ko.utils.arrayFirst(list, function (candidate) {
            return !candidate.claimed;
        });
        if (!instance) {
            instance = new OutletInstance(this, slotName, list.length);
            list.push(instance);
        }
        instance.claimed = true;
        instance.captureFallback(outletElement);
        instance.attach(outletElement);
        return instance;
    };

    SlotRegistry.prototype.beginRender = function () {
        // Every outlet gets re-created when the component template is redrawn. Mark the existing
        // instances so they can be reclaimed (same slot name, same document-order position) or pruned.
        ko.utils.objectForEach(this.outletInstances, function (slotName, list) {
            for (var i = 0; i < list.length; i++) {
                list[i].claimed = false;
            }
        });
    };

    SlotRegistry.prototype.pruneOrphans = function () {
        ko.utils.objectForEach(this.outletInstances, function (slotName, list) {
            for (var i = list.length - 1; i >= 0; i--) {
                // An instance is orphaned when the current render never claimed it, or when its outlet
                // element was removed outright (for example by a surrounding foreach) and never reattached.
                if (!list[i].claimed || !list[i].element) {
                    list[i].dispose();
                    list.splice(i, 1);
                }
            }
            // Keep occurrence indexes dense so the next redraw claims instances in template order.
            for (var j = 0; j < list.length; j++) {
                list[j].index = j;
            }
        });
    };

    SlotRegistry.prototype.salvageProjectedNodes = function () {
        // Called before the component element is emptied. Move the live projected content of every
        // slot-mode outlet into its detached keeper, together with its bindings. emptyNode() then
        // only removes the outlet markers and any fallback content. Every outlet in this registry
        // belongs to this component (nested components carry their own registry marker), so no
        // containment check is needed - this also covers virtual (comment) component elements.
        ko.utils.objectForEach(this.outletInstances, function (slotName, list) {
            for (var i = 0; i < list.length; i++) {
                var instance = list[i];
                if (instance.mode === 'slot' && instance.element) {
                    var children = ko.utils.makeArray(ko.virtualElements.childNodes(instance.element));
                    for (var j = 0; j < children.length; j++) {
                        instance.keeper.appendChild(children[j]);
                    }
                    instance.element = null;
                    instance.mountedElement = null;
                }
            }
        });
    };

    SlotRegistry.prototype.schedulePrune = function () {
        var self = this;
        ko.tasks.schedule(function () {
            self.pruneOrphans();
        });
    };

    SlotRegistry.prototype.dispose = function () {
        if (this.disposed) {
            return;
        }
        this.disposed = true;
        ko.utils.objectForEach(this.outletInstances, function (slotName, list) {
            for (var i = 0; i < list.length; i++) {
                list[i].dispose();
            }
        });
        this.outletInstances = {};
        this.registrations = {};
        // The keeper is detached from the document; removeNode each child so element and
        // virtual (comment) bindings alike get their dispose callbacks.
        ko.utils.emptyDomNode(this.keeper);
    };

    function OutletInstance(registry, slotName, index) {
        this.registry = registry;
        this.slotName = slotName;
        this.index = index;
        this.claimed = false;
        this.mode = null;                 // 'slot' | 'fallback'
        this.element = null;              // outlet element currently attached (may predate its first render)
        this.mountedElement = null;       // outlet element whose children currently mirror the keeper
        this.fallbackMountedElement = null; // outlet element holding the currently bound fallback DOM
        this.registration = null;
        this.keeper = registry.hostElement.ownerDocument.createElement('div');
        this.fallbackKeeper = registry.hostElement.ownerDocument.createElement('div');

        // Projected slot data supplied by the child component. Read inside the projected context's
        // extend callback so the context (and every binding depending on it) updates when it changes.
        this.dataSignal = ko.observable();
        // The outlet's fallback template, captured once and cloned (in the child context) on demand.
        this.fallbackNodes = null;
    }

    OutletInstance.prototype.captureFallback = function (outletElement) {
        // Detach the component author's fallback markup before a projection can replace the
        // outlet's children. The nodes are unbound at this point (the slot binding controls
        // descendant bindings); fresh clones get bound in the child context whenever fallback shows.
        // Re-captured on every redraw so a switched component's own fallback wins.
        ko.utils.emptyDomNode(this.fallbackKeeper);
        var nodes = ko.utils.makeArray(ko.virtualElements.childNodes(outletElement));
        for (var i = 0; i < nodes.length; i++) {
            this.fallbackKeeper.appendChild(nodes[i]);
        }
        this.fallbackNodes = nodes;
    };

    OutletInstance.prototype.attach = function (outletElement) {
        var self = this;
        this.element = outletElement;
        ko.utils.domNodeDisposal.addDisposeCallback(outletElement, function () {
            if (self.element !== outletElement) {
                return;
            }
            self.element = null;
            self.mountedElement = null;
            // The outlet marker went away (component redraw or removal). Any projected nodes it held
            // were salvaged into the keeper beforehand; here we only need to drop the reference and
            // let the next render reclaim or prune this instance.
            self.registry.schedulePrune();
        });
    };

    OutletInstance.prototype.mountKeeperNodes = function (outletElement) {
        ko.virtualElements.setDomNodeChildren(outletElement, ko.utils.makeArray(this.keeper.childNodes));
        this.element = outletElement;
        this.mountedElement = outletElement;
    };

    OutletInstance.prototype.renderSlot = function (registration, outletElement) {
        if (this.mode === 'slot') {
            // A different declaration now supplies this slot: release the previous projection first.
            this.disposeRendered();
        } else if (this.mode === 'fallback') {
            // Tear down the currently mounted fallback clone before the projection takes its place.
            this.removeMountedFallback();
        }

        // A fresh clone and a fresh binding set every time a slot is (re)provided.
        var self = this;
        var clonedNodes = ko.utils.cloneNodes(registration.nodes);
        ko.utils.setDomNodeChildren(this.keeper, clonedNodes);
        var projectedContext = registration.outerContext['extend'](function (ctx) {
            // Only $slot is added: $data/$parent/$root and friends still describe the caller.
            // Reading the signal here makes the context (and bindings such as $slot.id) reactive.
            ctx['$slot'] = self.dataSignal();
        });
        ko.applyBindingsToDescendants(projectedContext, this.keeper);

        this.mode = 'slot';
        this.registration = registration;
        if (outletElement) {
            this.mountKeeperNodes(outletElement);
        }
    };

    OutletInstance.prototype.removeMountedFallback = function () {
        if (this.fallbackMountedElement) {
            ko.virtualElements.emptyNode(this.fallbackMountedElement);
            this.fallbackMountedElement = null;
        }
    };

    OutletInstance.prototype.renderFallback = function (outletElement, childBindingContext) {
        if (this.mode === 'slot') {
            // Releasing the projection also releases every subscription its bindings created.
            this.disposeRendered();
        }
        if (this.fallbackMountedElement === outletElement) {
            // The fallback for this exact outlet element is already bound.
            this.element = outletElement;
            return;
        }
        this.removeMountedFallback();

        // Instantiate the component's own fallback template in the child component context.
        var fallbackClone = ko.utils.cloneNodes(this.fallbackNodes);
        ko.virtualElements.setDomNodeChildren(outletElement, fallbackClone);
        ko.applyBindingsToDescendants(childBindingContext, outletElement);

        this.mode = 'fallback';
        this.mountedElement = null;
        this.fallbackMountedElement = outletElement;
        this.element = outletElement;
    };

    OutletInstance.prototype.disposeRendered = function () {
        if (this.mode === 'slot') {
            ko.utils.emptyDomNode(this.keeper);
            this.registration = null;
        } else if (this.mode === 'fallback') {
            this.removeMountedFallback();
        }
        this.mode = null;
        this.mountedElement = null;
        this.fallbackMountedElement = null;
    };

    OutletInstance.prototype.dispose = function () {
        this.disposeRendered();
        ko.utils.emptyDomNode(this.fallbackKeeper);
        ko.utils.emptyDomNode(this.keeper);
    };

    ko.bindingHandlers['slot'] = {
        'init': function (element, valueAccessor, allBindings, viewModel, bindingContext) {
            var descriptor = ko.utils.unwrapObservable(valueAccessor());
            var registry = findRegistry(element, bindingContext);
            if (!registry) {
                throw new Error('The "slot" binding can only be used inside a component that provides slots');
            }

            if (typeof descriptor === 'string') {
                // Caller-side declaration: <template data-bind="slot: someName"> ... </template>
                // or <!-- ko slot: someName --> ... <!-- /ko -->. Its descendants are not bound here;
                // they are instantiated by the matching outlet in the caller's binding context. The
                // name may itself be observable, in which case the declaration moves between slots.
                var currentName, currentRegistration;
                ko.computed(function () {
                    var newName = ko.utils.unwrapObservable(valueAccessor());
                    if (newName === currentName) {
                        return;
                    }
                    if (currentRegistration) {
                        registry.unregisterSlot(currentName, currentRegistration);
                    }
                    currentName = newName;
                    currentRegistration = registry.registerSlot(newName, getDeclarationNodes(element), bindingContext);
                }, null, { 'disposeWhenNodeIsRemoved': element });

                ko.utils.domNodeDisposal.addDisposeCallback(element, function () {
                    if (currentRegistration) {
                        registry.unregisterSlot(currentName, currentRegistration);
                        currentRegistration = null;
                    }
                });
                return { 'controlsDescendantBindings': true };
            }

            if (descriptor === null || typeof descriptor !== 'object' || !Object.prototype.hasOwnProperty.call(descriptor, 'name')) {
                throw new Error('The "slot" outlet binding requires an object with a "name" property');
            }

            // Component-template outlet: data-bind="slot: { name: 'x', data: someValue }"
            var instance = registry.claimOutlet(ko.utils.unwrapObservable(descriptor['name']), element);

            ko.computed(function () {
                var currentDescriptor = ko.utils.unwrapObservable(valueAccessor()),
                    outletName = ko.utils.unwrapObservable(currentDescriptor['name']),
                    hasData = Object.prototype.hasOwnProperty.call(currentDescriptor, 'data'),
                    slotData = hasData ? ko.utils.unwrapObservable(currentDescriptor['data']) : bindingContext['$data'];

                if (outletName !== instance.slotName) {
                    // The outlet's name is dynamic: move its instance from the old slot's list to the
                    // new one and release content rendered for the old slot.
                    var oldList = registry.outletInstances[instance.slotName];
                    if (oldList) {
                        ko.utils.arrayRemoveItem(oldList, instance);
                    }
                    var newList = registry.outletInstances[outletName] || (registry.outletInstances[outletName] = []);
                    newList.push(instance);
                    instance.slotName = outletName;
                    instance.disposeRendered();
                }

                instance.dataSignal(slotData);

                var registration = registry.currentSlot(outletName);
                if (registration) {
                    if (instance.mode === 'slot' && instance.registration === registration) {
                        // Existing projection: bindings update in place. Only re-mount when the
                        // component redraw gave us a replacement outlet element.
                        if (instance.mountedElement !== element) {
                            instance.mountKeeperNodes(element);
                        }
                    } else {
                        instance.renderSlot(registration, element);
                    }
                } else {
                    instance.renderFallback(element, bindingContext);
                }
            }, null, { 'disposeWhenNodeIsRemoved': element });

            return { 'controlsDescendantBindings': true };
        }
    };

    ko.virtualElements.allowedBindings['slot'] = true;

    ko.components._slotSupport = {
        'SlotRegistry': SlotRegistry,
        'registryDomDataKey': registryDomDataKey,
        'registryContextKey': registryContextKey,
        'defaultSlotName': defaultSlotName,
        'hasSlotBinding': hasSlotBinding,
        'getDefaultSlotNodes': getDefaultSlotNodes
    };
})();
