var STOP = 1;
var FORCED_STOP = 2;

/**
 * Manager
 * @param {HTMLElement} element
 * @param {Object} [options]
 * @constructor
 */
function Manager(element, options) {
    this.options = assign({}, Hammer.defaults, options || {});

    this.options.inputTarget = this.options.inputTarget || element;

    this.handlers = {};
    this.session = {};
    this.recognizers = [];
    this.oldCssProps = {};

    // suspend()/resume() state. `_suspended` is a plain boolean latch so
    // repeated suspend/resume calls are idempotent (no nesting counter).
    this._suspended = false;
    // The contact group that must stay isolated until every pointer/touch
    // belonging to it has ended or been cancelled. Null while no isolation
    // group is active; otherwise `{ ids: { [contactId]: true } }`.
    this._quarantine = null;
    // Tracks the recognition/dispatch chain currently on the stack so a
    // suspend() invoked from inside a gesture listener can silence the
    // remainder of that same input's emission chain.
    this._chainDepth = 0;
    this._chainAborted = false;

    this.element = element;
    this.input = createInputInstance(this);
    this.touchAction = new TouchAction(this, this.options.touchAction);

    toggleCssProps(this, true);

    each(this.options.recognizers, function(item) {
        var recognizer = this.add(new (item[0])(item[1]));
        item[2] && recognizer.recognizeWith(item[2]);
        item[3] && recognizer.requireFailure(item[3]);
    }, this);
}

