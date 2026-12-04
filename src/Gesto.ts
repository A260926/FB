import { Client, OnDrag, GestoOptions, GestoEvents, InertiaOptions, InertiaEndReason } from "./types";
import {
    getEventClients, isMouseEvent, isMultiTouch,
} from "./utils";
import EventEmitter, { TargetParam } from "@scena/event-emitter";
import { addEvent, removeEvent, now, IObject, getWindow, isWindow } from "@daybrush/utils";
import { ClientStore } from "./ClientStore";
import {
    InertiaSession, InertiaSample,
    normalizeInertiaOptions, getInertiaVelocity,
} from "./Inertia";

type InertiaFrameHandle = {
    raf: boolean;
    id: number | ReturnType<typeof setTimeout>;
};

type InertiaTouchTrack = {
    samples: InertiaSample[];
    blocked: boolean;
};

const INPUT_TAGNAMES = ["textarea", "input"];
/**
 * You can set up drag, pinch events in any browser.
 */
class Gesto extends EventEmitter<GestoEvents> {
    public options: GestoOptions = {};

    private flag = false;
    private pinchFlag = false;
    private data: IObject<any> = {};
    private isDrag = false;
    private isPinch = false;

    private clientStores: ClientStore[] = [];
    private targets: Array<Element | Window> = [];
    private prevTime: number = 0;
    private doubleFlag: boolean = false;
    private _useMouse = false;
    private _useTouch = false;
    private _useDrag = false;
    private _dragFlag = false;
    private _isTrusted = false;
    private _isMouseEvent = false;
    private _isSecondaryButton = false;
    private _preventMouseEvent = false;
    private _prevInputEvent: any = null;
    private _isDragAPI = false;
    private _isIdle = true;
    private _preventMouseEventId = 0;
    private _window: WindowProxy = window;

    // Optional inertia lifecycle state.
    private _inertiaConfig: InertiaOptions | null = null;
    private _inertiaSession: InertiaSession | null = null;
    private _inertiaSeq = 0;
    private _inertiaFrameHandle: InertiaFrameHandle | null = null;
    private _inertiaTrack: InertiaTouchTrack | null = null;
    // Persistent origin of the accumulated dist coordinate while inertia is
    // enabled, so the next touch catches the current visible position.
    private _coordBaseX = 0;
    private _coordBaseY = 0;
    private _destroyed = false;

    /**
     *
     */
    constructor(targets: Array<Element | Window> | Element | Window, options: GestoOptions = {}) {
        super();
        const elements = [].concat(targets as any) as Array<Element | Window>;
        const firstTarget = elements[0];

        this._window = isWindow(firstTarget) ? firstTarget : getWindow(firstTarget);
        this.options = {
            checkInput: false,
            container: firstTarget && !("document" in firstTarget)  ? getWindow(firstTarget) : firstTarget,
            preventRightClick: true,
            preventWheelClick: true,
            preventClickEventOnDragStart: false,
            preventClickEventOnDrag: false,
            preventClickEventByCondition: null,
            preventDefault: true,
            checkWindowBlur: false,
            keepDragging: false,
            pinchThreshold: 0,
            events: ["touch", "mouse"],
            ...options,
        };
        this._inertiaConfig = normalizeInertiaOptions(this.options.inertia);

        const { container, events, checkWindowBlur } = this.options;

        this._useDrag = events!.indexOf("drag") > -1;
        this._useTouch = events!.indexOf("touch") > -1;
        this._useMouse = events!.indexOf("mouse") > -1;
        this.targets = elements;

        if (this._useDrag) {
            elements.forEach(el => {
                addEvent(el, "dragstart", this.onDragStart);
            });
        }
        if (this._useMouse) {
            elements.forEach(el => {
                addEvent(el, "mousedown", this.onDragStart);
                addEvent(el, "mousemove", this._passCallback);
            });
            addEvent(container!, "contextmenu", this._onContextMenu);
        }
        if (checkWindowBlur) {
            addEvent(getWindow(), "blur", this.onBlur);
        }
        if (this._useTouch) {
            const passive = {
                passive: false,
            };
            elements.forEach(el => {
                addEvent(el, "touchstart", this.onDragStart, passive);
                addEvent(el, "touchmove", this._passCallback, passive);
            });
        }
    }
    /**
     * Stop Gesto's drag events.
     */
    public stop() {
        // An active inertia glide is closed at its last emitted visible position.
        this._stopInertia("stopped");
        this._inertiaTrack = null;

        this.isDrag = false;
        this.data = {};
        this.clientStores = [];
        this.pinchFlag = false;
        this.doubleFlag = false;
        this.prevTime = 0;
        this.flag = false;
        this._isIdle = true;

        this._allowClickEvent();
        this._dettachDragEvent();
        this._isDragAPI = false;
    }
    /**
     * Whether an inertia glide is currently running.
     */
    public isInertiaRunning(): boolean {
        return !!this._inertiaSession && this._inertiaSession.status === "running";
    }
    /**
     * The total moved distance
     */
    public getMovement(clients?: Client[]) {
        return this.getCurrentStore().getMovement(clients) + this.clientStores.slice(1).reduce((prev, cur) => {
            return prev + cur.movement;
        }, 0);
    }
    /**
     * Whether to drag
     */
    public isDragging(): boolean {
        return this.isDrag;
    }
    /**
     * Whether the operation of gesto is finished and is in idle state
     */
    public isIdle(): boolean {
        return this._isIdle;
    }
    /**
     * Whether to start drag
     */
    public isFlag(): boolean {
        return this.flag;
    }
    /**
     * Whether to start pinch
     */
    public isPinchFlag() {
        return this.pinchFlag;
    }
    /**
     * Whether to start double click
     */
    public isDoubleFlag() {
        return this.doubleFlag;
    }
    /**
     * Whether to pinch
     */
    public isPinching() {
        return this.isPinch;
    }

