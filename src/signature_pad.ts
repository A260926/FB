/**
 * The main idea and some parts of the code (e.g. drawing variable width Bézier curve) are taken from:
 * http://corner.squareup.com/2012/07/smoother-signatures.html
 *
 * Implementation of interpolation using cubic Bézier curves is taken from:
 * https://web.archive.org/web/20160323213433/http://www.benknowscode.com/2012/09/path-interpolation-using-cubic-bezier_9742.html
 *
 * Algorithm for approximated length of a Bézier curve is taken from:
 * http://www.lemoda.net/maths/bezier-length/index.html
 */

import { Bezier, toBasicPoint, type CurveSegmentData } from './bezier.ts';
import {
  cutCurveByEraser,
  distanceToEraserPath,
  type EraserPoint,
} from './eraser.ts';
import { Point, type BasicPoint } from './point.ts';
import { SignatureEventTarget } from './signature_event_target.ts';
import { throttle } from './throttle.ts';

export type { BasicPoint } from './point.ts';
export type { CurveSegmentData } from './bezier.ts';
export type { EraserPoint } from './eraser.ts';

export interface EraseOptions {
  /** Radius of the eraser in canvas logical coordinates. */
  radius: number;
}

export interface SignatureEvent {
  event: MouseEvent | TouchEvent | PointerEvent;
  type: string;
  x: number;
  y: number;
  pressure: number;
}

export interface FromDataOptions {
  clear?: boolean;
}

export interface FromDataUrlOptions {
  ratio?: number;
  width?: number;
  height?: number;
  xOffset?: number;
  yOffset?: number;
}

export interface ToSVGOptions {
  includeBackgroundColor?: boolean;
  includeDataUrl?: boolean;
}

export interface PointGroupOptions {
  dotSize: number;
  minWidth: number;
  maxWidth: number;
  penColor: string;
  velocityFilterWeight: number;
  /**
   * This is the globalCompositeOperation for the line.
   * *default: 'source-over'*
   * @see https://developer.mozilla.org/en-US/docs/Web/API/CanvasRenderingContext2D/globalCompositeOperation
   */
  compositeOperation: GlobalCompositeOperation;
}

export interface Options extends Partial<PointGroupOptions> {
  minDistance?: number;
  backgroundColor?: string;
  throttle?: number;
  canvasContextOptions?: CanvasRenderingContext2DSettings;
}

export interface PointGroup extends PointGroupOptions {
  points: BasicPoint[];
  /**
   * Stable identity of the original stroke. It survives erasing and is never
   * re-used for another stroke.
   */
  id?: string;
  /**
   * Vector spans that define the visible part of the stroke. Present once a
   * stroke has been affected by the vector eraser; absent for untouched
   * (legacy) data, which is still rendered from `points`.
   */
  curves?: CurveSegmentData[];
}

/** A public snapshot of one eraser gesture. */
export interface EraseGesture {
  /** Eraser path in the same logical coordinates as stroke points. */
  path: EraserPoint[];
  /** Eraser radius in logical canvas coordinates. */
  radius: number;
}

function clonePoint(point: BasicPoint): BasicPoint {
  return {
    x: point.x,
    y: point.y,
    pressure: point.pressure,
    time: point.time,
  };
}

function cloneCurve(curve: CurveSegmentData): CurveSegmentData {
  const clone: CurveSegmentData = {
    startPoint: { ...curve.startPoint },
    control1: { ...curve.control1 },
    control2: { ...curve.control2 },
    endPoint: { ...curve.endPoint },
    startWidth: curve.startWidth,
    endWidth: curve.endWidth,
  };
  if (curve.widthTStart !== undefined) clone.widthTStart = curve.widthTStart;
  if (curve.widthTEnd !== undefined) clone.widthTEnd = curve.widthTEnd;
  if (curve.widthBaseStart !== undefined)
    clone.widthBaseStart = curve.widthBaseStart;
  if (curve.widthBaseEnd !== undefined) clone.widthBaseEnd = curve.widthBaseEnd;
  if (curve.id !== undefined) clone.id = curve.id;
  if (curve.sourceId !== undefined) clone.sourceId = curve.sourceId;
  if (curve.sourceTStart !== undefined) clone.sourceTStart = curve.sourceTStart;
  if (curve.sourceTEnd !== undefined) clone.sourceTEnd = curve.sourceTEnd;
  if (curve.kind !== undefined) clone.kind = curve.kind;

  return clone;
}

/**
 * Deep-enough copy of a data snapshot for the undo/redo stacks. Curve spans are
 * immutable objects, so sharing them between snapshots is safe; points and the
 * group arrays are frozen by convention once they live in a snapshot.
 */
function cloneData(data: PointGroup[]): PointGroup[] {
  return data.map((group) => {
    const clone = { ...group, points: group.points.map(clonePoint) };
    if (group.curves) {
      clone.curves = group.curves.map(cloneCurve);
    }

    return clone;
  });
}

export default class SignaturePad extends SignatureEventTarget {
  // Public stuff
  public dotSize: number;
  public minWidth: number;
  public maxWidth: number;
  public penColor: string;
  public minDistance: number;
  public velocityFilterWeight: number;
  public compositeOperation: GlobalCompositeOperation;
  public backgroundColor: string;
  public throttle: number;
  public canvasContextOptions: CanvasRenderingContext2DSettings;

  // Private stuff
  /* tslint:disable: variable-name */
  private canvas: HTMLCanvasElement;
  private _ctx: CanvasRenderingContext2D;
  private _drawingStroke = false;
  private _isEmpty = true;
  private _dataUrl: string | undefined;
  private _dataUrlOptions: FromDataUrlOptions | undefined;
  private _lastPoints: Point[] = []; // Stores up to 4 most recent points; used to generate a new curve
  private _data: PointGroup[] = []; // Stores all points in groups (one group per line or dot)
  private _lastVelocity = 0;
  private _lastWidth = 0;
  private _strokeMoveUpdate: (event: SignatureEvent) => void;
  private _strokePointerId: number | undefined;
  private _nextStrokeId = 1;
  private _undoStack: PointGroup[][] = [];
  private _redoStack: PointGroup[][] = [];
  private _erasing = false;
  private _eraserPath: EraserPoint[] = [];
  private _eraserRadius = 0;
  private _eraserBaseline: PointGroup[] | undefined;
  private _eraserMode = false;
  private _eraserRadiusProperty = 10;
  /* tslint:enable: variable-name */

