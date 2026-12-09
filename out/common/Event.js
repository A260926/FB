"use strict";
/**
 * Copyright (c) 2024-2026 The xterm.js authors. All rights reserved.
 * @license MIT
 *
 * Minimal event utilities for xterm.js core.
 * Simplified from VS Code's event.ts - no leak detection/profiling.
 */
Object.defineProperty(exports, "__esModule", { value: true });
exports.EventUtils = exports.Emitter = void 0;
const Lifecycle_1 = require("./Lifecycle");
class Emitter {
    constructor() {
        this._listeners = [];
        this._disposed = false;
    }
    get event() {
        if (this._event) {
            return this._event;
        }
        this._event = (listener, thisArgs, disposables) => {
            if (this._disposed) {
                return (0, Lifecycle_1.toDisposable)(() => { });
            }
            const entry = { fn: listener, thisArgs };
            this._listeners = this._listeners.slice();
            this._listeners.push(entry);
            const result = (0, Lifecycle_1.toDisposable)(() => {
                const idx = this._listeners.indexOf(entry);
                if (idx !== -1) {
                    this._listeners = this._listeners.slice();
                    this._listeners.splice(idx, 1);
                }
            });
            if (disposables) {
                if (Array.isArray(disposables)) {
                    disposables.push(result);
                }
                else {
                    disposables.add(result);
                }
            }
            return result;
        };
        return this._event;
    }
    fire(event) {
        if (this._disposed || !this._listeners.length) {
            return;
        }
        if (this._listeners.length === 1) {
            this._listeners[0].fn.call(this._listeners[0].thisArgs, event);
            return;
        }
        const listeners = this._listeners;
        for (let i = 0, len = listeners.length; i < len; ++i) {
            listeners[i].fn.call(listeners[i].thisArgs, event);
        }
    }
    dispose() {
        if (this._disposed) {
            return;
        }
        this._disposed = true;
        this._listeners.length = 0;
    }
}
exports.Emitter = Emitter;
var EventUtils;
(function (EventUtils) {
    function forward(from, to) {
        return from(e => to.fire(e));
    }
    EventUtils.forward = forward;
    function map(event, map) {
        return (listener, thisArgs, disposables) => {
            return event(i => listener.call(thisArgs, map(i)), undefined, disposables);
        };
    }
    EventUtils.map = map;
    function any(...events) {
        return (listener, thisArgs, disposables) => {
            const store = new Lifecycle_1.DisposableStore();
            for (const event of events) {
                store.add(event(e => listener.call(thisArgs, e)));
            }
            if (disposables) {
                if (Array.isArray(disposables)) {
                    disposables.push(store);
                }
                else {
                    disposables.add(store);
                }
            }
            return store;
        };
    }
    EventUtils.any = any;
    function runAndSubscribe(event, handler, initial) {
        handler(initial);
        return event(e => handler(e));
    }
    EventUtils.runAndSubscribe = runAndSubscribe;
})(EventUtils || (exports.EventUtils = EventUtils = {}));
