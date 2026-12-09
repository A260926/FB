"use strict";
/**
 * Copyright (c) 2024-2026 The xterm.js authors. All rights reserved.
 * @license MIT
 *
 * Minimal lifecycle utilities for xterm.js core.
 * Simplified from VS Code's lifecycle.ts - no tracking/leak detection.
 */
Object.defineProperty(exports, "__esModule", { value: true });
exports.MutableDisposable = exports.Disposable = exports.DisposableStore = void 0;
exports.toDisposable = toDisposable;
exports.dispose = dispose;
exports.combinedDisposable = combinedDisposable;
function toDisposable(fn) {
    return { dispose: fn };
}
function dispose(arg) {
    if (!arg) {
        return arg;
    }
    if (Array.isArray(arg)) {
        for (const d of arg) {
            d.dispose();
        }
        return [];
    }
    arg.dispose();
    return arg;
}
function combinedDisposable(...disposables) {
    return toDisposable(() => dispose(disposables));
}
class DisposableStore {
    constructor() {
        this._disposables = new Set();
        this._isDisposed = false;
    }
    get isDisposed() {
        return this._isDisposed;
    }
    add(o) {
        if (this._isDisposed) {
            o.dispose();
        }
        else {
            this._disposables.add(o);
        }
        return o;
    }
    dispose() {
        if (this._isDisposed) {
            return;
        }
        this._isDisposed = true;
        for (const d of this._disposables) {
            d.dispose();
        }
        this._disposables.clear();
    }
    clear() {
        for (const d of this._disposables) {
            d.dispose();
        }
        this._disposables.clear();
    }
}
exports.DisposableStore = DisposableStore;
class Disposable {
    constructor() {
        this._store = new DisposableStore();
    }
    dispose() {
        this._store.dispose();
    }
    _register(o) {
        return this._store.add(o);
    }
}
exports.Disposable = Disposable;
Disposable.None = Object.freeze({ dispose() { } });
class MutableDisposable {
    constructor() {
        this._isDisposed = false;
    }
    get value() {
        return this._isDisposed ? undefined : this._value;
    }
    set value(value) {
        if (this._isDisposed || value === this._value) {
            return;
        }
        this._value?.dispose();
        this._value = value;
    }
    clear() {
        this.value = undefined;
    }
    dispose() {
        this._isDisposed = true;
        this._value?.dispose();
        this._value = undefined;
    }
}
exports.MutableDisposable = MutableDisposable;