    /**
     * If a scroll event occurs, it is corrected by the scroll distance.
     */
    public scrollBy(deltaX: number, deltaY: number, e: any, isCallDrag: boolean = true) {
        if (!this.flag) {
            return;
        }
        this.clientStores[0].move(deltaX, deltaY);
        isCallDrag && this.onDrag(e, true);
    }
    /**
     * Create a virtual drag event.
     */
    public move([deltaX, deltaY]: number[], inputEvent: any): TargetParam<OnDrag> {
        const store = this.getCurrentStore();
        const nextClients = store.prevClients;

        return this.moveClients(nextClients.map(({ clientX, clientY }) => {
            return {
                clientX: clientX + deltaX,
                clientY: clientY + deltaY,
                originalClientX: clientX,
                originalClientY: clientY,
            };
        }), inputEvent, true);
    }
    /**
     * The dragStart event is triggered by an external event.
     */
    public triggerDragStart(e: any) {
        this.onDragStart(e, false);
    }
    /**
     * Set the event data while dragging.
     */
    public setEventData(data: IObject<any>) {
        const currentData = this.data;

        for (const name in data) {
            currentData[name] = data[name];
        }
        return this;
    }
    /**
     * Set the event data while dragging.
     * Use `setEventData`
     * @deprecated
     */
    public setEventDatas(data: IObject<any>) {
        return this.setEventData(data);
    }
    /**
     * Get the current event state while dragging.
     */
    public getCurrentEvent(inputEvent: any = this._prevInputEvent) {
        return {
            data: this.data,
            datas: this.data,
            ...this._getPosition(),
            movement: this.getMovement(),
            isDrag: this.isDrag,
            isPinch: this.isPinch,
            isScroll: false,
            inputEvent,
        };
    }
    /**
     * Get & Set the event data while dragging.
     */
    public getEventData() {
        return this.data;
    }
    /**
     * Get & Set the event data while dragging.
     * Use getEventData method
     * @depreacated
     */
    public getEventDatas() {
        return this.data;
    }
    /**
     * Unset Gesto
     */
    public unset() {
        const targets = this.targets;
        const container = this.options.container!;

        // Release the inertia frame task. `unset` never emits inertiaEnd.
        this._destroyed = true;
        this._cancelInertiaFrame();
        this._inertiaSession = null;
        this._inertiaTrack = null;

        this.off();
        removeEvent(this._window, "blur", this.onBlur);

        if (this._useDrag) {
            targets.forEach(el => {
                removeEvent(el, "dragstart", this.onDragStart);
            });
        }
        if (this._useMouse) {
            targets.forEach(target => {
                removeEvent(target, "mousedown", this.onDragStart);
            });
            removeEvent(container, "contextmenu", this._onContextMenu);
        }
        if (this._useTouch) {
            targets.forEach(target => {
                removeEvent(target, "touchstart", this.onDragStart);
            });
            removeEvent(container, "touchstart", this.onDragStart);
        }
        this._prevInputEvent = null;
        this._allowClickEvent();
        this._dettachDragEvent();
    }
    public onDragStart = (e: any, isTrusted = true) => {
        if (!this.flag && e.cancelable === false) {
            return;
        }
        const isDragAPI = e.type.indexOf("drag") > -1;

        if (this.flag && isDragAPI) {
            return;
        }

        this._isDragAPI = true;
        const {
            container,
            pinchOutside,
            preventWheelClick,
            preventRightClick,
            preventDefault,
            checkInput,
            dragFocusedInput,
            preventClickEventOnDragStart,
            preventClickEventOnDrag,
            preventClickEventByCondition,
        } = this.options;
        const useTouch = this._useTouch;
        const isDragStart = !this.flag;

        this._isSecondaryButton = e.which === 3 || e.button === 2;

        if (
            (preventWheelClick && (e.which === 2 || e.button === 1))
            || (preventRightClick && (e.which === 3 || e.button === 2))
        ) {
            this.stop();
            return false;
        }

        if (isDragStart) {
            const activeElement = this._window.document.activeElement as HTMLElement;
            const target = e.target as HTMLElement;

            if (target) {
                const tagName = target.tagName.toLowerCase();
                const hasInput = INPUT_TAGNAMES.indexOf(tagName) > -1;
                const hasContentEditable = target.isContentEditable;

                if (hasInput || hasContentEditable) {
                    if (checkInput || (!dragFocusedInput && activeElement === target)) {
                        // force false or already focused.
                        return false;
                    }
                    // no focus
                    if (activeElement && (
                        activeElement === target
                        || (hasContentEditable && activeElement.isContentEditable && activeElement.contains(target))
                    )) {
                        if (dragFocusedInput) {
                            target.blur();
                        } else {
                            return false;
                        }
                    }
                } else if ((preventDefault || e.type === "touchstart") && activeElement) {
                    const activeTagName = activeElement.tagName.toLowerCase();

                    if (activeElement.isContentEditable || INPUT_TAGNAMES.indexOf(activeTagName) > -1) {
                        activeElement.blur();
                    }
                }

                if (preventClickEventOnDragStart || preventClickEventOnDrag || preventClickEventByCondition) {
                    addEvent(this._window, "click", this._onClick, true);
                }
            }
            // A new touch/mouse/API drag catches the current inertia position:
            // close the old session at its last emitted visible position and
            // hand that coordinate to the new store before dragStart is notified.
            let inertiaBase: { x: number; y: number } | null = null;

            if (this._inertiaConfig) {
                inertiaBase = this._interruptInertia();
                if (this._destroyed) {
                    return false;
                }
            }

            this.clientStores = [new ClientStore(getEventClients(e))];
            if (inertiaBase) {
                const primaryStore = this.getCurrentStore();

                primaryStore.distOffsetX = inertiaBase.x;
                primaryStore.distOffsetY = inertiaBase.y;
            }
            this._inertiaTrack = e && e.type === "touchstart"
                ? { samples: [], blocked: false }
                : null;
            this._isIdle = false;
            this.flag = true;
            this.isDrag = false;
            this._isTrusted = isTrusted;
            this._dragFlag = true;
            this._prevInputEvent = e;
            this.data = {};

            this.doubleFlag = now() - this.prevTime < 200;
            this._isMouseEvent = isMouseEvent(e);
            if (!this._isMouseEvent && this._preventMouseEvent) {
                this._allowMouseEvent();
            }

            const result = this._preventMouseEvent || this.emit("dragStart", {
                data: this.data,
                datas: this.data,
                inputEvent: e,
                isMouseEvent: this._isMouseEvent,
                isSecondaryButton: this._isSecondaryButton,
                isTrusted,
                isDouble: this.doubleFlag,
                ...this.getCurrentStore().getPosition(),
                preventDefault() {
                    e.preventDefault();
                },
                preventDrag: () => {
                    this._dragFlag = false;
                },
            });
            if (result === false) {
                this.stop();
            }
            if (this._isMouseEvent && this.flag && preventDefault) {
                e.preventDefault();
            }
        }
        if (!this.flag) {
            return false;
        }
        let timer = 0;

        if (isDragStart) {
            this._attchDragEvent();

            // wait pinch
            if (useTouch && pinchOutside) {
                timer = setTimeout(() => {
                    addEvent(container!, "touchstart", this.onDragStart, {
                        passive: false
                    });
                });
            }
        } else if (useTouch && pinchOutside) {
            // pinch is occured
            removeEvent(container!, "touchstart", this.onDragStart);
        }
        if (this.flag && isMultiTouch(e)) {
            clearTimeout(timer);
            this._markInertiaBlocked();
            if (isDragStart && (e.touches.length !== e.changedTouches.length)) {
                return;
            }
            if (!this.pinchFlag) {
                this.onPinchStart(e);
            }
        }

    }
    public onDrag = (e: any, isScroll?: boolean) => {
        if (!this.flag) {
            return;
        }
        const {
            preventDefault,
        } = this.options;
        if (!this._isMouseEvent && preventDefault) {
            e.preventDefault();
        }
        this._prevInputEvent = e;
        const clients = getEventClients(e);
        const result = this.moveClients(clients, e, false);

        this._recordInertiaSample(e, result);

        if (this._dragFlag) {
            if (this.pinchFlag || result.deltaX || result.deltaY) {
                const dragResult = this._preventMouseEvent || this.emit("drag", {
                    ...result,
                    isScroll: !!isScroll,
                    inputEvent: e,
                });

                if (dragResult === false) {
                    this.stop();
                    return;
                }
            }
            if (this.pinchFlag) {
                this.onPinch(e, clients);
            }
        }

        this.getCurrentStore().getPosition(clients, true);
    }
    public onDragEnd = (e?: any) => {
        if (!this.flag) {
            return;
        }
        const {
            pinchOutside,
            container,
            preventClickEventOnDrag,
            preventClickEventOnDragStart,
            preventClickEventByCondition,
        } = this.options;
        const isDrag = this.isDrag;

        if (preventClickEventOnDrag || preventClickEventOnDragStart || preventClickEventByCondition) {
            requestAnimationFrame(() => {
                this._allowClickEvent();
            });
        }
        if (!preventClickEventByCondition && !preventClickEventOnDragStart && preventClickEventOnDrag && !isDrag) {
            this._allowClickEvent();
        }

        if (this._useTouch && pinchOutside) {
            removeEvent(container!, "touchstart", this.onDragStart);
        }
        if (this.pinchFlag) {
            this.onPinchEnd(e);
        }
        const clients = e?.touches ? getEventClients(e) : [];
        const clientsLength = clients.length;

        if (clientsLength === 0 || !this.options.keepDragging) {
            this.flag = false;
        } else {
            this._addStore(new ClientStore(clients));
        }


        const position = this._getPosition();
        const currentTime = now();
        const isDouble = !isDrag && this.doubleFlag;

        this._prevInputEvent = null;
        this.prevTime = isDrag || isDouble ? 0 : currentTime;

        if (!this.flag) {
            this._dettachDragEvent();

            this._preventMouseEvent || this.emit("dragEnd", {
                data: this.data,
                datas: this.data,
                isDouble,
                isDrag: isDrag,
                isClick: !isDrag,
                isMouseEvent: this._isMouseEvent,
                isSecondaryButton: this._isSecondaryButton,
                inputEvent: e,
                isTrusted: this._isTrusted,
                ...position,
            });

            this.clientStores = [];

            if (!this._isMouseEvent) {
                this._preventMouseEvent = true;

                // Prevent the problem of touch event and mouse event occurring simultaneously
                clearTimeout(this._preventMouseEventId);
                this._preventMouseEventId = setTimeout(() => {
                    this._preventMouseEvent = false;
                }, 200);
            }
            this._isIdle = true;

            // dragEnd has been notified at its original timing; inertia is an
            // independent lifecycle and may or may not start from this release.
            this._coordBaseX = position.distX;
            this._coordBaseY = position.distY;
            this._tryStartInertia(e, position.distX, position.distY);
        }
    }
    public onPinchStart(e: TouchEvent) {
        const { pinchThreshold } = this.options;

        this._markInertiaBlocked();

        if (this.isDrag && this.getMovement() > pinchThreshold!) {
            return;
        }
        const store = new ClientStore(getEventClients(e));

        this.pinchFlag = true;
        this._addStore(store);

        const result = this.emit("pinchStart", {
            data: this.data,
            datas: this.data,
            angle: store.getAngle(),
            touches: this.getCurrentStore().getPositions(),
            ...store.getPosition(),
            inputEvent: e,
            isTrusted: this._isTrusted,
            preventDefault() {
                e.preventDefault();
            },
            preventDrag: () => {
                this._dragFlag = false;
            },
        });

        if (result === false) {
            this.pinchFlag = false;
        }
    }
    public onPinch(e: TouchEvent, clients: Client[]) {
        if (!this.flag || !this.pinchFlag || clients.length < 2) {
            return;
        }

        const store = this.getCurrentStore();
        this.isPinch = true;

        this.emit("pinch", {
            data: this.data,
            datas: this.data,
            movement: this.getMovement(clients),
            angle: store.getAngle(clients),
            rotation: store.getRotation(clients),
            touches: store.getPositions(clients),
            scale: store.getScale(clients),
            distance: store.getDistance(clients),
            ...store.getPosition(clients),
            inputEvent: e,
            isTrusted: this._isTrusted,
        });
    }
    public onPinchEnd(e: TouchEvent) {
        if (!this.pinchFlag) {
            return;
        }
        const isPinch = this.isPinch;

        this.isPinch = false;
        this.pinchFlag = false;
        const store = this.getCurrentStore();
        this.emit("pinchEnd", {
            data: this.data,
            datas: this.data,
            isPinch,
            touches: store.getPositions(),
            ...store.getPosition(),
            inputEvent: e,
        });
    }
    private getCurrentStore() {
        return this.clientStores[0];
    }
    private moveClients(clients: Client[], inputEvent: any, isAdd: boolean): TargetParam<OnDrag> {
        const position = this._getPosition(clients, isAdd);

        const isPrevDrag = this.isDrag;

        if (position.deltaX || position.deltaY) {
            this.isDrag = true;
        }
        let isFirstDrag = false;

        if (!isPrevDrag && this.isDrag) {
            isFirstDrag = true;
        }

        return {
            data: this.data,
            datas: this.data,
            ...position,
            movement: this.getMovement(clients),
            isDrag: this.isDrag,
            isPinch: this.isPinch,
            isScroll: false,
            isMouseEvent: this._isMouseEvent,
            isSecondaryButton: this._isSecondaryButton,
            inputEvent,
            isTrusted: this._isTrusted,
            isFirstDrag,
        };
    }
    private onBlur = () => {
        this.onDragEnd();
    }
    private _addStore(store: ClientStore) {
        this.clientStores.splice(0, 0, store);
    }
    private _getPosition(clients?: Client[], isAdd?: boolean) {
        const store = this.getCurrentStore();
        const position = store.getPosition(clients, isAdd);

        const { distX, distY } = this.clientStores.slice(1).reduce((prev, cur) => {
            const storePosition = cur.getPosition();

            prev.distX += storePosition.distX;
            prev.distY += storePosition.distY;
            return prev;
        }, position);

        return {
            ...position,
            distX,
            distY,
        };
    }
    private _allowClickEvent = () => {
        removeEvent(this._window, "click", this._onClick, true);
    };
    private _attchDragEvent() {
        const win = this._window;
        const container = this.options.container!;
        const passive = {
            passive: false
        };

        if (this._isDragAPI) {
            addEvent(container, "dragover", this.onDrag, passive);
            addEvent(win, "dragend", this.onDragEnd);
        }
        if (this._useMouse) {
            addEvent(container, "mousemove", this.onDrag);
            addEvent(win, "mouseup", this.onDragEnd);
        }

        if (this._useTouch) {
            addEvent(container, "touchmove", this.onDrag, passive);
            addEvent(win, "touchend", this.onDragEnd, passive);
            addEvent(win, "touchcancel", this.onDragEnd, passive);
        }
    };
    private _dettachDragEvent() {
        const win = this._window;
        const container = this.options.container!;

        if (this._isDragAPI) {
            removeEvent(container, "dragover", this.onDrag);
            removeEvent(win, "dragend", this.onDragEnd);
        }
        if (this._useMouse) {
            removeEvent(container, "mousemove", this.onDrag);
            removeEvent(win, "mouseup", this.onDragEnd);
        }

        if (this._useTouch) {
            removeEvent(container, "touchstart", this.onDragStart);
            removeEvent(container, "touchmove", this.onDrag);
            removeEvent(win, "touchend", this.onDragEnd);
            removeEvent(win, "touchcancel", this.onDragEnd);
        }
    };
    private _onClick = (e: MouseEvent) => {
        this._allowClickEvent();
        this._allowMouseEvent();

        const preventClickEventByCondition = this.options.preventClickEventByCondition;
        if (preventClickEventByCondition?.(e)) {
            return;
        }
        e.stopPropagation();
        e.preventDefault();
    }
    private _onContextMenu = (e: MouseEvent) => {
        const options = this.options;
        if (!options.preventRightClick) {
            e.preventDefault();
        } else {
            this.onDragEnd(e);
        }
    }
    private _allowMouseEvent() {
        this._preventMouseEvent = false;
        clearTimeout(this._preventMouseEventId);
    }
    private _passCallback = () => { };

