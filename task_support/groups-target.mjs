import {setupDOM, rectangle} from './dom.mjs';
import {createRequire} from 'node:module';

export default async ({scenario, check}) => {
    const env = setupDOM();
    const require = createRequire(import.meta.url);
    const noUiSlider = require('../.task-build/cjs/nouislider.js');

    const RANGE = {min: [0, 1], '40%': [60, 5], '70%': [160, 20], max: 300};
    const START = [10, 70, 180, 280];

    function makeTarget() {
        const target = document.createElement('div');
        document.body.append(target);
        return target;
    }

    function createGrouped(extra) {
        const target = makeTarget();
        const api = noUiSlider.create(
            target,
            Object.assign(
                {
                    start: START.slice(),
                    range: RANGE,
                    margin: 10,
                    valueGroups: [[0, 1, 2]],
                    animate: false,
                },
                extra || {}
            )
        );
        const base = target.querySelector('.noUi-base');
        base.getBoundingClientRect = () => rectangle(0, 0, 200, 20);
        target.getBoundingClientRect = () => rectangle(0, 0, 200, 20);
        return {target, api, base};
    }

    function mouse(element, type, x, buttons) {
        (element || document.documentElement).dispatchEvent(
            new MouseEvent(type, {bubbles: true, buttons: buttons === undefined ? 1 : buttons, clientX: x, clientY: 10})
        );
    }

    function key(element, name) {
        element.dispatchEvent(new env.window.KeyboardEvent('keydown', {key: name}));
    }

    const closeTo = (a, b) => Math.abs(a - b) <= 1e-7;

    function valuesCloseTo(actual, expected) {
        return actual.length === expected.length && actual.every((value, index) => closeTo(value, expected[index]));
    }

    await scenario('lattice', async () => {
        const first = createGrouped();
        check(valuesCloseTo(first.api.get(true), START), 'initial values are the exact start values');
        check(
            JSON.stringify(first.api.steps()) === JSON.stringify([[null, 20], [null, 20], [null, 20], [20, 20]]),
            'steps() reports the common group deltas'
        );

        first.api.setHandle(0, 30);
        check(valuesCloseTo(first.api.get(true), [30, 90, 200, 280]), 'common legal delta 20 across segments');

        first.api.setHandle(0, 35);
        check(valuesCloseTo(first.api.get(true), [30, 90, 200, 280]), 'sub-step request does not move');

        first.api.setHandle(1, 155);
        check(
            valuesCloseTo(first.api.get(true), [90, 150, 260, 280]),
            'cross-segment common lattice: delta 60 lands every member on its segment step'
        );
        const values = first.api.get(true);
        check(values[1] - values[0] === 60 && values[2] - values[1] === 110, 'value differences preserved exactly');
        first.api.destroy();

        // A 10^12 span: exact common lattice without iterating the range.
        const big = createGrouped({
            start: [2000000, 501000000000],
            range: {min: [0, 1000000], '50%': [500000000000, 1000000000], max: 1000000000000},
            margin: undefined,
            valueGroups: [[0, 1]],
        });
        big.api.setHandle(0, 1002000000);
        check(valuesCloseTo(big.api.get(true), [1002000000, 502000000000]), '10^12 span: exact common delta 1e9');
        check(big.api.get(true)[1] - big.api.get(true)[0] === 500998000000, '10^12 span: difference preserved exactly');
        big.api.setHandle(0, 1999999999);
        check(valuesCloseTo(big.api.get(true), [1002000000, 502000000000]), '10^12 span: sub-step request rejected');
        big.api.destroy();
    });

    await scenario('input', async () => {
        const first = createGrouped({keyboardPageMultiplier: 3});

        first.api.setHandle(2, 10000);
        check(valuesCloseTo(first.api.get(true), [90, 150, 260, 280]), 'boundary: clamped to the margin-limited delta');

        first.api.setHandle(2, -10000);
        check(valuesCloseTo(first.api.get(true), START), 'reversal: the group returns exactly to the start');

        const handles = first.target.querySelectorAll('.noUi-handle');
        key(handles[0], 'ArrowRight');
        check(valuesCloseTo(first.api.get(true), [30, 90, 200, 280]), 'arrow key moves to the next common legal position');
        key(handles[0], 'PageUp');
        check(
            valuesCloseTo(first.api.get(true), [90, 150, 260, 280]),
            'PageUp advances keyboardPageMultiplier legal positions'
        );
        key(handles[2], 'End');
        check(valuesCloseTo(first.api.get(true), [90, 150, 260, 280]), 'End stays at the farthest legal position');
        key(handles[2], 'Home');
        check(valuesCloseTo(first.api.get(true), START), 'Home moves to the farthest legal position down');
        first.api.destroy();

        // API conflicts must not write anything.
        const second = createGrouped();
        const log = [];
        for (const name of ['slide', 'update', 'change', 'set']) {
            second.api.on(name, (values, handleNumber, unencoded) => log.push([name, handleNumber, unencoded.slice()]));
        }
        log.length = 0;

        let threw = false;
        try {
            second.api.set([40, 95, null, null]);
        } catch (error) {
            threw = true;
        }
        check(threw, 'conflicting deltas within a group throw');
        check(valuesCloseTo(second.api.get(true), START), 'conflict: values unchanged');
        check(log.length === 0, 'conflict: zero writes, no events');

        second.api.set([35, null, null, null]);
        check(valuesCloseTo(second.api.get(true), START) && log.length === 0, 'illegal complete state rejected silently');

        second.api.set([30, 90, 200, null]);
        check(valuesCloseTo(second.api.get(true), [30, 90, 200, 280]), 'consistent deltas apply to the whole group');
        check(log.filter((entry) => entry[0] === 'set').length === 3, 'set event fires for the explicit handles only');

        second.api.set([null, null, null, 260]);
        check(valuesCloseTo(second.api.get(true), [30, 90, 200, 260]), 'explicit value for a non-group handle applies');

        second.api.set([null, null, null, 205]);
        check(
            valuesCloseTo(second.api.get(true), [30, 90, 200, 260]),
            'state violating margin with the group is rejected as a whole'
        );
        second.api.destroy();

        // Configuration entry validation.
        const invalidConfigs = [
            [{valueGroups: [[0, 2]]}, 'non-consecutive group'],
            [{valueGroups: [[0, 1], [1, 2]]}, 'overlapping groups'],
            [{valueGroups: [[1]]}, 'single-member group'],
            [{behaviour: 'drag'}, 'forbidden behaviour drag'],
            [{behaviour: 'tap-drag-all'}, 'forbidden behaviour drag-all'],
            [{behaviour: 'smooth-steps'}, 'forbidden behaviour smooth-steps'],
            [{behaviour: 'snap'}, 'forbidden behaviour snap'],
            [{behaviour: 'unconstrained'}, 'forbidden behaviour unconstrained'],
            [{range: {min: [0, 1], '50%': [100.5, 10], max: 200}}, 'non-integer range breakpoint'],
            [{range: {min: 0, '50%': [100, 10], max: 200}}, 'non-max segment without explicit step'],
            [{range: {min: [0, 1.5], '50%': [100, 10], max: 200}}, 'non-integer segment step'],
            [{start: [10.5, 70, 180, 280]}, 'non-integer start value'],
            [{start: [10, 72, 180, 280]}, 'start value not on its segment step'],
        ];

        for (const [override, label] of invalidConfigs) {
            let threwInvalid = false;
            try {
                noUiSlider.create(
                    makeTarget(),
                    Object.assign({start: START.slice(), range: RANGE, valueGroups: [[0, 1, 2]]}, override)
                );
            } catch (error) {
                threwInvalid = true;
            }
            check(threwInvalid, 'invalid configuration rejected: ' + label);
        }
    });

    await scenario('commit', async () => {
        const {api, target, base} = createGrouped();
        const log = [];
        const seen = [];

        for (const name of ['slide', 'update', 'change', 'set', 'start', 'end']) {
            api.on(name, (values, handleNumber, unencoded) => log.push([name, handleNumber, unencoded.slice()]));
        }
        api.on('slide.seen', () => seen.push(api.get(true).slice()));
        log.length = 0;

        // Drag handle 0 by +40px: target value 40, requested delta 30, common legal delta 20.
        const handle0 = target.querySelectorAll('.noUi-handle')[0];
        mouse(handle0, 'mousedown', 13);
        mouse(null, 'mousemove', 53);
        check(valuesCloseTo(api.get(true), [30, 90, 200, 280]), 'drag moved the whole group by the common delta');

        const slides = log.filter((entry) => entry[0] === 'slide');
        check(
            slides.length === 3 && slides.every((entry) => valuesCloseTo(entry[2], [30, 90, 200, 280])),
            'slide fires per member and every notification observes the complete state'
        );
        check(seen.length > 0 && seen.every((values) => valuesCloseTo(values, [30, 90, 200, 280])), 'get() inside listeners only sees the complete new state');
        check(log.filter((entry) => entry[0] === 'start').length === 3, 'start fires per group member');

        mouse(null, 'mouseup', 53, 0);
        check(log.filter((entry) => entry[0] === 'end').length === 3, 'end fires per group member');
        log.length = 0;

        // A drag that requests less than one legal step must not move or fire.
        mouse(handle0, 'mousedown', 33);
        mouse(null, 'mousemove', 38);
        check(log.filter((entry) => entry[0] === 'slide').length === 0, 'no slide events when nothing moves');
        mouse(null, 'mouseup', 38, 0);
        log.length = 0;

        // setHandle that cannot place the group must not fake events either.
        api.setHandle(0, 35);
        check(log.length === 0 && valuesCloseTo(api.get(true), [30, 90, 200, 280]), 'no events when a setHandle does not move');
        log.length = 0;

        // Tap on the rail near handle 1: requested delta 20, common legal delta 20.
        mouse(base, 'mousedown', 110);
        check(valuesCloseTo(api.get(true), [50, 110, 220, 280]), 'tap moves the whole group');
        const tapSlides = log.filter((entry) => entry[0] === 'slide');
        check(
            tapSlides.length === 3 && tapSlides.every((entry) => valuesCloseTo(entry[2], [50, 110, 220, 280])),
            'tap: slide per member with the complete state'
        );
        check(
            log.filter((entry) => entry[0] === 'change').length === 3 && log.filter((entry) => entry[0] === 'set').length === 3,
            'tap: change and set fire per member'
        );

        const handles = [...target.querySelectorAll('.noUi-handle')];
        check(
            handles.every((handle, index) => Number(handle.getAttribute('aria-valuenow')) === [50, 110, 220, 280][index]),
            'DOM and ARIA settled for all handles before notification'
        );
        api.destroy();
    });

    await scenario('reconfigure', async () => {
        const {api, target} = createGrouped();
        const log = [];

        for (const name of ['slide', 'change', 'set', 'end', 'start']) {
            api.on(name, (values, handleNumber, unencoded) => log.push([name, handleNumber, unencoded.slice()]));
        }
        log.length = 0;

        const handle0 = target.querySelectorAll('.noUi-handle')[0];
        mouse(handle0, 'mousedown', 13);
        mouse(null, 'mousemove', 53);
        check(valuesCloseTo(api.get(true), [30, 90, 200, 280]), 'drag before reconfigure');
        check(log.filter((entry) => entry[0] === 'start').length === 3, 'start fired per member');

        // Replace the range in the middle of the drag; the values stay legal.
        api.updateOptions({range: {min: [0, 2], '50%': [100, 10], max: 400}});
        check(valuesCloseTo(api.get(true), [30, 90, 200, 280]), 'reconfigure keeps the values');

        // Late move/end events from the old interaction must be inert.
        mouse(null, 'mousemove', 93);
        mouse(null, 'mouseup', 93, 0);
        check(valuesCloseTo(api.get(true), [30, 90, 200, 280]), 'late move does not change values by old ratios');
        check(log.filter((entry) => entry[0] === 'end').length === 0, 'no end fired for the terminated drag');
        check(log.filter((entry) => entry[0] === 'slide').length === 3, 'no slide events after the drag was terminated');

        api.setHandle(0, 50);
        check(valuesCloseTo(api.get(true), [50, 110, 220, 280]), 'setHandle uses the new range lattice');

        // A failing reconfigure keeps configuration, values and events.
        let threw = false;
        try {
            api.updateOptions({range: {min: [0, 7], '50%': [100, 20], max: 400}});
        } catch (error) {
            threw = true;
        }
        check(threw, 'range that cannot host the current group throws');
        check(valuesCloseTo(api.get(true), [50, 110, 220, 280]), 'failed reconfigure keeps values');
        check(api.options.range.min[0] === 0 && api.options.range.max === 400, 'failed reconfigure keeps configuration');

        api.setHandle(0, 70);
        check(valuesCloseTo(api.get(true), [70, 130, 240, 280]), 'slider still works after the failed reconfigure');

        // A start that would change the group differences is rejected.
        threw = false;
        try {
            api.updateOptions({start: [0, 50, 180, 280]});
        } catch (error) {
            threw = true;
        }
        check(threw, 'start that changes group differences throws');
        check(valuesCloseTo(api.get(true), [70, 130, 240, 280]), 'values unchanged after the rejected start');

        // A start that keeps the group differences applies to the whole group.
        api.updateOptions({start: [0, 60, 170, 280]});
        check(valuesCloseTo(api.get(true), [0, 60, 170, 280]), 'start with preserved differences applies');
        api.destroy();

        // destroy also ends an active interaction.
        const second = createGrouped();
        const secondHandle = second.target.querySelectorAll('.noUi-handle')[0];
        mouse(secondHandle, 'mousedown', 13);
        second.api.destroy();
        mouse(null, 'mousemove', 53);
        mouse(null, 'mouseup', 53, 0);
        check(second.target.children.length === 0, 'destroy during a drag cleans up listeners and DOM');
    });

    await scenario('compatibility', async () => {
        // A normal slider without valueGroups behaves exactly as before.
        const target = makeTarget();
        const api = noUiSlider.create(target, {
            start: [50, 150, 250],
            range: {min: [0, 1], '50%': [100, 10], max: 300},
            connect: true,
            behaviour: 'drag-all',
            animate: false,
        });
        const base = target.querySelector('.noUi-base');
        base.getBoundingClientRect = () => rectangle(0, 0, 200, 20);
        target.getBoundingClientRect = () => rectangle(0, 0, 200, 20);

        check(JSON.stringify(api.get(true)) === JSON.stringify([50, 150, 250]), 'ungrouped: create');
        api.setHandle(0, 60);
        check(JSON.stringify(api.get(true)) === JSON.stringify([60, 150, 250]), 'ungrouped: setHandle');
        api.reset();
        check(JSON.stringify(api.get(true)) === JSON.stringify([50, 150, 250]), 'ungrouped: reset');

        const connect = target.querySelector('.noUi-connect');
        mouse(connect, 'mousedown', 100);
        mouse(null, 'mousemove', 120);
        mouse(null, 'mouseup', 120, 0);
        check(JSON.stringify(api.get(true)) === JSON.stringify([70, 190, 290]), 'ungrouped: drag-all still works');

        const handles = target.querySelectorAll('.noUi-handle');
        key(handles[0], 'ArrowRight');
        check(api.get(true)[0] === 71, 'ungrouped: keyboard step unchanged');

        api.updateOptions({margin: 30});
        check(api.options.margin === 30, 'ungrouped: updateOptions works');
        check(typeof api.get()[0] === 'string', 'ungrouped: formatted get() unchanged');
        api.destroy();

        // Passing valueGroups: undefined keeps the default behavior.
        const plain = noUiSlider.create(makeTarget(), {
            start: [10, 20],
            range: {min: 0, max: 100},
            valueGroups: undefined,
        });
        plain.setHandle(0, 15);
        check(JSON.stringify(plain.get(true)) === JSON.stringify([15, 20]), 'valueGroups: undefined is compatible');
        plain.destroy();

        // Configurations that are only invalid for groups are fine without them.
        const relaxed = noUiSlider.create(makeTarget(), {
            start: [10.5, 72.25],
            range: {min: 0, '50%': [100.5, 10], max: 200},
        });
        check(relaxed.get(true).length === 2, 'non-integer range and start are fine without valueGroups');
        relaxed.destroy();
    });

    env.close();
};