  constructor(canvas: HTMLCanvasElement, options: Options = {}) {
    super();
    this.canvas = canvas;
    // 0 is a valid weight (no velocity based thinning), so use `??` here too
    this.velocityFilterWeight = options.velocityFilterWeight ?? 0.7;
    this.minWidth = options.minWidth || 0.5;
    this.maxWidth = options.maxWidth || 2.5;

    // We need to handle 0 value, so use `??` instead of `||`
    this.throttle = options.throttle ?? 16; // in milliseconds
    this.minDistance = options.minDistance ?? 5; // in pixels
    this.dotSize = options.dotSize || 0;
    this.penColor = options.penColor || 'black';
    this.backgroundColor = options.backgroundColor || 'rgba(0,0,0,0)';
    this.compositeOperation = options.compositeOperation || 'source-over';
    this.canvasContextOptions = options.canvasContextOptions ?? {};

    this._strokeMoveUpdate = this.throttle
      ? throttle(SignaturePad.prototype._strokeUpdate, this.throttle)
      : SignaturePad.prototype._strokeUpdate;

    this._handleMouseDown = this._handleMouseDown.bind(this);
    this._handleMouseMove = this._handleMouseMove.bind(this);
    this._handleMouseUp = this._handleMouseUp.bind(this);
    this._handleTouchStart = this._handleTouchStart.bind(this);
    this._handleTouchMove = this._handleTouchMove.bind(this);
    this._handleTouchEnd = this._handleTouchEnd.bind(this);
    this._handlePointerDown = this._handlePointerDown.bind(this);
    this._handlePointerMove = this._handlePointerMove.bind(this);
    this._handlePointerUp = this._handlePointerUp.bind(this);
    this._handlePointerCancel = this._handlePointerCancel.bind(this);
    this._handleTouchCancel = this._handleTouchCancel.bind(this);

    this._ctx = canvas.getContext(
      '2d',
      this.canvasContextOptions,
    ) as CanvasRenderingContext2D;

    this.clear();

    // Enable mouse and touch event handlers
    this.on();
  }

  public clear(): void {
    const { _ctx: ctx, canvas } = this;

    // Clear canvas using background color
    ctx.fillStyle = this.backgroundColor;
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    ctx.fillRect(0, 0, canvas.width, canvas.height);

    this._data = [];
    this._reset(this._getPointGroupOptions());
    this._isEmpty = true;
    this._dataUrl = undefined;
    this._dataUrlOptions = undefined;
    this._undoStack = [];
    this._redoStack = [];
    this._erasing = false;
    this._eraserBaseline = undefined;
    this._eraserPath = [];
    // A stroke that is still in progress keeps its pointer id. Its pointerup
    // ends it. Forgetting the id here makes every later event be ignored while
    // `_drawingStroke` stays true, so the pad can never draw again.
    if (!this._drawingStroke) {
      this._strokePointerId = undefined;
    }
  }

  public redraw(): void {
    const data = this._data;
    const dataUrl = this._dataUrl;
    const dataUrlOptions = this._dataUrlOptions;
    const undoStack = this._undoStack;
    const redoStack = this._redoStack;
    const nextStrokeId = this._nextStrokeId;

    // Repaint purely from logical data. This is what a devicePixelRatio change
    // or a manual canvas resize needs: same vector content, same spans, same
    // undo/redo history.
    this._reset(this._getPointGroupOptions());
    this._data = data;
    this._dataUrl = dataUrl;
    this._dataUrlOptions = dataUrlOptions;
    this._undoStack = undoStack;
    this._redoStack = redoStack;
    this._nextStrokeId = nextStrokeId;
    this._redrawNow();
  }

  private _drawPointGroups(pointGroups: PointGroup[]): void {
    this._fromData(
      pointGroups,
      this._drawCurve.bind(this),
      this._drawDot.bind(this),
      this._drawLine.bind(this),
    );
  }

  public fromDataURL(
    dataUrl: string,
    options: FromDataUrlOptions = {},
  ): Promise<void> {
    return new Promise((resolve, reject) => {
      const image = new Image();
      const ratio = options.ratio || Math.max(window.devicePixelRatio || 1, 1);
      const width = options.width || this.canvas.width / ratio;
      const height = options.height || this.canvas.height / ratio;
      const xOffset = options.xOffset || 0;
      const yOffset = options.yOffset || 0;

      this._reset(this._getPointGroupOptions());

      image.onload = (): void => {
        this._ctx.drawImage(image, xOffset, yOffset, width, height);
        resolve();
      };
      image.onerror = (error): void => {
        reject(error);
      };
      image.crossOrigin = 'anonymous';
      image.src = dataUrl;

      this._isEmpty = false;
      this._dataUrl = dataUrl;
      this._dataUrlOptions = { ...options };
    });
  }

  public toDataURL(
    type: 'image/svg+xml',
    encoderOptions?: ToSVGOptions,
  ): string;
  public toDataURL(type?: string, encoderOptions?: number): string;
  public toDataURL(
    type = 'image/png',
    encoderOptions?: number | ToSVGOptions | undefined,
  ): string {
    switch (type) {
      case 'image/svg+xml':
        if (typeof encoderOptions !== 'object') {
          encoderOptions = undefined;
        }
        return `data:image/svg+xml;base64,${btoa(
          this.toSVG(encoderOptions as ToSVGOptions),
        )}`;
      default:
        if (typeof encoderOptions !== 'number') {
          encoderOptions = undefined;
        }
        return this.canvas.toDataURL(type, encoderOptions as number);
    }
  }

  public on(): void {
    // Disable panning/zooming when touching canvas element
    this.canvas.style.touchAction = 'none';
    (
      this.canvas.style as CSSStyleDeclaration & {
        msTouchAction: string | null;
      }
    ).msTouchAction = 'none';
    this.canvas.style.userSelect = 'none';
    // Safari does not support userSelect property without a prefix even as of iOS 26
    // https://caniuse.com/?search=user-select
    this.canvas.style.webkitUserSelect = 'none';

    const isIOS =
      /Macintosh/.test(navigator.userAgent) && 'ontouchstart' in document;

    // The "Scribble" feature of iOS intercepts point events. So that we can
    // lose some of them when tapping rapidly. Use touch events for iOS
    // platforms to prevent it. See
    // https://developer.apple.com/forums/thread/664108 for more information.
    if (window.PointerEvent && !isIOS) {
      this._handlePointerEvents();
    } else {
      this._handleMouseEvents();

      if ('ontouchstart' in window) {
        this._handleTouchEvents();
      }
    }
  }

