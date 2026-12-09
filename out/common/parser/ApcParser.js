"use strict";
/**
 * Copyright (c) 2025 The xterm.js authors. All rights reserved.
 * @license MIT
 */
Object.defineProperty(exports, "__esModule", { value: true });
exports.ApcHandler = exports.ApcParser = void 0;
const TextDecoder_1 = require("../input/TextDecoder");
const StringBuilder_1 = require("../StringBuilder");
const EMPTY_HANDLERS = [];
/**
 * APC Parser for handling Application Program Command sequences.
 * APC sequences use the format: ESC _ <identifier><data> ESC \
 *
 * Unlike OSC which uses numeric identifiers (e.g., OSC 1337),
 * APC uses the first character as the identifier (e.g., 'G' for Kitty graphics).
 * The identifier is the character code of the first byte after ESC _.
 */
class ApcParser {
    constructor() {
        this._handlers = Object.create(null);
        this._active = EMPTY_HANDLERS;
        this._ident = 0;
        this._handlerFb = () => { };
        this._stack = {
            paused: false,
            loopPosition: 0,
            fallThrough: false
        };
    }
    /**
     * Register an APC handler for a specific identifier.
     * @param ident The character code of the first byte (e.g., 0x47 for 'G')
     * @param handler The handler to register
     */
    registerHandler(ident, handler) {
        this._handlers[ident] ??= [];
        const handlerList = this._handlers[ident];
        handlerList.push(handler);
        return {
            dispose: () => {
                const handlerIndex = handlerList.indexOf(handler);
                if (handlerIndex !== -1) {
                    handlerList.splice(handlerIndex, 1);
                }
            }
        };
    }
    clearHandler(ident) {
        if (this._handlers[ident])
            delete this._handlers[ident];
    }
    setHandlerFallback(handler) {
        this._handlerFb = handler;
    }
    dispose() {
        this._handlers = Object.create(null);
        this._handlerFb = () => { };
        this._active = EMPTY_HANDLERS;
    }
    reset() {
        // force cleanup handlers
        if (this._active.length) {
            for (let j = this._stack.paused ? this._stack.loopPosition - 1 : this._active.length - 1; j >= 0; --j) {
                this._active[j].end(false);
            }
        }
        this._stack.paused = false;
        this._active = EMPTY_HANDLERS;
        this._ident = 0;
    }
    start(ident) {
        // always reset leftover handlers
        this.reset();
        this._ident = ident;
        this._active = this._handlers[ident] || EMPTY_HANDLERS;
        if (!this._active.length) {
            this._handlerFb(this._ident, 'START');
        }
        else {
            for (let j = this._active.length - 1; j >= 0; j--) {
                this._active[j].start();
            }
        }
    }
    put(data, start, end) {
        if (!this._active.length) {
            this._handlerFb(this._ident, 'PUT', (0, TextDecoder_1.utf32ToString)(data, start, end));
        }
        else {
            for (let j = this._active.length - 1; j >= 0; j--) {
                this._active[j].put(data, start, end);
            }
        }
    }
    /**
     * Indicates end of an APC command.
     * Whether the APC got aborted or finished normally
     * is indicated by `success`.
     */
    end(success, promiseResult = true) {
        if (!this._active.length) {
            this._handlerFb(this._ident, 'END', success);
        }
        else {
            let handlerResult = false;
            let j = this._active.length - 1;
            let fallThrough = false;
            if (this._stack.paused) {
                j = this._stack.loopPosition - 1;
                handlerResult = promiseResult;
                fallThrough = this._stack.fallThrough;
                this._stack.paused = false;
            }
            if (!fallThrough && handlerResult === false) {
                for (; j >= 0; j--) {
                    handlerResult = this._active[j].end(success);
                    if (handlerResult === true) {
                        break;
                    }
                    else if (handlerResult instanceof Promise) {
                        this._stack.paused = true;
                        this._stack.loopPosition = j;
                        this._stack.fallThrough = false;
                        return handlerResult;
                    }
                }
                j--;
            }
            // cleanup left over handlers (fallThrough for async)
            for (; j >= 0; j--) {
                handlerResult = this._active[j].end(false);
                if (handlerResult instanceof Promise) {
                    this._stack.paused = true;
                    this._stack.loopPosition = j;
                    this._stack.fallThrough = true;
                    return handlerResult;
                }
            }
        }
        this._active = EMPTY_HANDLERS;
        this._ident = 0;
    }
}
exports.ApcParser = ApcParser;
/**
 * Convenient class to allow attaching string based handler functions
 * as APC handlers.
 */
class ApcHandler {
    constructor(_handler) {
        this._handler = _handler;
        this._data = new StringBuilder_1.LimitedStringBuilder(ApcHandler._payloadLimit);
        this._hitLimit = false;
    }
    start() {
        this._data.reset();
        this._hitLimit = false;
    }
    put(data, start, end) {
        if (this._hitLimit) {
            return;
        }
        if (this._data.appendUtf32(data, start, end)) {
            this._hitLimit = true;
        }
    }
    end(success) {
        let ret = false;
        if (this._hitLimit) {
            ret = false;
        }
        else if (success) {
            ret = this._handler(this._data.toString());
            if (ret instanceof Promise) {
                // need to hold data until `ret` got resolved
                // dont care for errors, data will be freed anyway on next start
                return ret.then(res => {
                    this._data.reset();
                    this._hitLimit = false;
                    return res;
                });
            }
        }
        this._data.reset();
        this._hitLimit = false;
        return ret;
    }
}
exports.ApcHandler = ApcHandler;
ApcHandler._payloadLimit = 10000000 /* ParserConstants.PAYLOAD_LIMIT */;
