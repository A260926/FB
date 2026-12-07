declare module "panzoom" {
  interface Bounds {
    left: number;
    top: number;
    right: number;
    bottom: number;
  }

  export interface TransformOrigin {
    x: number;
    y: number;
  }

  /**
   * The camera model returned by {@link PanZoom.getTransform}.
   *
   * In the default (legacy) mode the camera is a translation plus a uniform
   * scale and only `x`, `y`, `scale` are meaningful.
   *
   * When `affine: true` is passed to `createPanZoom`, the camera represents
   * the drawing's own similarity transform `T(x, y) S(scale) R(angle)`:
   * `angle` is the saved absolute rotation in radians, with `0` initial and
   * positive values rotating clockwise on screen (CSS/SVG matrix fields
   * `a = scale*cos(angle)`, `b = scale*sin(angle)`,
   * `c = -scale*sin(angle)`, `d = scale*cos(angle)`). The camera never folds
   * in transforms applied outside the target node (owner CSS affine, ancestor
   * transforms/scroll, SVG parent `<g>`, viewBox or preserveAspectRatio).
   */
  export interface Transform {
    x: number;
    y: number;
    scale: number;
    /** Absolute clockwise-positive angle in radians; present in affine mode. */
    angle?: number;
  }

  export interface PanZoomController {
    getOwner: () => Element;
    applyTransform: (transform: Transform) => void;
  }

  export interface Rectangle {
    left: number;
    top: number;
    right: number;
    bottom: number;
  }

  export interface PanZoomOptions {
    filterKey?: () => boolean;
    bounds?: boolean | Bounds;
    maxZoom?: number;
    minZoom?: number;
    boundsPadding?: number;
    zoomDoubleClickSpeed?: number;
    zoomSpeed?: number;
    initialX?: number,
    initialY?: number,
    initialZoom?: number,
    pinchSpeed?: number;
    beforeWheel?: (e: WheelEvent) => void;
    beforeMouseDown?: (e: MouseEvent) => void;
    autocenter?: boolean;
    onTouch?: (e: TouchEvent) => void;
    onDoubleClick?: (e: Event) => void;

    /**
     * Opt-in affine camera mode (default `false`).
     *
     * When enabled, the two built-in controllers (DOM target inside a
     * borderless/paddingless owner, or an initial-transform-free SVG `<g>`
     * whose root `<svg>` keeps its viewBox / preserveAspectRatio) render a
     * rotated similarity matrix and expose {@link PanZoom.rotateTo}. Pointer
     * coordinates for rotate/zoom stay in the shared convention (client CSS
     * pixels minus `owner.getBoundingClientRect().left/top`, along the screen
     * axes), while outer 2D affine transforms and scrolling are accounted for
     * on every operation. The legacy input paths (mouse drag, one-finger pan,
     * two-finger pinch, wheel) are reused; no pinch-rotation gesture is added.
     * Requires `smoothScroll: false`; bounds, autocenter, custom controllers
     * and transformOrigin are out of scope for this mode.
     */
    affine?: boolean;

    /**
     * Called after user "clicks" with a single tap or mouse button.
     * The event comes a bit later after a tap, to allow for double
     * tap disambiguation.
     */
    onClick?: (e: Event) => void;
    smoothScroll?: boolean;
    controller?: PanZoomController;
    enableTextSelection?: boolean;
    disableKeyboardInteraction?: boolean;
    transformOrigin?: TransformOrigin;
  }

  export interface PanZoom {
    dispose: () => void;
    moveBy: (dx: number, dy: number, smooth: boolean) => void;
    moveTo: (x: number, y: number) => void;
    smoothMoveTo: (x: number, y: number) => void;
    centerOn: (ui: any) => void;
    /**
     * Zoom by a multiplicative factor anchored at `(clientX, clientY)`, where
     * the coordinates follow the shared convention: client CSS pixels minus
     * `owner.getBoundingClientRect().left/top` (screen axes).
     */
    zoomTo: (clientX: number, clientY: number, scaleMultiplier: number) => void;
    /**
     * Zoom to an absolute scale anchored at `(clientX, clientY)` using the
     * same owner-relative screen-axis coordinate convention as
     * {@link PanZoom.zoomTo}.
     */
    zoomAbs: (clientX: number, clientY: number, zoomLevel: number) => void;
    smoothZoom: (
      clientX: number,
      clientY: number,
      scaleMultiplier: number
    ) => void;
    smoothZoomAbs: (
      clientX: number,
      clientY: number,
      toScaleValue: number
    ) => void;
    /**
     * Frame a drawing-coordinate rectangle into the actual owner content box.
     *
     * In affine mode the current angle is preserved; the rectangle's four
     * corners are projected (through the camera and the external chain) and
     * the largest uniform scale that fits, capped by `maxZoom`, is chosen and
     * the projected bounding box is centered. For SVG the root svg's full
     * client area (including preserveAspectRatio letterboxing) is the
     * viewport; an outer CSS-transformed axis-aligned bounding box is not used.
     * Throws `RangeError` when the feasible scale is below `minZoom` or the
     * external mapping is non-invertible, and `TypeError` for non-finite or
     * non-positive rectangle dimensions; nothing is mutated on failure.
     * Takes over any running smoothMoveTo / smoothZoom / smoothZoomAbs from
     * the currently presented state and schedules a transform notification.
     */
    showRectangle: (rect: Rectangle | ClientRect) => void;
    /**
     * Rotate the camera to the absolute angle `angle` (radians, positive
     * clockwise) about the drawing point currently under `(x, y)`.
     *
     * `x`/`y` use the same owner-relative screen-axis convention as
     * {@link PanZoom.zoomAbs} (clientX/clientY minus the owner rect's
     * left/top). The current scale is preserved and the anchored drawing point
     * stays at the same screen position. Requires `affine: true`; throws
     * `TypeError` for non-finite arguments and `RangeError` when the external
     * mapping is non-invertible, before any camera change. Cancels running
     * smooth animations, starts from the presented camera state and schedules
     * a display frame with the usual `transform` event.
     */
    rotateTo: (x: number, y: number, angle: number) => void;
    pause: () => void;
    resume: () => void;
    isPaused: () => boolean;
    on: <T>(eventName: string, handler: (e: T) => void) => void;
    off: (eventName: string, handler: Function) => void;
    fire: (eventName: string) => void;
    getTransform: () => Transform;
    getMinZoom: () => number;
    setMinZoom: (newMinZoom: number) => number;
    getMaxZoom: () => number;
    setMaxZoom: (newMaxZoom: number) => number;
    getTransformOrigin: () => TransformOrigin;
    setTransformOrigin: (newTransformOrigin: TransformOrigin) => void;
    getZoomSpeed: () => number;
    setZoomSpeed: (zoomSpeed: number) => void;
  }

  export default function createPanZoom(
    domElement: HTMLElement | SVGElement,
    options?: PanZoomOptions
  ): PanZoom;
}
