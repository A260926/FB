var WHEEL_PINCH_END_DELAY = 120;
var WHEEL_PINCH_SCALE_RATE = 300;
var WHEEL_PINCH_LINE_HEIGHT = 16;

var WHEEL_DELTA_MODE_LINE = 1;
var WHEEL_DELTA_MODE_PAGE = 2;

/**
 * Wheel pinch input
 * Translates Ctrl+wheel samples (trackpad pinch) into pinch events on the manager.
 * The samples never enter the recognizer pipeline and no fake pointers are
 * created: the session emits `pinchstart`, `pinch`, `pinchin`/`pinchout`,
 * `pinchend` and `pinchcancel` directly on the manager with
 * `pointerType: 'wheel'`, so pan, tap, press and rotate are never triggered
 * by the wheel. It is controlled solely by the `wheelPinch` manager option
 * and ignores the touch Pinch recognizer's enable and threshold settings.
 * @constructor
 * @param {Manager} manager
 */
function WheelPinch(manager) {
    this.manager = manager;
    this.target = null;
    this.session = null;
    this.endTimer = null;
    this.touchActive = false;

    this.domHandler = bindFn(this.onWheel, this);

    this.sync();
}

WheelPinch.prototype = {
    constructor: WheelPinch,

    /**
     * attach or detach the wheel listener so it matches the current options
     */
    sync: function() {
        var manager = this.manager;
        var target = manager.options.inputTarget;
        var active = !!(manager.element && target && manager.options.wheelPinch &&
            boolOrFn(manager.options.enable, [manager]));

        if (active && this.target !== target) {
            this.detach();
            this.attach(target);
        } else if (!active) {
            this.detach();
        }
    },

    /**
     * bind the wheel listener
     * @param {EventTarget} target
     */
    attach: function(target) {
        this.target = target;
        addEventListeners(target, 'wheel', this.domHandler);
    },

    /**
     * unbind the listener and cancel a running session once
     */
    detach: function() {
        if (!this.target) {
            return;
        }
        removeEventListeners(this.target, 'wheel', this.domHandler);
        this.target = null;
        this.clearEndTimer();
        this.cancel();
    },

    /**
     * cleanup without emitting anything, used when the manager is destroyed
     */
    destroy: function() {
        if (this.target) {
            removeEventListeners(this.target, 'wheel', this.domHandler);
            this.target = null;
        }
        this.clearEndTimer();
        this.session = null;
        this.touchActive = false;
        this.manager = null;
    },

    /**
     * handle wheel events, only Ctrl+wheel samples are consumed as pinch
     * @param {Object} ev
     */
    onWheel: function(ev) {
        var manager = this.manager;
        if (!manager || !manager.element || !boolOrFn(manager.options.enable, [manager])) {
            return;
        }

        // while real pointers are down the wheel keeps its default behavior
        if (this.touchActive) {
            return;
        }

        // only cancelable Ctrl+wheel samples with a delta are consumed,
        // anything else is left for the page to scroll
        if (!ev.ctrlKey || !ev.cancelable || !ev.deltaY) {
            return;
        }
        ev.preventDefault();

        var factor = 1;
        if (ev.deltaMode === WHEEL_DELTA_MODE_LINE) {
            factor = WHEEL_PINCH_LINE_HEIGHT;
        } else if (ev.deltaMode === WHEEL_DELTA_MODE_PAGE) {
            factor = this.target.clientHeight;
        }
        this.processSample(ev, ev.deltaY * factor);
    },

    /**
     * track real contacts so they preempt and suspend the wheel session,
     * called by the inputHandler on every real input, even while detached
     * @param {Object} input
     */
    onInput: function(input) {
        if (input.isFirst) {
            this.touchActive = true;
            this.cancel();
        }
        if (input.isFinal) {
            this.touchActive = false;
        }
    },

    /**
     * apply one wheel sample to the session and emit the pinch events
     * @param {Object} ev
     * @param {Number} pixelDelta deltaY normalized to pixels
     */
    processSample: function(ev, pixelDelta) {
        var session = this.session;
        var isFirst = !session;
        if (isFirst) {
            session = this.session = {
                scale: 1,
                center: null,
                srcEvent: null
            };
        }

        session.scale *= Math.exp(-pixelDelta / WHEEL_PINCH_SCALE_RATE);
        session.center = {x: ev.clientX, y: ev.clientY};
        session.srcEvent = ev;

        // after every emit the session may have been cancelled or destroyed
        // by a handler, in which case the rest of the sample is dropped
        if (isFirst) {
            this.emitSession(session, 'pinchstart');
            if (this.session !== session) {
                return;
            }
        }
        this.emitSession(session, 'pinch');
        if (this.session !== session) {
            return;
        }
        if (pixelDelta < 0) {
            this.emitSession(session, 'pinchout');
        } else if (pixelDelta > 0) {
            this.emitSession(session, 'pinchin');
        }
        if (this.session !== session) {
            return;
        }
        this.scheduleEnd(session);
    },

    /**
     * emit a pinch event for the given session
     * @param {Object} session
     * @param {String} eventType
     */
    emitSession: function(session, eventType) {
        this.manager.emit(eventType, {
            pointerType: 'wheel',
            scale: session.scale,
            center: {x: session.center.x, y: session.center.y},
            srcEvent: session.srcEvent,
            target: (session.srcEvent && session.srcEvent.target) || this.manager.element
        });
    },

    /**
     * end the session after WHEEL_PINCH_END_DELAY ms of silence
     * @param {Object} session
     */
    scheduleEnd: function(session) {
        var self = this;
        this.clearEndTimer();
        this.endTimer = setTimeout(function() {
            self.endTimer = null;
            // a late timer must not end a newer session
            if (self.session !== session) {
                return;
            }
            self.session = null;
            self.emitSession(session, 'pinchend');
        }, WHEEL_PINCH_END_DELAY);
    },

    /**
     * stop the silence timer
     */
    clearEndTimer: function() {
        if (this.endTimer) {
            clearTimeout(this.endTimer);
            this.endTimer = null;
        }
    },

    /**
     * cancel the running session once, notifying with the last scale and center
     */
    cancel: function() {
        var session = this.session;
        if (!session) {
            return;
        }
        this.session = null;
        this.clearEndTimer();
        this.emitSession(session, 'pinchcancel');
    }
};
