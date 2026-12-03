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

    // Explicit recognition-graph mode. `recognitionGraph` is null until
    // configureRecognitionGraph() succeeds; while it is null the legacy
    // recognizeWith()/requireFailure() behavior is untouched.
    this.recognitionGraph = null;

    // Every touch group gets a new generation number. Delayed recognizer
    // callbacks (tap/press timers) capture the generation they were scheduled
    // in, so a late callback cannot apply to a newer group or graph.
    this.sessionGeneration = 0;

    this._destroyed = false;
    this._updatingPending = false;
    this._inRecognizeCycle = false;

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
            this._discardPendingEmissions();
        }
        return this;
    },

    /**
     * Configure the explicit recognition graph used by this manager.
     *
     * `simultaneous` is a list of unordered pairs `[A, B]`: both recognizers
     * may recognize during the same touch group.
     * `requiresFailure` is a list of directed pairs `[A, B]`: A may only emit
     * after B has explicitly failed.
     *
     * In this mode the implicit bidirectional relations built by
     * recognizeWith()/requireFailure() are not layered underneath the graph.
     * While the mode is not enabled those APIs keep their existing behavior.
     *
     * A successful call returns `null`. Invalid input returns an Error whose
     * `message` and `nodes` name the concrete recognizers involved:
     *  - a pair references a recognizer that is not registered in this manager,
     *  - the directed requirement graph contains a cycle,
     *  - a pair is declared both simultaneous and requiresFailure.
     * In every invalid case the currently active configuration is left intact.
     *
     * @param {Object} config
     * @param {Array} [config.simultaneous]
     * @param {Array} [config.requiresFailure]
     * @returns {Error|null}
     */
    configureRecognitionGraph: function(config) {
        if (this._destroyed) {
            return recognitionGraphError('cannot configure a destroyed manager', ['manager'],
                'ERR_GRAPH_DESTROYED');
        }

        config = config || {};
        var simultaneous = config.simultaneous === undefined ? [] : config.simultaneous;
        var requiresFailure = config.requiresFailure === undefined ? [] : config.requiresFailure;

        if (!Array.isArray(simultaneous) || !Array.isArray(requiresFailure)) {
            return recognitionGraphError(
                'simultaneous and requiresFailure must be arrays', [], 'ERR_GRAPH_CONFIG');
        }

        // Build and validate everything before assigning, so a malformed
        // configuration has no side effect whatsoever on the live graph.
        var graph = buildRecognitionGraph(this, simultaneous, requiresFailure);
        if (graph instanceof Error) {
            return graph;
        }

        this.recognitionGraph = graph;

        // A touch group already in progress keeps the snapshot it started
        // with; the new graph governs the next group. Pending emissions from
        // the current group stay attached to that group and its snapshot.
        return null;
    },

    /**
     * true while this manager is configured for the explicit graph mode
     * @returns {Boolean}
     */
    usesRecognitionGraph: function() {
        return !!(this._activeGraph());
    },

    /**
     * graph snapshot that governs the current touch group. A group pinned its
     * snapshot when it began, so a configure call in the middle of a gesture
     * affects only the next group (including when the group began in legacy
     * mode, before the mode was enabled).
     * @returns {Object|null}
     */
    _activeGraph: function() {
        if (this._destroyed) {
            return null;
        }
        if (this.session && this.session.inTouchGroup) {
            return this.session.graphSnapshot || null;
        }
        return this.recognitionGraph || null;
    },

    /**
     * Mark a recognizer as having explicitly failed during the current touch
     * group. Only this evidence satisfies a requiresFailure dependency;
     * removal from the manager never does.
     * @param {Recognizer} recognizer
     */
    recognitionFailed: function(recognizer) {
        if (this._destroyed || !this.session) {
            return;
        }
        var session = this.session;
        session.rejected = session.rejected || [];
        if (inArray(session.rejected, recognizer) === -1) {
            session.rejected.push(recognizer);
        }
        // explicit failure may settle held emissions immediately (a delayed
        // failure timer can arrive between recognize cycles)
        this._updatePendingEmissions();
    },

    /**
     * Called when a recognizer's process() ran but it changed state outside
     * the normal emission path. Kept for subclasses that update state in
     * timers; records explicit failure and settles held emissions.
     * @param {Recognizer} recognizer
     */
    _onRecognizerState: function(recognizer) {
        if (this._destroyed || !this._activeGraph()) {
            return;
        }
        if (recognizer.state & STATE_FAILED) {
            this.recognitionFailed(recognizer);
        } else {
            this._updatePendingEmissions();
        }
    },

    /**
     * Emit path used while the explicit graph mode is active. A recognizer
     * that satisfies its own conditions but still has an unresolved directed
     * requirement has its emission held pending; it is released only when
     * every requirement has explicitly failed, and cancelled if a requirement
     * succeeds or is removed.
     * @param {Recognizer} recognizer
     * @param {Object} input
     */
    tryEmitWithGraph: function(recognizer, input) {
        if (this._destroyed) {
            return;
        }

        var session = this.session;
        var graph = this._activeGraph();
        if (!graph) {
            return;
        }

        // a cancelled pending emission stays cancelled for this touch group;
        // a later recognize cycle must not resurrect it
        if (session.pendingCancelled && session.pendingCancelled[recognizer.id]) {
            return;
        }

        var dependencies = graph.depends[recognizer.id] || [];
        var unresolved = [];
        var i = 0;
        while (i < dependencies.length) {
            if (!this._hasExplicitFailure(dependencies[i])) {
                unresolved.push(dependencies[i]);
            }
            i++;
        }

        var pending = session.pending = session.pending || [];
        var index = indexOfPending(pending, recognizer);

        if (!unresolved.length) {
            if (index !== -1) {
                pending.splice(index, 1);
            }
            this._emitRecognizer(recognizer, input);
            return;
        }

        var entry = {
            recognizer: recognizer,
            input: input,
            // state captured when the recognizer satisfied its own conditions
            state: recognizer.state,
            unresolved: unresolved,
            generation: this.sessionGeneration
        };

        if (index !== -1) {
            pending[index] = entry;
        } else {
            pending.push(entry);
        }

        // A held recognizer must keep running while it waits, but must not
        // take the session's "current recognizer" slot (which would stop the
        // awaited dependency from running in later cycles). Its own state is
        // kept so later cycles of the same dominate gesture continue it.
        if (!this._inRecognizeCycle) {
            // timer-driven emission: nothing else to settle right now
            return;
        }
    },

    /**
     * whether a recognizer explicitly failed during the current touch group
     * @param {Recognizer} recognizer
     * @returns {Boolean}
     */
    _hasExplicitFailure: function(recognizer) {
        var session = this.session;
        return !!(session && session.rejected && inArray(session.rejected, recognizer) !== -1);
    },

    /**
     * pending emissions of the current touch group (testing/diagnostics)
     * @returns {Array}
     */
    getPendingEmissions: function() {
        return (this.session && this.session.pending) || [];
    },

    /**
     * Outcome of a recognizer for the pending-emission bookkeeping of the
     * current touch group.
     * @param {Recognizer} recognizer
     * @returns {String} 'removed' | 'failed' | 'succeeded' | 'pending' | 'possible'
     */
    _recognizerOutcome: function(recognizer, pendingList, releaseList) {
        if (!recognizer.manager || recognizer.manager !== this ||
                inArray(this.recognizers, recognizer) === -1) {
            return 'removed';
        }
        var session = this.session;
        if (session.rejected && inArray(session.rejected, recognizer) !== -1) {
            return 'failed';
        }
        if (session.emitted && session.emitted[recognizer.id]) {
            return 'succeeded';
        }
        if (session.pendingCancelled && session.pendingCancelled[recognizer.id]) {
            return 'succeeded';
        }
        if (releaseList && indexOfPending(releaseList, recognizer) !== -1) {
            // being released in this pass, which emits it
            return 'succeeded';
        }
        if (pendingList && indexOfPending(pendingList, recognizer) !== -1) {
            return 'pending';
        }
        // a recognizer that is actively recognizing may still fail later in
        // this group, so it remains possible until its outcome is decided
        // (an emitted/cancelled recognizer is settled above).
        return 'possible';
    },

    /**
     * Release or cancel pending emissions after a recognizer changed state.
     *
     *  - every requirement explicitly failed  -> release the held emission
     *  - a requirement succeeded / was cancelled / was removed -> cancel it
     *  - a requirement is still pending or still possible -> keep waiting
     *
     * Removal is never treated as failure. Cancellation propagates to the
     * emissions waiting on the cancelled recognizer, so the process iterates
     * until stable.
     */
    _updatePendingEmissions: function() {
        if (this._updatingPending || this._destroyed) {
            return;
        }

        var session = this.session;
        if (!session.pending || !session.pending.length) {
            return;
        }

        this._updatingPending = true;

        var self = this;
        var pendingList = session.pending;
        var releaseList = [];
        var changed = true;

        // fixpoint: releasing/cancelling one held emission can free or
        // invalidate the emissions that were waiting on it.
        while (changed) {
            changed = false;
            var retained = [];

            each(pendingList, function(entry) {
                var cancel = false;
                var satisfied = true;

                // the held gesture subsequently failed on its own
                if (session.rejected && inArray(session.rejected, entry.recognizer) !== -1) {
                    cancel = true;
                }

                var j = 0;
                while (!cancel && j < entry.unresolved.length) {
                    var outcome = self._recognizerOutcome(entry.unresolved[j], pendingList, releaseList);
                    if (outcome === 'failed') {
                        // requirement met
                    } else if (outcome === 'pending' || outcome === 'possible') {
                        satisfied = false;
                    } else {
                        // succeeded, cancelled or removed: never valid
                        cancel = true;
                    }
                    j++;
                }

                if (cancel) {
                    if (inArray(session.cancelled, entry.recognizer) === -1) {
                        session.cancelled.push(entry.recognizer);
                    }
                    // the held emission is cancelled for this touch group
                    entry.recognizer.state = STATE_FAILED;
                    // and stays cancelled, so a later cycle cannot resurrect it
                    session.pendingCancelled = session.pendingCancelled || {};
                    session.pendingCancelled[entry.recognizer.id] = true;
                    changed = true;
                } else if (satisfied) {
                    releaseList.push(entry);
                    changed = true;
                } else {
                    retained.push(entry);
                }
            });

            pendingList = retained;
        }

        // entries released in this pass are emitted below; everything else
        // remains held for the touch group
        session.pending = pendingList;

        each(releaseList, function(entry) {
            // an emission belongs to the touch group that created it
            if (entry.generation !== self.sessionGeneration) {
                return;
            }
            self._emitRecognizer(entry.recognizer, entry.input, entry.state);
        });

        this._updatingPending = false;
    },

    /**
     * emit a recognizer's events with its own emit implementation, honoring
     * the state captured when the emission was created
     * @param {Recognizer} recognizer
     * @param {Object} input
     * @param {Const} [state]
     */
    _emitRecognizer: function(recognizer, input, state) {
        var emitState = state === undefined ? recognizer.state : state;
        if (!(emitState & (STATE_BEGAN | STATE_CHANGED | STATE_ENDED | STATE_RECOGNIZED))) {
            return;
        }

        // a recognizer already recorded cancelled/failed for this group does
        // not emit, even when released
        var session = this.session;
        if ((session.pendingCancelled && session.pendingCancelled[recognizer.id]) ||
                (session.cancelled && inArray(session.cancelled, recognizer) !== -1)) {
            return;
        }

        session.emitted = session.emitted || {};
        session.emitted[recognizer.id] = true;

        var previousState = recognizer.state;
        recognizer.state = emitState;
        try {
            recognizer.emit(input);
        } finally {
            recognizer.state = previousState;
        }
    },

    /**
     * cancel pending emissions that belong to a recognizer being removed, or
     * that were waiting for it
     * @param {Recognizer} removed
     */
    _cleanupPendingForRemoval: function(removed) {
        var session = this.session;
        var pending = session.pending;
        if (!pending || !pending.length) {
            return;
        }

        var retained = [];
        var i = 0;
        while (i < pending.length) {
            var entry = pending[i];
            if (entry.recognizer === removed || inArray(entry.unresolved, removed) !== -1) {
                entry.recognizer.state = STATE_FAILED;
                session.pendingCancelled = session.pendingCancelled || {};
                session.pendingCancelled[entry.recognizer.id] = true;
            } else {
                retained.push(entry);
            }
            i++;
        }
        session.pending = retained;
    },

    /**
     * clear pending/rejection evidence (new group, disable, destroy)
     */
    _discardPendingEmissions: function() {
        var session = this.session;
        if (!session) {
            return;
        }
        session.pending = [];
        session.rejected = [];
        session.emitted = {};
        session.cancelled = [];
        session.pendingCancelled = {};
    },

    /**
     * begin a touch group; input handling calls this at the first pointer.
     * The group pins the graph snapshot it will use for its entire life.
     * @param {Object} inputData
     */
    beginTouchGroup: function(inputData) {
        var session = this.session;
        this.sessionGeneration++;
        session.inTouchGroup = true;
        session.input = inputData;
        session.graphSnapshot = this.recognitionGraph;
        this._discardPendingEmissions();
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
     * run the recognizers!
     * called by the inputHandler function on every movement of the pointers (touches)
     * it walks through all the recognizers and tries to detect the gesture that is being made
     * @param {Object} inputData
     */
    recognize: function(inputData) {
        var session = this.session;
        if (session.stopped || !this.element) {
            return;
        }

        var isFinal = inputData.isFinal !== undefined ?
            !!inputData.isFinal :
            !!(inputData.eventType & (INPUT_END | INPUT_CANCEL));

        // inputHandler opens the group at the first pointer. When recognize
        // is driven directly (synthetic input, without isFirst), a START also
        // opens a fresh group, and the first call after construction opens one.
        if (session.input !== inputData &&
                (!session.inTouchGroup || inputData.isFirst === true ||
                    (inputData.isFirst === undefined && !!(inputData.eventType & INPUT_START)))) {
            this.beginTouchGroup(inputData);
            session = this.session;
        }

        // run the touch-action polyfill
        this.touchAction.preventDefaults(inputData);

        var recognizer;
        var recognizers = this.recognizers;

        // the explicit graph is a snapshot: every recognizer cycle of this
        // touch group uses the graph that was active when it began.
        var graph = this._activeGraph();

        // this holds the recognizer that is being recognized.
        // so the recognizer's state needs to be BEGAN, CHANGED, ENDED or RECOGNIZED
        // if no recognizer is detecting a thing, it is set to `null`
        var curRecognizer = session.curRecognizer;

        // reset when the last recognizer is recognized
        // or when we're in a new session
        if (!curRecognizer || (curRecognizer && curRecognizer.state & STATE_RECOGNIZED)) {
            curRecognizer = session.curRecognizer = null;
        }

        // A recognizer held pending keeps its own state stable: no other
        // gesture may claim the session while it is waiting, otherwise its
        // awaited dependency would be stopped from running.
        var pending = session.pending || [];

        this._inRecognizeCycle = true;

        var i = 0;
        while (i < recognizers.length) {
            recognizer = recognizers[i];

            // find out if we are allowed try to recognize the input for this one.
            // 1.   allow if the session is NOT forced stopped (see the .stop() method)
            // 2.   allow if we still haven't recognized a gesture in this session, or the this recognizer is the one
            //      that is being recognized.
            // 3.   allow if the recognizer is allowed to run simultaneous with the current recognized recognizer.
            //      this can be setup with the `recognizeWith()` method on the recognizer or by the explicit graph.
            if (session.stopped !== FORCED_STOP && ( // 1
                    !curRecognizer || recognizer == curRecognizer || // 2
                    this._canRecognizeTogether(graph, recognizer, curRecognizer))) { // 3
                recognizer.recognize(inputData);

        // explicit failure evidence: on the final input of the group, or for
        // a failing dependency that is not itself the current recognizer, a
        // FAILED state is definitive for this group.
        if (graph && recognizer.state & STATE_FAILED &&
                (isFinal || recognizer !== curRecognizer)) {
            this.recognitionFailed(recognizer);
        }
            } else {
                recognizer.reset();
            }

            // if the recognizer has been recognizing the input as a valid
            // gesture, it may become the session's active recognizer. A
            // recognizer held pending does not claim the session: it uses the
            // same state mask but waits for its requirement to fail.
            if (!curRecognizer && recognizer.state & (STATE_BEGAN | STATE_CHANGED | STATE_ENDED) &&
                    indexOfPending(pending, recognizer) === -1) {
                curRecognizer = session.curRecognizer = recognizer;
            }
            i++;
        }

        if (isFinal) {
            session.lastWasFinal = true;
        }

        this._inRecognizeCycle = false;

        // requirement evidence from this cycle can release or cancel emissions
        // that were already held pending.
        if (graph) {
            this._updatePendingEmissions();
        }
    },

    /**
     * simultaneous check: in graph mode use only the configured relations,
     * otherwise keep the legacy bidirectional links.
     * A directed requirement also keeps both recognizers running so the
     * dependency can be resolved (the required one can fail while A waits).
     * @param {Object|null} graph
     * @param {Recognizer} recognizer
     * @param {Recognizer} curRecognizer
     * @returns {Boolean}
     */
    _canRecognizeTogether: function(graph, recognizer, curRecognizer) {
        if (graph) {
            // recognizers in the same relation component may run together;
            // this covers simultaneous pairs and requirement pairs alike.
            return graph.component[recognizer.id] !== undefined &&
                graph.component[recognizer.id] === graph.component[curRecognizer.id];
        }
        return recognizer.canRecognizeWith(curRecognizer);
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
                // Pending waits for this recognizer are cancelled and
                // cleaned; removal is not an explicit failure and must never
                // release a dependent emission.
                this._cleanupPendingForRemoval(recognizer);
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
        this._destroyed = true;

        this.element && toggleCssProps(this, false);

        this.stop(true);
        this._discardPendingEmissions();
        each(this.recognizers, function(recognizer) {
            recognizer.reset();
        });
        this.recognitionGraph = null;
        this.handlers = {};
        this.session = {};
        this.input && this.input.destroy();
        this.input = null;
        this.element = null;
        this.options.inputTarget = null;
    }
};