    // -------------------------------------------------------------------------
    // Optional inertia glide lifecycle
    // -------------------------------------------------------------------------

    /**
     * Monotonic clock shared by sample timestamps and frame evaluation.
     * The target window's performance clock wins (also used by the browser
     * rAF timeline); hosts without it fall back to the global monotonic clock
     * and finally to Date.now.
     */
    private _inertiaNow(): number {
        const windowPerformance = this._window.performance;

        if (windowPerformance && typeof windowPerformance.now === "function") {
            return windowPerformance.now();
        }
        if (typeof performance !== "undefined" && performance && typeof performance.now === "function") {
            return performance.now();
        }
        return now();
    }

    private _requestInertiaFrame(callback: FrameRequestCallback): InertiaFrameHandle {
        const win = this._window;

        if (typeof win.requestAnimationFrame === "function") {
            return { raf: true, id: win.requestAnimationFrame(callback) };
        }
        if (typeof requestAnimationFrame === "function") {
            return { raf: true, id: requestAnimationFrame(callback) };
        }
        // Non-browser hosts (for example the Node test runtime) fall back to a
        // timer; production browsers always use the window's rAF.
        return { raf: false, id: setTimeout(callback, 16) };
    }

    private _cancelInertiaFrame() {
        const handle = this._inertiaFrameHandle;

        this._inertiaFrameHandle = null;
        if (!handle) {
            return;
        }
        if (handle.raf) {
            const win = this._window;

            if (typeof win.cancelAnimationFrame === "function") {
                win.cancelAnimationFrame(handle.id as number);
            } else if (typeof cancelAnimationFrame === "function") {
                cancelAnimationFrame(handle.id as number);
            }
        } else {
            clearTimeout(handle.id as ReturnType<typeof setTimeout>);
        }
    }