  public off(): void {
    // Enable panning/zooming when touching canvas element
    this.canvas.style.touchAction = 'auto';
    (
      this.canvas.style as CSSStyleDeclaration & {
        msTouchAction: string | null;
      }
    ).msTouchAction = 'auto';
    this.canvas.style.userSelect = 'auto';
    this.canvas.style.webkitUserSelect = 'auto';

    this.canvas.removeEventListener('pointerdown', this._handlePointerDown);
    this.canvas.removeEventListener('mousedown', this._handleMouseDown);
    this.canvas.removeEventListener('touchstart', this._handleTouchStart);

    this._removeMoveUpEventListeners();
  }

  private _getListenerFunctions() {
    const canvasWindow =
      window.document === this.canvas.ownerDocument
        ? window
        : (this.canvas.ownerDocument.defaultView ?? this.canvas.ownerDocument);

    return {
      addEventListener: canvasWindow.addEventListener.bind(
        canvasWindow,
      ) as typeof window.addEventListener,
      removeEventListener: canvasWindow.removeEventListener.bind(
        canvasWindow,
      ) as typeof window.removeEventListener,
    };
  }

  private _removeMoveUpEventListeners(): void {
    const { removeEventListener } = this._getListenerFunctions();
    removeEventListener('pointermove', this._handlePointerMove);
    removeEventListener('pointerup', this._handlePointerUp);
    removeEventListener('pointercancel', this._handlePointerCancel);

    removeEventListener('mousemove', this._handleMouseMove);
    removeEventListener('mouseup', this._handleMouseUp);

    removeEventListener('touchmove', this._handleTouchMove);
    removeEventListener('touchend', this._handleTouchEnd);
    removeEventListener('touchcancel', this._handleTouchCancel);
  }

  public isEmpty(): boolean {
    return this._isEmpty;
  }

  /**
   * When true, pointer/mouse/touch gestures erase vector content instead of
   * drawing. Each gesture (down..up) is one undo step.
   */
  public get eraserMode(): boolean {
    return this._eraserMode;
  }

  public set eraserMode(value: boolean) {
    this._eraserMode = value;
  }

  /** Radius used by pointer-driven erase gestures (logical coordinates). */
  public get eraserRadius(): number {
    return this._eraserRadiusProperty;
  }

  public set eraserRadius(value: number) {
    this._eraserRadiusProperty = Math.max(0, Number(value));
  }

  private _eraserPointerBegin(event: SignatureEvent): void {
    this._addStrokeListeners(event);
    this.beginErase(this._eraserRadiusProperty);
    const point = this._createPoint(event.x, event.y, event.pressure);
    this.eraseTo(point.x, point.y);
    this.dispatchEvent(
      new CustomEvent('beginErase', { detail: event, cancelable: false }),
    );
  }

  private _eraserPointerUpdate(event: SignatureEvent): void {
    const point = this._createPoint(event.x, event.y, event.pressure);
    this.eraseTo(point.x, point.y);
  }

  private _eraserPointerEnd(): void {
    this._removeMoveUpEventListeners();
    const changed = this.endErase();
    this.dispatchEvent(
      new CustomEvent('endErase', { detail: { changed } }),
    );
  }

  private _eraseEnd(): void {
    this._strokePointerId = undefined;
    this._eraserPointerEnd();
  }

  public fromData(
    pointGroups: PointGroup[],
    { clear = true }: FromDataOptions = {},
  ): void {
    if (clear) {
      this.clear();
    }

    // Old payloads (and hand-written ones) may have no id or spans. Assign a
    // fresh stable id to every stroke; loaded vector spans keep their own ids.
    // Legacy point-only groups stay point-only and render through the original
    // points-based path.
    const groups = pointGroups.map((group) => {
      const copy: PointGroup = {
        ...group,
        points: group.points.map(clonePoint),
      };
      if (group.curves) {
        copy.curves = group.curves.map(cloneCurve);
      }
      if (typeof copy.id === 'string' && copy.id) {
        this._claimStrokeId(copy.id);
      } else {
        copy.id = this._allocateStrokeId();
      }

      return copy;
    });

    this._drawPointGroups(groups);

    if (clear) {
      // A plain fromData() replacement describes a whole new document: any
      // previous history and redo branch is dropped. The loaded state itself
      // is not an undo step; the first erase snapshot becomes one.
      this._data = groups;
      this._undoStack = [];
      this._redoStack = [];
    } else {
      this._data = this._data.concat(groups);
    }

    this._isEmpty = !this._hasVisibleContent();
  }

  public toData(): PointGroup[] {
    return this._data;
  }

  /** True when there is an eraser gesture or drawing snapshot to undo. */
  public canUndo(): boolean {
    return this._undoStack.length > 0;
  }

  /** True when an undone operation can be re-applied. */
  public canRedo(): boolean {
    return this._redoStack.length > 0;
  }

  /**
   * Restores the data state from before the most recent operation. One eraser
   * gesture (however many strokes it crossed) is a single operation.
   */
  public undo(): boolean {
    if (this._drawingStroke || this._erasing) {
      return false;
    }

    const previous = this._undoStack.pop();
    if (!previous) {
      return false;
    }

    this._redoStack.push(cloneData(this._data));
    this._restoreData(previous);

    return true;
  }

  /** Re-applies the most recently undone operation, keeping the same span ids. */
  public redo(): boolean {
    if (this._drawingStroke || this._erasing) {
      return false;
    }

    const next = this._redoStack.pop();
    if (!next) {
      return false;
    }

    this._undoStack.push(cloneData(this._data));
    this._restoreData(next);

    return true;
  }

  /** Total number of undoable operations. */
  public undoDepth(): number {
    return this._undoStack.length;
  }

  /** Total number of redoable operations. */
  public redoDepth(): number {
    return this._redoStack.length;
  }