Manager.prototype = {
    constructor: Manager,

    /**
     * set options
     * @param {Object} options
     * @returns {Manager}
     */
    set: function(options) {
        if (options.cssProps) {
            this.element && toggleCssProps(this, false);
        }
        assign(this.options, options);

        // Options that need a little more setup
        if (options.cssProps) {
            this.element && toggleCssProps(this, true);
        }
        if (options.touchAction) {
            this.touchAction.update();
        }
        if (options.inputTarget) {
            // Clean up existing event listeners and reinitialize
            this.input.destroy();
            this.input.target = options.inputTarget;
            this.input.init();
        }
        if (options.enable !== undefined && !boolOrFn(this.options.enable, [this])) {
            this.stop(true);
            each(this.recognizers, function(recognizer) {
                recognizer.reset();
                recognizer.state = STATE_POSSIBLE;
            });
        }
        return this;
    },

    /**
     * stop recognizing for this session.
     * This session will be discarded, when a new [input]start event is fired.
     * When forced, the recognizer cycle is stopped immediately.
     * @param {Boolean} [force]
     */
    stop: function(force) {
        this.session.stopped = force ? FORCED_STOP : STOP;
    },

    /**
     * Suspend gesture recognition while an overlay (for example a modal
     * dialog with its own input surface) owns the interaction. The DOM
     * listeners stay attached and the input layer keeps tracking contacts,
     * so finger ends and cancels that arrive while suspended are still
     * observed.
     *
     * Semantics:
     *  - chainable and idempotent: repeated calls are no-ops; there is no
     *    nested suspend count.
     *  - gestures that have already started (pan/pinch/...) are terminated
     *    immediately, each with exactly one `<event>cancel` notice; the
     *    forced cancel adds neither the plain event nor direction/scale
     *    additional events. Recognizers that had not started stay quiet.
     *  - all pending tap/doubletap/press timers and multi-tap history are
     *    discarded; a press already emitted for an old finger never gets a
     *    matching pressup.
     *  - the active contact group is isolated. Isolation survives resume:
     *    while any contact of the group (old fingers, contacts added while
     *    suspended, or contacts joining after resume before the group drains)
     *    is still down, recognition stays blocked. Only after every contact
     *    has ended/cancelled may a brand-new contact start a fresh session.
     * @returns {Manager} this
     */
    suspend: function() {
        if (this._suspended) {
            return this;
        }
        this._suspended = true;

        // Seed the isolation group from the contacts the input path currently
        // tracks as active (PointerEventInput.store / TouchInput.targetIds).
        this._quarantine = { ids: this._collectContactIds() };

        // Force-stop the current session so the in-flight recognize loop stops
        // feeding further recognizers; the normal isFirst path resets the
        // session when the next brand-new contact starts.
        this.stop(true);

        this._emitSuspensionCancels();
        this._abortRecognizerActivity();

        // When suspend() is invoked from inside a dispatch chain (a panstart
        // listener, ...), arm the marker so the remainder of THIS input's
        // emission chain cannot notify the plain event, direction extras or
        // other recognizers. Cancellation notices were already dispatched.
        if (this._chainDepth > 0) {
            this._chainAborted = true;
        }
        return this;
    },

    /**
     * Resume recognition after the overlay closed. Pre-suspension actions are
     * not continued and recognizer configuration and event subscriptions are
     * unchanged. The contact isolation group is only released once it is
     * fully drained (see suspend).
     *
     * Idempotent: repeated calls while not suspended are no-ops.
     * @returns {Manager} this
     */
    resume: function() {
        if (!this._suspended) {
            return this;
        }
        this._suspended = false;

        if (this._quarantine && Object.keys(this._quarantine.ids).length === 0) {
            this._quarantine = null;
        }
        return this;
    },

    /**
     * Recognition is suppressed while suspended or while a quarantine group
     * is still draining after resume.
     * @returns {Boolean}
     */
    _isolationActive: function() {
        return !!this._suspended || !!this._quarantine;
    },

    /**
     * Fold one normalized input event into the active isolation group.
     * Called from the shared inputHandler for every event that reaches an
     * input implementation, including events dispatched while suspended
     * (listeners are never removed and options.enable is never toggled).
     * @param {Number} eventType INPUT_START/INPUT_MOVE/INPUT_END/INPUT_CANCEL
     * @param {Object} input normalized input data
     */
    noteIsolationInput: function(eventType, input) {
        var quarantine = this._quarantine;
        if (!quarantine) {
            return;
        }

        var ids = quarantine.ids;
        var changed = input.changedPointers || [];
        var i;
        var id;

        if (eventType & (INPUT_END | INPUT_CANCEL)) {
            // The changed pointers are exactly the contacts that ended or
            // were cancelled; drop them from the group.
            for (i = 0; i < changed.length; i++) {
                id = contactIdOf(changed[i]);
                if (id !== undefined) {
                    delete ids[id];
                }
            }
        } else {
            // Start/move: every current pointer belongs to the group, so
            // contacts added during isolation (even after resume) join it.
            var pointers = input.pointers || [];
            for (i = 0; i < pointers.length; i++) {
                id = contactIdOf(pointers[i]);
                if (id !== undefined) {
                    ids[id] = true;
                }
            }
        }

        // After resume the group releases itself once fully drained. While
        // still suspended the group object is retained (it may be empty) so
        // new contacts arriving during the suspension join the same window.
        if (!this._suspended && Object.keys(ids).length === 0) {
            this._quarantine = null;
        }
    },

    /**
     * Collect the ids of the contacts the active input implementation tracks
     * as down. Uses its authoritative live bookkeeping rather than the last
     * input (whose pointer list can already contain ended contacts).
     * @returns {Object} id -> true map
     */
    _collectContactIds: function() {
        var ids = {};
        var input = this.input;

        if (input) {
            if (Array.isArray(input.store)) {
                // PointerEventInput keeps the live event of each pointerId.
                each(input.store, function(ev) {
                    var id = contactIdOf(ev);
                    if (id !== undefined) {
                        ids[id] = true;
                    }
                });
            } else if (input.targetIds) {
                // TouchInput keyes its collected target touch identifiers.
                each(input.targetIds, function(_value, id) {
                    ids[id] = true;
                });
            } else if (input.touch && input.touch.targetIds) {
                // TouchMouseInput wraps a TouchInput plus a MouseInput.
                each(input.touch.targetIds, function(_value, id) {
                    ids[id] = true;
                });
                if (input.mouse && input.mouse.pressed) {
                    ids.mouse = true;
                }
            } else if (input.pressed) {
                // MouseInput only has a boolean pressed state.
                ids.mouse = true;
            }
        }

        return ids;
    },

    /**
     * Dispatch exactly one `<event>cancel` for each recognizer that is in an
     * active BEGAN/CHANGED state. The notice goes through emit() directly, so
     * Recognizer.emit's normal start/move/plain/additional/end sequence is
     * bypassed: the forced cancellation produces only the cancel event.
     * Recognizers still POSSIBLE/FAILED/RECOGNIZED are not notified.
     */
    _emitSuspensionCancels: function() {
        var self = this;
        var session = this.session;

        each(this.recognizers, function(recognizer) {
            var state = recognizer.state;
            if (!(state & (STATE_BEGAN | STATE_CHANGED))) {
                return;
            }

            var base = session.currentInput || session.prevInput;
            var cancelInput = base ? assign({}, base) : {};
            cancelInput.eventType = INPUT_CANCEL;
            // A synthetic cancel must not carry a direction/scale extra.
            delete cancelInput.additionalEvent;

            self.emit(recognizer.options.event + 'cancel', cancelInput);
        });
    },

    /**
     * Clear recognizer-owned timers and transient gesture/multi-tap state so
     * nothing scheduled before suspension fires afterwards, and return every
     * recognizer to POSSIBLE. Configuration and handlers are not modified.
     */
    _abortRecognizerActivity: function() {
        this.session.curRecognizer = null;
        this.session.currentInput = null;

        each(this.recognizers, function(recognizer) {
            if (typeof recognizer.abort === 'function') {
                recognizer.abort();
            } else {
                recognizer.reset();
                recognizer.state = STATE_POSSIBLE;
            }
        });
    },

    /**
     * run the recognizers!
     * called by the inputHandler function on every movement of the pointers (touches)
     * it walks through all the recognizers and tries to detect the gesture that is being made
     * @param {Object} inputData
     */
    recognize: function(inputData) {
        var session = this.session;
        if (session.stopped || !this.element || this._isolationActive()) {
            return;
        }

        // Remember the live input so a suspend() call made from a listener
        // can build its one-shot cancel notice from the current event.
        session.currentInput = inputData;

        this._chainDepth++;
        this._chainAborted = false;
        try {
            // run the touch-action polyfill
            this.touchAction.preventDefaults(inputData);

            var recognizer;
            var recognizers = this.recognizers;

            // this holds the recognizer that is being recognized.
            // so the recognizer's state needs to be BEGAN, CHANGED, ENDED or RECOGNIZED
            // if no recognizer is detecting a thing, it is set to `null`
            var curRecognizer = session.curRecognizer;

            // reset when the last recognizer is recognized
            // or when we're in a new session
            if (!curRecognizer || (curRecognizer && curRecognizer.state & STATE_RECOGNIZED)) {
                curRecognizer = session.curRecognizer = null;
            }

            var i = 0;
            while (i < recognizers.length) {
                if (this._chainAborted) {
                    break;
                }

                recognizer = recognizers[i];

                // find out if we are allowed try to recognize the input for this one.
                // 1.   allow if the session is NOT forced stopped (see the .stop() method)
                // 2.   allow if we still haven't recognized a gesture in this session, or the this recognizer is the one
                //      that is being recognized.
                // 3.   allow if the recognizer is allowed to run simultaneous with the current recognized recognizer.
                //      this can be setup with the `recognizeWith()` method on the recognizer.
                if (session.stopped !== FORCED_STOP && ( // 1
                        !curRecognizer || recognizer == curRecognizer || // 2
                        recognizer.canRecognizeWith(curRecognizer))) { // 3
                    recognizer.recognize(inputData);
                } else {
                    recognizer.reset();
                }

                // if the recognizer has been recognizing the input as a valid gesture, we want to store this one as the
                // current active recognizer. but only if we don't already have an active recognizer
                if (!curRecognizer && recognizer.state & (STATE_BEGAN | STATE_CHANGED | STATE_ENDED)) {
                    curRecognizer = session.curRecognizer = recognizer;
                }
                i++;
            }
        } finally {
            this._chainDepth--;
            this._chainAborted = false;
        }
    },

    /**
     * get a recognizer by its event name.
     * @param {Recognizer|String} recognizer
     * @returns {Recognizer|Null}
     */
    get: function(recognizer) {
        if (recognizer instanceof Recognizer) {
            return recognizer;
        }

        var recognizers = this.recognizers;
        for (var i = 0; i < recognizers.length; i++) {
            if (recognizers[i].options.event == recognizer) {
                return recognizers[i];
            }
        }
        return null;
    },

    /**
     * add a recognizer to the manager
     * existing recognizers with the same event name will be removed
     * @param {Recognizer} recognizer
     * @returns {Recognizer|Manager}
     */
    add: function(recognizer) {
        if (invokeArrayArg(recognizer, 'add', this)) {
            return this;
        }

        // remove existing
        var existing = this.get(recognizer.options.event);
        if (existing) {
            this.remove(existing);
        }

        this.recognizers.push(recognizer);
        recognizer.manager = this;

        this.touchAction.update();
        return recognizer;
    },

    /**
     * remove a recognizer by name or instance
     * @param {Recognizer|String} recognizer
     * @returns {Manager}
     */
    remove: function(recognizer) {
        if (invokeArrayArg(recognizer, 'remove', this)) {
            return this;
        }

        recognizer = this.get(recognizer);

        // let's make sure this recognizer exists
        if (recognizer) {
            var recognizers = this.recognizers;
            var index = inArray(recognizers, recognizer);

            if (index !== -1) {
                recognizers.splice(index, 1);
                recognizer.reset();
                recognizer.manager = null;
                this.touchAction.update();
            }
        }

        return this;
    },

    /**
     * bind event
     * @param {String} events
     * @param {Function} handler
     * @returns {EventEmitter} this
     */
    on: function(events, handler) {
        if (events === undefined) {
            return;
        }
        if (handler === undefined) {
            return;
        }

        var handlers = this.handlers;
        each(splitStr(events), function(event) {
            handlers[event] = handlers[event] || [];
            handlers[event].push(handler);
        });
        return this;
    },

    /**
     * unbind event, leave emit blank to remove all handlers
     * @param {String} events
     * @param {Function} [handler]
     * @returns {EventEmitter} this
     */
    off: function(events, handler) {
        if (events === undefined) {
            return;
        }

        var handlers = this.handlers;
        each(splitStr(events), function(event) {
            if (!handler) {
                delete handlers[event];
            } else if (handlers[event]) {
                var index = inArray(handlers[event], handler);
                if (index > -1) {
                    handlers[event].splice(index, 1);
                }
            }
        });
        return this;
    },

    /**
     * emit event to the listeners
     * @param {String} event
     * @param {Object} data
     */
    emit: function(event, data) {
        // suspend() may be called from inside a gesture listener of the chain
        // currently on the stack. Once it arms the abort marker, the rest of
        // that chain (the bare 'pan'/'pinch' event, direction/scale extras and
        // any later recognizer output for the same input) must stay silent.
        // The cancellation notices emitted by suspend() itself are dispatched
        // before the marker is armed.
        if (this._chainAborted) {
            return;
        }

        // we also want to trigger dom events
        if (this.options.domEvents) {
            data.type = event;
            data.preventDefault = function() {
                data.srcEvent.preventDefault();
            };
            triggerDomEvent(event, data);
        }

        // no handlers, so skip it all
        var handlers = this.handlers[event] && this.handlers[event].slice();
        if (!handlers || !handlers.length) {
            return;
        }

        data.type = event;
        data.preventDefault = function() {
            data.srcEvent.preventDefault();
        };

        var i = 0;
        while (i < handlers.length) {
            handlers[i](data);
            i++;
        }
    },

    /**
     * destroy the manager and unbinds all events
     * it doesn't unbind dom events, that is the user own responsibility
     */
    destroy: function() {
        this.element && toggleCssProps(this, false);

        this.stop(true);
        each(this.recognizers, function(recognizer) {
            recognizer.reset();
        });
        this.handlers = {};
        this.session = {};

        // Clear suspension/isolation bookkeeping as well; input.destroy()
        // removes the DOM listeners and empties the input store/target ids,
        // while recognizer.reset() above clears any remaining timers.
        this._suspended = false;
        this._quarantine = null;
        this._chainDepth = 0;
        this._chainAborted = false;

        this.input && this.input.destroy();
        this.input = null;
        this.element = null;
        this.options.inputTarget = null;
    }
};