/**
 * create a recognition graph error that names the concrete offending nodes
 * @param {String} message
 * @param {Array} nodes
 * @param {String} code
 * @returns {Error}
 */
function recognitionGraphError(message, nodes, code) {
    var error = new Error(message);
    error.name = 'RecognitionGraphError';
    error.code = code;
    error.nodes = nodes;
    return error;
}

/**
 * printable name for a graph node
 * @param {Recognizer|String} recognizer
 * @returns {String}
 */
function graphNodeName(recognizer) {
    if (!recognizer) {
        return 'null';
    }
    if (typeof recognizer === 'string') {
        return recognizer;
    }
    return (recognizer.options && recognizer.options.event) || ('recognizer#' + recognizer.id);
}

/**
 * resolve a configured graph entry against the manager's recognizers.
 * Accepts a recognizer instance registered in the manager or its event name.
 * @param {Manager} manager
 * @param {Recognizer|String} item
 * @returns {Recognizer|null}
 */
function resolveGraphRecognizer(manager, item) {
    if (item instanceof Recognizer) {
        return inArray(manager.recognizers, item) !== -1 ? item : null;
    }
    if (typeof item === 'string') {
        return manager.get(item);
    }
    return null;
}

function addUndirected(target, a, b) {
    target[a.id] = target[a.id] || {};
    target[b.id] = target[b.id] || {};
    target[a.id][b.id] = b;
    target[b.id][a.id] = a;
}