  /**
   * Vector erase: removes the parts of every stroke inside the swept capsule
   * of `path` (logical canvas coordinates) with `radius`. Strokes are cut into
   * remaining subsegments; points are untouched. One call is one undo step.
   * Returns true when anything was actually removed.
   */
  public erase(path: EraserPoint[], options: EraseOptions): boolean {
    const radius = Math.max(0, Number(options.radius));
    if (
      path.length === 0 ||
      !Number.isFinite(radius) ||
      this._drawingStroke ||
      this._erasing
    ) {
      return false;
    }

    return this._applyErase(path, radius);
  }

  /** Erase a straight segment between two logical points. */
  public eraseLine(
    start: EraserPoint,
    end: EraserPoint,
    options: EraseOptions,
  ): boolean {
    return this.erase([start, end], options);
  }

  /**
   * Begins an interactive eraser gesture. Add path points with eraseTo(); the
   * whole gesture becomes one undo step on endErase().
   */
  public beginErase(radius: number): void {
    if (this._drawingStroke || this._erasing) {
      return;
    }
    this._erasing = true;
    this._eraserRadius = Math.max(0, Number(radius));
    this._eraserPath = [];
    this._eraserBaseline = cloneData(this._data);
  }

  /** Adds a point to the current eraser gesture, in logical coordinates. */
  public eraseTo(x: number, y: number): void {
    if (!this._erasing) {
      return;
    }

    const last = this._eraserPath[this._eraserPath.length - 1];
    if (last && last.x === x && last.y === y) {
      return;
    }
    this._eraserPath.push({ x, y });

    // Recompute from the pre-gesture state so the gesture stays a single
    // operation and piece identities remain stable while the pointer moves.
    const path = this._eraserPath;
    const radius = this._eraserRadius;
    const baseline = this._eraserBaseline;
    if (!baseline) {
      return;
    }
    this._data = cloneData(baseline);
    this._applyEraseWithoutHistory(path, radius);
    this._redrawNow();
  }

  /**
   * Ends the current eraser gesture. Returns true when anything was erased.
   * Exactly one undo step (if anything changed) is recorded.
   */
  public endErase(): boolean {
    if (!this._erasing) {
      return false;
    }

    this._erasing = false;
    const baseline = this._eraserBaseline;
    this._eraserBaseline = undefined;
    this._eraserPath = [];

    if (!baseline) {
      return false;
    }

    const changed = this._dataChangedFrom(baseline);
    if (changed) {
      this._undoStack.push(baseline);
      this._redoStack = [];
    } else {
      this._data = cloneData(baseline);
    }

    return changed;
  }

  private _dataChangedFrom(baseline: PointGroup[]): boolean {
    if (this._data.length !== baseline.length) {
      return true;
    }

    for (let i = 0; i < baseline.length; i += 1) {
      const before = baseline[i];
      const after = this._data[i];
      if (before.id !== after.id) {
        return true;
      }
      if (JSON.stringify(before.curves) !== JSON.stringify(after.curves)) {
        return true;
      }
    }

    return false;
  }

  private _applyErase(path: EraserPoint[], radius: number): boolean {
    const baseline = cloneData(this._data);
    this._applyEraseWithoutHistory(path, radius);

    if (this._dataChangedFrom(baseline)) {
      this._undoStack.push(baseline);
      this._redoStack = [];
      this._redrawNow();
      return true;
    }

    this._data = baseline;
    return false;
  }

  private _applyEraseWithoutHistory(
    path: EraserPoint[],
    radius: number,
  ): void {
    let changed = false;
    let nextId = 1;

    const nextData = this._data.map((group) => {
      const spans = this._spansForGroup(group);
      if (spans.length === 0) {
        return group;
      }

      const survivors: CurveSegmentData[] = [];
      let groupChanged = false;

      for (const span of spans) {
        if (span.kind === 'dot') {
          // Same centreline model as curves: the dot's centre is the ink point.
          const point = span.startPoint;
          if (distanceToEraserPath(point.x, point.y, path) <= radius) {
            groupChanged = true;
          } else {
            survivors.push(span);
          }
          continue;
        }

        // A single-piece cut over [0, 1] is not an intersection: the eraser
        // only touched the curve in a way that removes nothing.
        const curve = Bezier.fromData(span);
        const spanId = span.id ?? `${group.id}:${nextId}`;
        nextId += 1;
        const result = cutCurveByEraser(curve, path, radius);
        const erasedNothing =
          result.pieces.length === 1 &&
          result.pieces[0].t0 <= 0 &&
          result.pieces[0].t1 >= 1;

        if (!result.intersects || erasedNothing) {
          survivors.push(span);
          continue;
        }

        // `sourceT*` refers to the original span; scale a local t into it so a
        // second eraser pass on an already-cut piece stays correctly indexed.
        const sourceStart = span.sourceTStart ?? 0;
        const sourceEnd = span.sourceTEnd ?? 1;
        const sourceLength = sourceEnd - sourceStart;
        groupChanged = true;
        for (const piece of result.pieces) {
          const cut = curve.split(piece.t0, piece.t1);
          if (!cut) {
            continue;
          }
          const data = cut.toData();
          data.kind = span.kind ?? 'curve';
          data.id = spanId;
          data.sourceId = span.sourceId ?? spanId;
          data.sourceTStart = sourceStart + piece.t0 * sourceLength;
          data.sourceTEnd = sourceStart + piece.t1 * sourceLength;
          survivors.push(data);
        }
      }

      if (!groupChanged) {
        return group;
      }

      changed = true;
      return {
        ...group,
        curves: survivors,
      };
    });

    if (!changed) {
      return;
    }

    this._data = nextData;
    this._isEmpty = !this._hasVisibleContent();
  }

  private _spansForGroup(group: PointGroup): CurveSegmentData[] {
    if (group.curves) {
      return group.curves;
    }

    // Legacy data has no spans yet. Build them from the raw points exactly the
    // way the pad draws them, so old-data payloads can be cut too.
    return this._buildSpans(group);
  }