/**
 * add/remove the css properties as defined in manager.options.cssProps
 * @param {Manager} manager
 * @param {Boolean} add
 */
function toggleCssProps(manager, add) {
    var element = manager.element;
    if (!element.style) {
        return;
    }
    var prop;
    each(manager.options.cssProps, function(value, name) {
        prop = prefixed(element.style, name);
        if (prop) {
            if (add) {
                manager.oldCssProps[prop] = element.style[prop];
                element.style[prop] = value;
            } else {
                element.style[prop] = manager.oldCssProps[prop] || '';
            }
        }
    });
    if (!add) {
        manager.oldCssProps = {};
    }
}

/**
 * trigger dom event
 * @param {String} event
 * @param {Object} data
 */
function triggerDomEvent(event, data) {
    var gestureEvent = document.createEvent('Event');
    gestureEvent.initEvent(event, true, true);
    gestureEvent.gesture = data;
    data.target.dispatchEvent(gestureEvent);
}

/**
 * Stable identity of a normalized contact for the suspension isolation
 * group. Pointer events use pointerId, touch events use identifier; pointer
 * less mouse events all share the single 'mouse' group member.
 * @param {Object} pointer
 * @returns {*} id or undefined when the contact cannot be identified
 */
function contactIdOf(pointer) {
    if (!pointer) {
        return undefined;
    }
    if (pointer.pointerId !== undefined && pointer.pointerId !== null) {
        return pointer.pointerId;
    }
    if (pointer.identifier !== undefined && pointer.identifier !== null) {
        return pointer.identifier;
    }
    return 'mouse';
}