    private _markInertiaBlocked() {
        if (this._inertiaTrack) {
            this._inertiaTrack.blocked = true;
        }
    }

    private _recordInertiaSample(e: any, result: TargetParam<OnDrag>) {
        const track = this._inertiaTrack;

        if (!track || track.blocked) {
            return;
        }
        // Only genuine touch-move samples of the qualifying single touch are used.
        if (!e || e.type !== "touchmove" || !e.touches) {
            return;
        }
        track.samples.push({
            t: this._inertiaNow(),
            x: result.distX,
            y: result.distY,
        });
    }

    /**
     * Evaluate whether the just-ended touch gesture may start inertia and, if
     * so, create the session. This runs once after dragEnd has been emitted.
     */
    private _tryStartInertia(e: any, endX: number, endY: number) {
        const config = this._inertiaConfig;
        const track = this._inertiaTrack;

        // The track belongs to the ended gesture and is consumed exactly once.
        this._inertiaTrack = null;

        if (!config || !track) {
            return;
        }
        // Only a normal touchend of the current touch session starts inertia;
        // touchcancel, blur/context-menu ends and mouse/drag-API ends do not.
        if (!e || e.type !== "touchend" || this._isMouseEvent) {
            return;
        }
        // The gesture must have stayed a single-finger drag without pinch.
        if (track.blocked) {
            return;
        }
        // Bounds constrain only the inertia segment. A release already outside
        // the bounds starts no inertia (the real drag is never clamped).
        const { left, right, top, bottom } = config.bounds;

        if (endX < left || endX > right || endY < top || endY > bottom) {
            return;
        }

        const endTime = this._inertiaNow();
        const velocity = getInertiaVelocity(track.samples, endTime);

        if (!velocity) {
            return;
        }

        this._startInertiaSession(
            config, endX, endY,
            velocity.velocityX, velocity.velocityY,
            endTime,
        );
    }