  private _buildSpans(group: PointGroup): CurveSegmentData[] {
    const options = this._getPointGroupOptions(group);
    const points = group.points.map(
      (point) => new Point(point.x, point.y, point.pressure, point.time),
    );
    const spans: CurveSegmentData[] = [];

    if (points.length > 2) {
      const lastPoints: Point[] = [];
      let lastVelocity = 0;
      let lastWidth = (options.minWidth + options.maxWidth) / 2;

      for (const point of points) {
        lastPoints.push(point);
        if (lastPoints.length > 2) {
          if (lastPoints.length === 3) {
            lastPoints.unshift(lastPoints[0]);
          }

          const velocity =
            options.velocityFilterWeight *
              lastPoints[2].velocityFrom(lastPoints[1]) +
            (1 - options.velocityFilterWeight) * lastVelocity;
          const newWidth = Math.max(
            options.maxWidth / (velocity + 1),
            options.minWidth,
          );
          const curve = Bezier.fromPoints(lastPoints, {
            start: lastWidth,
            end: newWidth,
          });
          const data = curve.toData();
          data.kind = 'curve';
          data.id = `${group.id}:${spans.length}`;
          spans.push(data);

          lastVelocity = velocity;
          lastWidth = newWidth;
          lastPoints.shift();
        }
      }
    } else if (points.length === 2) {
      const line = Bezier.fromData({
        startPoint: points[0],
        control1: points[0],
        control2: points[1],
        endPoint: points[1],
        startWidth: 0,
        endWidth: 0,
      });
      spans.push({
        ...line.toData(),
        kind: 'line',
        id: `${group.id}:line`,
      });
    } else if (points.length === 1) {
      spans.push({
        startPoint: { ...points[0] },
        control1: { ...points[0] },
        control2: { ...points[0] },
        endPoint: { ...points[0] },
        startWidth: 0,
        endWidth: 0,
        kind: 'dot',
        id: `${group.id}:dot`,
      });
    }

    return spans;
  }

  private _hasVisibleContent(): boolean {
    if (this._dataUrl) {
      return true;
    }

    return this._data.some(
      (group) => !group.curves || group.curves.length > 0,
    );
  }

  private _allocateStrokeId(): string {
    const id = `stroke-${this._nextStrokeId}`;
    this._nextStrokeId += 1;

    return id;
  }

  private _claimStrokeId(id: string): void {
    const match = /^stroke-(\d+)$/.exec(id);
    if (match) {
      this._nextStrokeId = Math.max(this._nextStrokeId, Number(match[1]) + 1);
    }
  }

  private _pushUndoSnapshot(): void {
    // Clone immediately: the live `_data` groups keep mutating during strokes.
    this._undoStack.push(cloneData(this._data));
    // Any new edit invalidates the old redo branch.
    this._redoStack = [];
  }

  private _restoreData(data: PointGroup[]): void {
    // Restore as a fresh clone so later edits cannot mutate the snapshot.
    this._data = cloneData(data);
    this._redrawNow();
  }

  private _redrawData(): void {
    const { _ctx: ctx, canvas } = this;
    ctx.fillStyle = this.backgroundColor;
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    ctx.fillRect(0, 0, canvas.width, canvas.height);

    if (this._dataUrl) {
      // The image is the background; vector strokes are painted on top of it.
      this._redrawDataUrlBackground(() => this._drawPointGroups(this._data));
    } else {
      this._drawPointGroups(this._data);
    }
  }

  private _redrawNow(): void {
    this._redrawData();
    this._isEmpty = !this._hasVisibleContent();
  }

  private _redrawDataUrlBackground(drawStrokes: () => void): void {
    const image = new Image();
    const options = this._dataUrlOptions ?? {};
    const ratio = options.ratio || Math.max(window.devicePixelRatio || 1, 1);
    const width = options.width || this.canvas.width / ratio;
    const height = options.height || this.canvas.height / ratio;
    image.onload = (): void => {
      this._ctx.drawImage(
        image,
        options.xOffset || 0,
        options.yOffset || 0,
        width,
        height,
      );
      drawStrokes();
    };
    image.onerror = (): void => {
      drawStrokes();
    };
    image.src = this._dataUrl as string;
  }

  private _isLeftButtonPressed(event: MouseEvent, only?: boolean): boolean {
    if (only) {
      return event.buttons === 1;
    }

    return (event.buttons & 1) === 1;
  }
  private _pointerEventToSignatureEvent(
    event: MouseEvent | PointerEvent,
  ): SignatureEvent {
    return {
      event: event,
      type: event.type,
      x: event.clientX,
      y: event.clientY,
      pressure: 'pressure' in event ? event.pressure : 0,
    };
  }

  private _touchEventToSignatureEvent(event: TouchEvent): SignatureEvent {
    const touch = event.changedTouches[0];
    return {
      event: event,
      type: event.type,
      x: touch.clientX,
      y: touch.clientY,
      pressure: touch.force,
    };
  }

  // Event handlers
  private _handleMouseDown(event: MouseEvent): void {
    if (!this._isLeftButtonPressed(event, true) || this._drawingStroke) {
      return;
    }
    if (this._eraserMode) {
      this._eraserPointerBegin(this._pointerEventToSignatureEvent(event));
      return;
    }
    this._strokeBegin(this._pointerEventToSignatureEvent(event));
  }

  private _handleMouseMove(event: MouseEvent): void {
    if (this._erasing) {
      if (!this._isLeftButtonPressed(event, true)) {
        this._eraserPointerEnd();
        return;
      }
      this._eraserPointerUpdate(this._pointerEventToSignatureEvent(event));
      return;
    }
    if (!this._isLeftButtonPressed(event, true) || !this._drawingStroke) {
      // Stop when not pressing primary button or pressing multiple buttons
      this._strokeEnd(this._pointerEventToSignatureEvent(event), false);
      return;
    }

    this._strokeMoveUpdate(this._pointerEventToSignatureEvent(event));
  }

  private _handleMouseUp(event: MouseEvent): void {
    if (this._isLeftButtonPressed(event)) {
      return;
    }

    if (this._erasing) {
      this._eraserPointerEnd();
      return;
    }
    this._strokeEnd(this._pointerEventToSignatureEvent(event));
  }

  private _handleTouchStart(event: TouchEvent): void {
    if (
      event.targetTouches.length !== 1 ||
      this._drawingStroke ||
      this._erasing
    ) {
      return;
    }

    // Prevent scrolling.
    if (event.cancelable) {
      event.preventDefault();
    }

    if (this._eraserMode) {
      this._eraserPointerBegin(this._touchEventToSignatureEvent(event));
      return;
    }

    this._strokeBegin(this._touchEventToSignatureEvent(event));
  }

