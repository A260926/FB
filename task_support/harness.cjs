'use strict';

/**
 * Shared harness for task_support/feature.test.cjs.
 *
 * Loads the Hammer sources exactly the way the shipped bundle is assembled
 * (same file list/order as the Gruntfile), inside a vm context with a manual
 * clock. No DOM/touch device or third-party gesture framework is involved:
 * recognizers are driven through Manager.recognize() with synthetic input
 * objects and timers run only when the test advances the clock.
 */

const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const root = path.resolve(__dirname, '..');

function bundledSources() {
    const glob = (dir) => fs.readdirSync(path.join(root, dir))
        .filter((name) => name.endsWith('.js'))
        .sort()
        .map((name) => dir + '/' + name);

    return [
        'src/hammer.prefix.js',
        'src/utils.js',
        'src/input.js',
        ...glob('src/input'),
        'src/touchaction.js',
        'src/recognizer.js',
        ...glob('src/recognizers'),
        'src/hammer.js',
        'src/manager.js',
        'src/expose.js',
        'src/hammer.suffix.js'
    ];
}

/**
 * Manual clock with deterministic timer ordering.
 */
function createClock() {
    let time = 0;
    let sequence = 0;
    const timers = [];

    function setTimeoutFn(fn, delay) {
        const timer = {
            id: ++sequence,
            due: time + (delay || 0),
            fn: fn,
            cancelled: false,
            fired: false
        };
        timers.push(timer);
        return timer.id;
    }

    function clearTimeoutFn(id) {
        for (const timer of timers) {
            if (timer.id === id) {
                timer.cancelled = true;
            }
        }
    }

    return {
        setTimeout: setTimeoutFn,
        clearTimeout: clearTimeoutFn,
        now() {
            return time;
        },
        advance(ms) {
            const target = time + ms;
            let progressed = true;
            while (progressed) {
                progressed = false;
                let next = null;
                for (const timer of timers) {
                    if (timer.cancelled || timer.fired || timer.due > target) {
                        continue;
                    }
                    if (!next || timer.due < next.due ||
                            (timer.due === next.due && timer.id < next.id)) {
                        next = timer;
                    }
                }
                if (next) {
                    time = next.due;
                    next.fired = true;
                    next.fn();
                    progressed = true;
                }
            }
            time = target;
        },
        pending() {
            return timers.filter((timer) => !timer.cancelled && !timer.fired);
        }
    };
}

function loadHammer() {
    const clock = createClock();

    const doc = {
        createElement() {
            return {style: {}};
        },
        createEvent() {
            return {
                initEvent() {},
                dispatchEvent() {}
            };
        },
        addEventListener() {},
        removeEventListener() {}
    };
    const win = {
        document: doc,
        navigator: {userAgent: 'test'},
        addEventListener() {},
        removeEventListener() {}
    };

    const context = {
        window: win,
        document: doc,
        navigator: win.navigator,
        module: {exports: {}},
        setTimeout: clock.setTimeout,
        clearTimeout: clock.clearTimeout,
        console,
        Date: {now: clock.now}
    };

    const code = bundledSources()
        .map((file) => fs.readFileSync(path.join(root, file), 'utf8'))
        .join('\n');

    vm.runInNewContext(code, context);

    return {Hammer: context.module.exports, clock: clock};
}

/**
 * Minimal input class for Manager construction; it binds no listeners.
 */
function FakeInput() {}
FakeInput.prototype.destroy = function() {};
FakeInput.prototype.init = function() {};

function makeManager(Hammer) {
    const element = {
        style: {},
        ownerDocument: {
            createEvent() {
                return {initEvent() {}, dispatchEvent() {}};
            }
        }
    };
    return new Hammer.Manager(element, {
        inputClass: FakeInput,
        recognizers: []
    });
}

/**
 * Build a recognizer that only reacts to explicit synthetic input of the
 * requested eventType, using state supplied by the test. This keeps the tests
 * independent of the built-in recognizers' own thresholds.
 */
function ScriptedRecognizer(Recognizer, options) {
    function Scripted() {
        Recognizer.apply(this, arguments);
        this.script = [];
        this._timer = null;
    }

    Scripted.prototype = Object.create(Recognizer.prototype);
    Scripted.prototype.constructor = Scripted;
    Scripted.prototype.defaults = {event: options.event};

    Scripted.prototype.scriptNext = function(states) {
        this.script = states.slice();
    };

    Scripted.prototype.process = function() {
        if (this.script.length) {
            return this.script.shift();
        }
        // no scripted state left: stay POSSIBLE so the recognizer does not
        // re-emit or transition on its own between scripted cycles
        return 1;
    };

    return Scripted;
}

module.exports = {
    bundledSources: bundledSources,
    loadHammer: loadHammer,
    createClock: createClock,
    makeManager: makeManager,
    ScriptedRecognizer: ScriptedRecognizer,
    root: root
};