    private _startInertiaSession(
        config: InertiaOptions,
        startX: number,
        startY: number,
        velocityX: number,
        velocityY: number,
        startTime: number,
    ) {
        const seq = ++this._inertiaSeq;
        const session = new InertiaSession(
            seq, startTime, startX, startY, velocityX, velocityY, config,
        );

        this._inertiaSession = session;
        this._coordBaseX = startX;
        this._coordBaseY = startY;

        this.emit("inertiaStart", {
            distX: startX,
            distY: startY,
            velocityX,
            velocityY,
            deceleration: config.deceleration,
            bounds: config.bounds,
        });

        // A handler may have called stop/unset or started another drag inside
        // inertiaStart; the session must not schedule a frame afterwards.
        if (this._inertiaSession !== session || session.status !== "running") {
            return;
        }
        this._scheduleInertiaFrame(session);
    }

    private _scheduleInertiaFrame(session: InertiaSession) {
        // At most one pending frame per session; drop any stale handle first.
        this._cancelInertiaFrame();
        this._inertiaFrameHandle = this._requestInertiaFrame(this._onInertiaFrame);
    }

    private _onInertiaFrame = (time?: number) => {
        const session = this._inertiaSession;

        // A stale frame from a previous/ended session must never write again.
        if (!session || session.status !== "running") {
            return;
        }

        const frameTime = typeof time === "number" && Number.isFinite(time)
            ? time
            : this._inertiaNow();
        const state = session.evaluate(frameTime - session.startTime);

        const deltaX = state.x - session.lastX;
        const deltaY = state.y - session.lastY;

        // The emitted position is the last *visible* position of this session.
        session.lastX = state.x;
        session.lastY = state.y;
        session.lastVelocityX = state.velocityX;
        session.lastVelocityY = state.velocityY;

        this.emit("inertia", {
            deltaX,
            deltaY,
            distX: state.x,
            distY: state.y,
            velocityX: state.velocityX,
            velocityY: state.velocityY,
        });

        // Reentrancy inside an inertia handler may stop/unset the session or
        // start a new drag that interrupted it. Never continue the old session.
        if (this._inertiaSession !== session || session.status !== "running") {
            return;
        }

        if (state.finished) {
            this._finishInertia(session, "settled");
            return;
        }
        this._scheduleInertiaFrame(session);
    }