  private _handleTouchMove(event: TouchEvent): void {
    if (event.targetTouches.length !== 1) {
      return;
    }

    // Prevent scrolling.
    if (event.cancelable) {
      event.preventDefault();
    }

    if (this._erasing) {
      this._eraserPointerUpdate(this._touchEventToSignatureEvent(event));
      return;
    }

    if (!this._drawingStroke) {
      this._strokeEnd(this._touchEventToSignatureEvent(event), false);
      return;
    }

    this._strokeMoveUpdate(this._touchEventToSignatureEvent(event));
  }

  private _handleTouchEnd(event: TouchEvent): void {
    if (event.targetTouches.length !== 0) {
      return;
    }

    if (event.cancelable) {
      event.preventDefault();
    }

    if (this._erasing) {
      this._eraserPointerEnd();
      return;
    }

    this._strokeEnd(this._touchEventToSignatureEvent(event));
  }

  private _handlePointerCancel(event: PointerEvent): void {
    if (!this._allowPointerId(event)) {
      return;
    }

    event.preventDefault();
    if (this._erasing) {
      this._eraseEnd();
      return;
    }
    this._strokeEnd(this._pointerEventToSignatureEvent(event), false);
  }

  private _handleTouchCancel(event: TouchEvent): void {
    if (event.cancelable) {
      event.preventDefault();
    }

    if (this._erasing) {
      this._eraserPointerEnd();
      return;
    }

    this._strokeEnd(this._touchEventToSignatureEvent(event), false);
  }

  private _getPointerId(event: PointerEvent) {
    return event.persistentDeviceId || event.pointerId;
  }

  private _allowPointerId(
    event: PointerEvent,
    allowUndefined = false,
  ): boolean {
    if (typeof this._strokePointerId === 'undefined') {
      return allowUndefined;
    }

    return this._getPointerId(event) === this._strokePointerId;
  }

  private _handlePointerDown(event: PointerEvent): void {
    if (
      this._drawingStroke ||
      this._erasing ||
      !this._isLeftButtonPressed(event) ||
      !this._allowPointerId(event, true)
    ) {
      return;
    }

    this._strokePointerId = this._getPointerId(event);

    event.preventDefault();

    if (this._eraserMode) {
      this._eraserPointerBegin(this._pointerEventToSignatureEvent(event));
      return;
    }

    this._strokeBegin(this._pointerEventToSignatureEvent(event));

    // A `beginStroke` listener cancelled the stroke. Forget the pointer id,
    // or every other pointer is ignored until `clear()` is called.
    if (!this._drawingStroke) {
      this._strokePointerId = undefined;
    }
  }

  private _handlePointerMove(event: PointerEvent): void {
    if (!this._allowPointerId(event)) {
      return;
    }
    if (this._erasing) {
      if (!this._isLeftButtonPressed(event, true)) {
        this._eraseEnd();
        return;
      }
      event.preventDefault();
      this._eraserPointerUpdate(this._pointerEventToSignatureEvent(event));
      return;
    }
    if (!this._isLeftButtonPressed(event, true) || !this._drawingStroke) {
      // Stop when primary button not pressed or multiple buttons pressed
      this._strokeEnd(this._pointerEventToSignatureEvent(event), false);
      return;
    }

    event.preventDefault();
    this._strokeMoveUpdate(this._pointerEventToSignatureEvent(event));
  }

  private _handlePointerUp(event: PointerEvent): void {
    if (this._isLeftButtonPressed(event) || !this._allowPointerId(event)) {
      return;
    }

    event.preventDefault();
    if (this._erasing) {
      this._eraseEnd();
      return;
    }
    this._strokeEnd(this._pointerEventToSignatureEvent(event));
  }

  private _getPointGroupOptions(group?: PointGroup): PointGroupOptions {
    return {
      penColor: group && 'penColor' in group ? group.penColor : this.penColor,
      dotSize: group && 'dotSize' in group ? group.dotSize : this.dotSize,
      minWidth: group && 'minWidth' in group ? group.minWidth : this.minWidth,
      maxWidth: group && 'maxWidth' in group ? group.maxWidth : this.maxWidth,
      velocityFilterWeight:
        group && 'velocityFilterWeight' in group
          ? group.velocityFilterWeight
          : this.velocityFilterWeight,
      compositeOperation:
        group && 'compositeOperation' in group
          ? group.compositeOperation
          : this.compositeOperation,
    };
  }

  // Private methods
  private _addStrokeListeners(event: SignatureEvent): void {
    const { addEventListener } = this._getListenerFunctions();
    switch (event.event.type) {
      case 'mousedown':
        addEventListener('mousemove', this._handleMouseMove, {
          passive: false,
        });
        addEventListener('mouseup', this._handleMouseUp, { passive: false });
        break;
      case 'touchstart':
        addEventListener('touchmove', this._handleTouchMove, {
          passive: false,
        });
        addEventListener('touchend', this._handleTouchEnd, { passive: false });
        addEventListener('touchcancel', this._handleTouchCancel, {
          passive: false,
        });
        break;
      case 'pointerdown':
        addEventListener('pointermove', this._handlePointerMove, {
          passive: false,
        });
        addEventListener('pointerup', this._handlePointerUp, {
          passive: false,
        });
        addEventListener('pointercancel', this._handlePointerCancel, {
          passive: false,
        });
        break;
      default:
      // do nothing
    }
  }

  private _strokeBegin(event: SignatureEvent): void {
    const cancelled = !this.dispatchEvent(
      new CustomEvent('beginStroke', { detail: event, cancelable: true }),
    );
    if (cancelled) {
      return;
    }

    this._addStrokeListeners(event);

    this._drawingStroke = true;

    const pointGroupOptions = this._getPointGroupOptions();

    // Snapshot before the new stroke is appended so one undo removes it whole,
    // including any redo branch that existed before this gesture.
    this._pushUndoSnapshot();

    const newPointGroup: PointGroup = {
      ...pointGroupOptions,
      points: [],
      id: this._allocateStrokeId(),
    };

    this._data.push(newPointGroup);
    this._reset(pointGroupOptions);
    this._strokeUpdate(event);
  }

