import { fromPartial } from '@total-typescript/shoehorn';

export function setupMockWindow() {
    const listeners: Record<string, (() => void)[]> = {};

    let width = 1000;
    let height = 2000;

    return fromPartial<Window>({
        addEventListener: (type: string, listener: () => void) => {
            if (!listeners[type]) {
                listeners[type] = [];
            }
            listeners[type].push(listener);
            if (type === 'load') {
                listener();
            }
        },
        removeEventListener: (type: string, listener: () => void) => {
            if (listeners[type]) {
                const index = listeners[type].indexOf(listener);
                if (index > -1) {
                    listeners[type].splice(index, 1);
                }
            }
        },
        dispatchEvent: (event: Event) => {
            const items = listeners[event.type];
            if (!items) {
                return;
            }
            items.forEach((item) => item());
        },
        document: document,
        close: () => {
            listeners['beforeunload']?.forEach((f) => f());
        },
        get innerWidth() {
            return width++;
        },
        get innerHeight() {
            return height++;
        },
    });
}

export interface ControllableMockWindow {
    readonly window: Window;
    readonly listeners: Record<string, Array<() => void>>;
    /** Whether {@link close} has been invoked. */
    readonly closed: boolean;
    /** Manually fire the registered `load` listeners, simulating a completed page load. */
    load: () => void;
    /** Simulate the popup being closed (fires `beforeunload` and `unload`). */
    close: () => void;
}

/**
 * A window mock based on {@link setupMockWindow} but whose `load` event is
 * fired manually via {@link ControllableMockWindow.load}, allowing tests to
 * control the load order of several popout windows and to simulate early
 * closure or late loads.
 */
export function setupControllableMockWindow(): ControllableMockWindow {
    const listeners: Record<string, (() => void)[]> = {};

    let width = 1000;
    let height = 2000;
    let closed = false;

    const mockWindow = fromPartial<Window>({
        addEventListener: (type: string, listener: () => void) => {
            if (!listeners[type]) {
                listeners[type] = [];
            }
            listeners[type].push(listener);
        },
        removeEventListener: (type: string, listener: () => void) => {
            if (listeners[type]) {
                const index = listeners[type].indexOf(listener);
                if (index > -1) {
                    listeners[type].splice(index, 1);
                }
            }
        },
        dispatchEvent: (event: Event) => {
            const items = listeners[event.type];
            if (!items) {
                return;
            }
            items.forEach((item) => item());
        },
        document: document,
        closed: false,
        close: () => {
            if (closed) {
                return;
            }
            closed = true;
            listeners['beforeunload']?.forEach((f) => f());
            listeners['unload']?.forEach((f) => f());
        },
        focus: () => {
            // noop
        },
        screenX: 120,
        screenY: 80,
        get innerWidth() {
            return width++;
        },
        get innerHeight() {
            return height++;
        },
    });

    return {
        window: mockWindow,
        listeners,
        get closed() {
            return closed;
        },
        load: () => {
            listeners['load']?.forEach((listener) => listener());
        },
        close: () => {
            mockWindow.close();
        },
    };
}