function addDirected(target, a, b) {
    target[a.id] = target[a.id] || [];
    if (inArray(target[a.id], b) === -1) {
        target[a.id].push(b);
    }
}

function hasDependency(depends, a, b) {
    return !!(depends[a.id] && inArray(depends[a.id], b) !== -1);
}

/**
 * depth-first search for a cycle among the directed requirements
 * @param {Object} depends
 * @param {Array} recognizers
 * @returns {Array|null} nodes forming the cycle
 */
function findDependencyCycle(depends, recognizers) {
    var visiting = [];
    var visited = [];
    var found = null;

    function visit(node) {
        if (found) {
            return;
        }
        var at = inArray(visiting, node);
        if (at !== -1) {
            found = visiting.slice(at);
            return;
        }
        if (inArray(visited, node) !== -1) {
            return;
        }

        visiting.push(node);

        var deps = depends[node.id] || [];
        var i = 0;
        while (i < deps.length && !found) {
            visit(deps[i]);
            i++;
        }

        visiting.pop();
        visited.push(node);
    }

    var i = 0;
    while (i < recognizers.length && !found) {
        visit(recognizers[i]);
        i++;
    }

    return found;
}

/**
 * build the immutable graph snapshot for configureRecognitionGraph.
 * Validation is complete before any result is returned; an Error result
 * carries the concrete nodes that made the configuration invalid.
 * @param {Manager} manager
 * @param {Array} simultaneous
 * @param {Array} requiresFailure
 * @returns {Object|Error}
 */