  private _strokeUpdate(event: SignatureEvent): void {
    if (!this._drawingStroke) {
      return;
    }

    if (this._data.length === 0) {
      // This can happen if clear() was called while a signature is still in progress,
      // or if there is a race condition between start/update events.
      this._strokeBegin(event);
      return;
    }

    this.dispatchEvent(
      new CustomEvent('beforeUpdateStroke', { detail: event }),
    );

    const point = this._createPoint(event.x, event.y, event.pressure);
    const lastPointGroup = this._data[this._data.length - 1];
    const lastPoints = lastPointGroup.points;
    const lastPoint =
      lastPoints.length > 0 && lastPoints[lastPoints.length - 1];
    const isLastPointTooClose = lastPoint
      ? point.distanceTo(lastPoint) <= this.minDistance
      : false;
    const pointGroupOptions = this._getPointGroupOptions(lastPointGroup);

    // Skip this point if it's too close to the previous one
    if (!lastPoint || !(lastPoint && isLastPointTooClose)) {
      const curve = this._addPoint(point, pointGroupOptions);

      if (!lastPoint) {
        this._drawDot(point, pointGroupOptions);
      } else if (curve) {
        this._drawCurve(curve, pointGroupOptions);
      }

      lastPoints.push({
        time: point.time,
        x: point.x,
        y: point.y,
        pressure: point.pressure,
      });
    }

    this.dispatchEvent(new CustomEvent('afterUpdateStroke', { detail: event }));
  }

  private _strokeEnd(event: SignatureEvent, shouldUpdate = true): void {
    this._removeMoveUpEventListeners();

    if (!this._drawingStroke) {
      return;
    }

    if (shouldUpdate) {
      this._strokeUpdate(event);
    }

    this._drawingStroke = false;
    this._strokePointerId = undefined;
    this.dispatchEvent(new CustomEvent('endStroke', { detail: event }));
  }

  private _handlePointerEvents(): void {
    this._drawingStroke = false;
    this._strokePointerId = undefined;

    this.canvas.addEventListener('pointerdown', this._handlePointerDown, {
      passive: false,
    });
  }

  private _handleMouseEvents(): void {
    this._drawingStroke = false;

    this.canvas.addEventListener('mousedown', this._handleMouseDown, {
      passive: false,
    });
  }

  private _handleTouchEvents(): void {
    this.canvas.addEventListener('touchstart', this._handleTouchStart, {
      passive: false,
    });
  }

  // Called when a new line is started
  private _reset(options: PointGroupOptions): void {
    this._lastPoints = [];
    this._lastVelocity = 0;
    this._lastWidth = (options.minWidth + options.maxWidth) / 2;
    this._ctx.fillStyle = options.penColor;
    this._ctx.globalCompositeOperation = options.compositeOperation;
  }

  private _createPoint(x: number, y: number, pressure: number): Point {
    const rect = this.canvas.getBoundingClientRect();

    return new Point(
      x - rect.left,
      y - rect.top,
      pressure,
      new Date().getTime(),
    );
  }

  // Add point to _lastPoints array and generate a new curve if there are enough points (i.e. 3)
  private _addPoint(point: Point, options: PointGroupOptions): Bezier | null {
    const { _lastPoints } = this;

    _lastPoints.push(point);

    if (_lastPoints.length > 2) {
      // To reduce the initial lag make it work with 3 points
      // by copying the first point to the beginning.
      if (_lastPoints.length === 3) {
        _lastPoints.unshift(_lastPoints[0]);
      }

      // _points array will always have 4 points here.
      const widths = this._calculateCurveWidths(
        _lastPoints[1],
        _lastPoints[2],
        options,
      );
      const curve = Bezier.fromPoints(_lastPoints, widths);

      // Remove the first element from the list, so that there are no more than 4 points at any time.
      _lastPoints.shift();

      return curve;
    }

    return null;
  }

  private _calculateCurveWidths(
    startPoint: Point,
    endPoint: Point,
    options: PointGroupOptions,
  ): { start: number; end: number } {
    const velocity =
      options.velocityFilterWeight * endPoint.velocityFrom(startPoint) +
      (1 - options.velocityFilterWeight) * this._lastVelocity;

    const newWidth = this._strokeWidth(velocity, options);

    const widths = {
      end: newWidth,
      start: this._lastWidth,
    };

    this._lastVelocity = velocity;
    this._lastWidth = newWidth;

    return widths;
  }

  private _strokeWidth(velocity: number, options: PointGroupOptions): number {
    return Math.max(options.maxWidth / (velocity + 1), options.minWidth);
  }

  private _drawCurveSegment(x: number, y: number, width: number): void {
    const ctx = this._ctx;

    ctx.moveTo(x, y);
    ctx.arc(x, y, width, 0, 2 * Math.PI, false);
    this._isEmpty = false;
  }

  private _drawCurve(curve: Bezier, options: PointGroupOptions): void {
    const ctx = this._ctx;
    // '2' is just an arbitrary number here. If only length is used, then
    // there are gaps between curve segments :/
    const drawSteps = Math.ceil(curve.length()) * 2;

    ctx.beginPath();
    ctx.fillStyle = options.penColor;

    for (let i = 0; i < drawSteps; i += 1) {
      // Calculate the Bezier (x, y) coordinate for this step.
      const t = i / drawSteps;
      const point = curve.pointAt(t);
      // curve.widthAt() follows the original stroke's width relation, so a
      // remainder cut out by the eraser keeps its original taper.
      const width = Math.min(curve.widthAt(t), options.maxWidth);
      this._drawCurveSegment(point.x, point.y, width);
    }

    ctx.closePath();
    ctx.fill();
  }

  private _getDotSize(options: PointGroupOptions): number {
    return options.dotSize > 0
      ? options.dotSize
      : (options.minWidth + options.maxWidth) / 2;
  }

  private _drawDot(point: BasicPoint, options: PointGroupOptions): void {
    const ctx = this._ctx;
    const width = this._getDotSize(options);

    ctx.beginPath();
    this._drawCurveSegment(point.x, point.y, width);
    ctx.closePath();
    ctx.fillStyle = options.penColor;
    ctx.fill();
  }

  private _drawLine(
    startPoint: BasicPoint,
    endPoint: BasicPoint,
    options: PointGroupOptions,
  ): void {
    const ctx = this._ctx;

    ctx.save();
    ctx.beginPath();
    ctx.moveTo(startPoint.x, startPoint.y);
    ctx.lineTo(endPoint.x, endPoint.y);
    ctx.lineWidth = this._getDotSize(options) * 2;
    ctx.lineCap = 'round';
    ctx.strokeStyle = options.penColor;
    ctx.stroke();
    ctx.restore();

    this._isEmpty = false;
  }