    /**
     * Close a session at its last emitted visible position and notify
     * `inertiaEnd` exactly once. Identity checks prevent duplicate ends and
     * old cleanups from touching a newer session.
     */
    private _finishInertia(session: InertiaSession, reason: InertiaEndReason) {
        if (this._inertiaSession !== session) {
            return;
        }
        session.status = "ended";
        this._cancelInertiaFrame();
        this._inertiaSession = null;
        this._coordBaseX = session.lastX;
        this._coordBaseY = session.lastY;

        this.emit("inertiaEnd", {
            reason,
            distX: session.lastX,
            distY: session.lastY,
            velocityX: session.lastVelocityX,
            velocityY: session.lastVelocityY,
        });
    }

    private _stopInertia(reason: InertiaEndReason) {
        const session = this._inertiaSession;

        if (!session) {
            return;
        }
        this._finishInertia(session, reason);
    }

    /**
     * End the running inertia because a new drag session is starting.
     * The old motion closes at the last emitted visible position with
     * `reason: "interrupted"`; the returned point is the coordinate the new
     * drag's dist must continue from.
     */
    private _interruptInertia(): { x: number; y: number } {
        const session = this._inertiaSession;

        if (!session) {
            return { x: this._coordBaseX, y: this._coordBaseY };
        }

        session.status = "ended";
        this._cancelInertiaFrame();
        this._inertiaSession = null;
        this._coordBaseX = session.lastX;
        this._coordBaseY = session.lastY;

        this.emit("inertiaEnd", {
            reason: "interrupted",
            distX: session.lastX,
            distY: session.lastY,
            velocityX: session.lastVelocityX,
            velocityY: session.lastVelocityY,
        });

        return { x: session.lastX, y: session.lastY };
    }
}

export default Gesto;