function buildRecognitionGraph(manager, simultaneous, requiresFailure) {
    var graph = {
        simultaneous: {},
        // `related` keeps all pairs that must be allowed to run together:
        // simultaneous pairs and requirement pairs (A must observe B failing).
        related: {},
        depends: {}
    };

    var i, pair, a, b;

    i = 0;
    while (i < simultaneous.length) {
        pair = simultaneous[i];
        if (!Array.isArray(pair) || pair.length !== 2) {
            return recognitionGraphError('simultaneous pair must be [A, B]', [], 'ERR_GRAPH_PAIR');
        }
        a = resolveGraphRecognizer(manager, pair[0]);
        b = resolveGraphRecognizer(manager, pair[1]);
        if (!a || !b) {
            return recognitionGraphError(
                'simultaneous pair references an unregistered recognizer: [' +
                    graphNodeName(pair[0]) + ', ' + graphNodeName(pair[1]) + ']',
                [graphNodeName(pair[0]), graphNodeName(pair[1])],
                'ERR_GRAPH_UNKNOWN'
            );
        }
        addUndirected(graph.simultaneous, a, b);
        addUndirected(graph.related, a, b);
        i++;
    }

    i = 0;
    while (i < requiresFailure.length) {
        pair = requiresFailure[i];
        if (!Array.isArray(pair) || pair.length !== 2) {
            return recognitionGraphError('requiresFailure pair must be [A, B]', [], 'ERR_GRAPH_PAIR');
        }
        a = resolveGraphRecognizer(manager, pair[0]);
        b = resolveGraphRecognizer(manager, pair[1]);
        if (!a || !b) {
            return recognitionGraphError(
                'requiresFailure pair references an unregistered recognizer: [' +
                    graphNodeName(pair[0]) + ', ' + graphNodeName(pair[1]) + ']',
                [graphNodeName(pair[0]), graphNodeName(pair[1])],
                'ERR_GRAPH_UNKNOWN'
            );
        }
        if (a === b) {
            return recognitionGraphError(
                'requiresFailure cycle: ' + graphNodeName(a) + ' -> ' + graphNodeName(b),
                [graphNodeName(a), graphNodeName(b)],
                'ERR_GRAPH_CYCLE'
            );
        }
        addDirected(graph.depends, a, b);
        // both recognizers need to run during the same group so B can fail
        // while A is waiting.
        addUndirected(graph.related, a, b);
        i++;
    }

    // a pair cannot be declared both simultaneous and dependent (in either
    // direction) — the two rules contradict each other.
    i = 0;
    while (i < simultaneous.length) {
        pair = simultaneous[i];
        a = resolveGraphRecognizer(manager, pair[0]);
        b = resolveGraphRecognizer(manager, pair[1]);
        if (hasDependency(graph.depends, a, b) || hasDependency(graph.depends, b, a)) {
            return recognitionGraphError(
                'pair [' + graphNodeName(a) + ', ' + graphNodeName(b) +
                    '] is declared both simultaneous and requiresFailure',
                [graphNodeName(a), graphNodeName(b)],
                'ERR_GRAPH_CONFLICT'
            );
        }
        i++;
    }

    var cycle = findDependencyCycle(graph.depends, manager.recognizers);
    if (cycle) {
        var names = [];
        var j = 0;
        while (j < cycle.length) {
            names.push(graphNodeName(cycle[j]));
            j++;
        }
        names.push(graphNodeName(cycle[0]));
        return recognitionGraphError(
            'requiresFailure cycle: ' + names.join(' -> '),
            names,
            'ERR_GRAPH_CYCLE'
        );
    }

    // Treat the simultaneous and requirement relations as one undirected
    // component graph: any two recognizers that share a component must be
    // allowed to recognize in the same group. This is what lets a required
    // recognizer fail while its dependent is held, and makes the whole pair
    // set behave as one recognition group.
    var ids = [];
    var k;
    for (k in graph.related) {
        if (graph.related.hasOwnProperty(k)) {
            ids.push(k);
        }
    }

    var components = {};
    var componentCount = 0;
    for (var ci = 0; ci < ids.length; ci++) {
        if (components[ids[ci]] === undefined) {
            // breadth-first walk of the undirected relation graph
            var queue = [ids[ci]];
            components[ids[ci]] = componentCount;
            while (queue.length) {
                var current = queue.shift();
                var neighbours = graph.related[current];
                for (k in neighbours) {
                    if (neighbours.hasOwnProperty(k) && components[k] === undefined) {
                        components[k] = componentCount;
                        queue.push(k);
                    }
                }
            }
            componentCount++;
        }
    }
    graph.component = components;

    return graph;
}

/**
 * index of a pending entry for the given recognizer
 * @param {Array} pending
 * @param {Recognizer} recognizer
 * @returns {Number}
 */
function indexOfPending(pending, recognizer) {
    var i = 0;
    while (i < pending.length) {
        if (pending[i].recognizer === recognizer) {
            return i;
        }
        i++;
    }
    return -1;
}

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