  private _fromData(
    pointGroups: PointGroup[],
    drawCurve: SignaturePad['_drawCurve'],
    drawDot: SignaturePad['_drawDot'],
    drawLine: SignaturePad['_drawLine'],
  ): void {
    for (const group of pointGroups) {
      const pointGroupOptions = this._getPointGroupOptions(group);

      if (group.curves) {
        // Vector spans are the single source of truth once a stroke has been
        // touched by the eraser: only surviving pieces are drawn/exported.
        if (group.curves.length === 0) {
          continue;
        }

        this._reset(pointGroupOptions);
        for (const span of group.curves) {
          if (span.kind === 'line') {
            drawLine(
              toBasicPoint(span.startPoint),
              toBasicPoint(span.endPoint),
              pointGroupOptions,
            );
          } else if (span.kind === 'dot') {
            drawDot(toBasicPoint(span.startPoint), pointGroupOptions);
          } else {
            drawCurve(Bezier.fromData(span), pointGroupOptions);
          }
        }
        continue;
      }

      const { points } = group;

      if (points.length > 2) {
        for (let j = 0; j < points.length; j += 1) {
          const basicPoint = points[j];
          const point = new Point(
            basicPoint.x,
            basicPoint.y,
            basicPoint.pressure,
            basicPoint.time,
          );

          if (j === 0) {
            this._reset(pointGroupOptions);
          }

          const curve = this._addPoint(point, pointGroupOptions);

          if (curve) {
            drawCurve(curve, pointGroupOptions);
          }
        }
      } else if (points.length === 2) {
        this._reset(pointGroupOptions);

        drawLine(points[0], points[1], pointGroupOptions);
      } else if (points.length === 1) {
        this._reset(pointGroupOptions);

        drawDot(points[0], pointGroupOptions);
      }
    }
  }

  public toSVG({
    includeBackgroundColor = false,
    includeDataUrl = false,
  }: ToSVGOptions = {}): string {
    const pointGroups = this._data;
    const ratio = Math.max(window.devicePixelRatio || 1, 1);
    const minX = 0;
    const minY = 0;
    const maxX = this.canvas.width / ratio;
    const maxY = this.canvas.height / ratio;
    const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');

    svg.setAttribute('xmlns', 'http://www.w3.org/2000/svg');
    svg.setAttribute('xmlns:xlink', 'http://www.w3.org/1999/xlink');
    svg.setAttribute('viewBox', `${minX} ${minY} ${maxX} ${maxY}`);
    svg.setAttribute('width', maxX.toString());
    svg.setAttribute('height', maxY.toString());

    if (includeBackgroundColor && this.backgroundColor) {
      const rect = document.createElement('rect');
      rect.setAttribute('width', '100%');
      rect.setAttribute('height', '100%');
      rect.setAttribute('fill', this.backgroundColor);

      svg.appendChild(rect);
    }

    if (includeDataUrl && this._dataUrl) {
      const ratio =
        this._dataUrlOptions?.ratio ||
        Math.max(window.devicePixelRatio || 1, 1);
      const width = this._dataUrlOptions?.width || this.canvas.width / ratio;
      const height = this._dataUrlOptions?.height || this.canvas.height / ratio;
      const xOffset = this._dataUrlOptions?.xOffset || 0;
      const yOffset = this._dataUrlOptions?.yOffset || 0;

      const image = document.createElement('image');
      image.setAttribute('x', xOffset.toString());
      image.setAttribute('y', yOffset.toString());
      image.setAttribute('width', width.toString());
      image.setAttribute('height', height.toString());
      image.setAttribute('preserveAspectRatio', 'none');
      image.setAttribute('href', this._dataUrl);

      svg.appendChild(image);
    }

    this._fromData(
      pointGroups,

      (curve, { penColor }) => {
        const path = document.createElement('path');

        // Need to check curve for NaN values, these pop up when drawing
        // lines on the canvas that are not continuous. E.g. Sharp corners
        // or stopping mid-stroke and than continuing without lifting mouse.
        if (
          !isNaN(curve.control1.x) &&
          !isNaN(curve.control1.y) &&
          !isNaN(curve.control2.x) &&
          !isNaN(curve.control2.y)
        ) {
          const attr =
            `M ${curve.startPoint.x.toFixed(3)},${curve.startPoint.y.toFixed(
              3,
            )} ` +
            `C ${curve.control1.x.toFixed(3)},${curve.control1.y.toFixed(3)} ` +
            `${curve.control2.x.toFixed(3)},${curve.control2.y.toFixed(3)} ` +
            `${curve.endPoint.x.toFixed(3)},${curve.endPoint.y.toFixed(3)}`;
          path.setAttribute('d', attr);
          // widthAt(1) follows the original stroke's taper for cut pieces;
          // for an untouched curve it is exactly endWidth.
          path.setAttribute(
            'stroke-width',
            (curve.widthAt(1) * 2.25).toFixed(3),
          );
          path.setAttribute('stroke', penColor);
          path.setAttribute('fill', 'none');
          path.setAttribute('stroke-linecap', 'round');

          svg.appendChild(path);
        }
      },

      (point, { penColor, dotSize, minWidth, maxWidth }) => {
        const circle = document.createElement('circle');
        const size = dotSize > 0 ? dotSize : (minWidth + maxWidth) / 2;
        circle.setAttribute('r', size.toString());
        circle.setAttribute('cx', point.x.toString());
        circle.setAttribute('cy', point.y.toString());
        circle.setAttribute('fill', penColor);

        svg.appendChild(circle);
      },

      (startPoint, endPoint, options) => {
        const line = document.createElement('line');

        line.setAttribute('x1', startPoint.x.toString());
        line.setAttribute('y1', startPoint.y.toString());
        line.setAttribute('x2', endPoint.x.toString());
        line.setAttribute('y2', endPoint.y.toString());
        line.setAttribute('stroke', options.penColor);
        line.setAttribute(
          'stroke-width',
          (this._getDotSize(options) * 2).toString(),
        );
        line.setAttribute('stroke-linecap', 'round');

        svg.appendChild(line);
      },
    );

    return svg.outerHTML;
  }
}
