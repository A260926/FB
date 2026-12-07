'use strict';
/**
 * Allows to drag and zoom svg elements
 */
var wheel = require('wheel');
var animate = require('amator');
var eventify = require('ngraph.events');
var kinetic = require('./lib/kinetic.js');
var createTextSelectionInterceptor = require('./lib/makeTextSelectionInterceptor.js');
var domTextSelectionInterceptor = createTextSelectionInterceptor();
var fakeTextSelectorInterceptor = createTextSelectionInterceptor(true);
var Transform = require('./lib/transform.js');
var makeSvgController = require('./lib/makeSvgController.js');
var makeDomController = require('./lib/makeDomController.js');

var defaultZoomSpeed = 1;
var defaultDoubleTapZoomSpeed = 1.75;
var doubleTapSpeedInMS = 300;
var clickEventTimeInMS = 200;

module.exports = createPanZoom;

/**
 * Creates a new instance of panzoom, so that an object can be panned and zoomed
 *
 * @param {DOMElement} domElement where panzoom should be attached.
 * @param {Object} options that configure behavior.
 */
function createPanZoom(domElement, options) {
  options = options || {};

  // Opt-in affine camera mode. When false (default) every code path below keeps
  // the original translation + uniform scale behaviour exactly.
  var affine = options.affine === true;

  var panController = options.controller;

  if (!panController) {
    if (makeSvgController.canAttach(domElement)) {
      panController = makeSvgController(domElement, options);
    } else if (makeDomController.canAttach(domElement)) {
      panController = makeDomController(domElement, options);
    }
  }

  if (!panController) {
    throw new Error(
      'Cannot create panzoom for the current type of dom element'
    );
  }
  var owner = panController.getOwner();
  // The SVG controller exposes a screen CTM hook; the DOM controller does not.
  // Detected up front because the affine helpers below branch on it.
  var isSvgController = typeof panController.getScreenCTM === 'function';
  // just to avoid GC pressure, every time we do intermediate transform
  // we return this object. For internal use only. Never give it back to the consumer of this library
  var storedCTMResult = { x: 0, y: 0 };

  var isDirty = false;
  var transform = new Transform();
  if (affine) {
    // Absolute clockwise-positive angle in radians for the camera's own
    // T(x,y) S(scale) R(angle) similarity. The legacy model has no angle.
    transform.angle = 0;
  }

  // The SVG controller's initTransform absorbs the target's CTM into the
  // camera and removes the root viewBox. In affine mode the camera starts at
  // identity and all external parent/viewBox transforms are left untouched
  // and accounted for per operation instead.
  if (panController.initTransform && !affine) {
    panController.initTransform(transform);
  }

  var filterKey = typeof options.filterKey === 'function' ? options.filterKey : noop;
  // TODO: likely need to unite pinchSpeed with zoomSpeed
  var pinchSpeed = typeof options.pinchSpeed === 'number' ? options.pinchSpeed : 1;
  var bounds = options.bounds;
  var maxZoom = typeof options.maxZoom === 'number' ? options.maxZoom : Number.POSITIVE_INFINITY;
  var minZoom = typeof options.minZoom === 'number' ? options.minZoom : 0;

  var boundsPadding = typeof options.boundsPadding === 'number' ? options.boundsPadding : 0.05;
  var zoomDoubleClickSpeed = typeof options.zoomDoubleClickSpeed === 'number' ? options.zoomDoubleClickSpeed : defaultDoubleTapZoomSpeed;
  var beforeWheel = options.beforeWheel || noop;
  var beforeMouseDown = options.beforeMouseDown || noop;
  var speed = typeof options.zoomSpeed === 'number' ? options.zoomSpeed : defaultZoomSpeed;
  var transformOrigin = parseTransformOrigin(options.transformOrigin);
  var textSelection = options.enableTextSelection ? fakeTextSelectorInterceptor : domTextSelectionInterceptor;

  validateBounds(bounds);

  if (options.autocenter) {
    autocenter();
  }

  var frameAnimation;
  var lastTouchEndTime = 0;
  var lastTouchStartTime = 0;
  var pendingClickEventTimeout = 0;
  var lastMouseDownedEvent = null;
  var lastMouseDownTime = new Date();
  var lastSingleFingerOffset;
  var touchInProgress = false;

  // We only need to fire panstart when actual move happens
  var panstartFired = false;

  // cache mouse coordinates here
  var mouseX;
  var mouseY;

  // Where the first click has happened, so that we can differentiate
  // between pan and click
  var clickX;
  var clickY;

  var pinchZoomLength;

  var smoothScroll;
  if ('smoothScroll' in options && !options.smoothScroll) {
    // If user explicitly asked us not to use smooth scrolling, we obey
    smoothScroll = rigidScroll();
  } else {
    // otherwise we use forward smoothScroll settings to kinetic API
    // which makes scroll smoothing.
    smoothScroll = kinetic(getPoint, scroll, options.smoothScroll);
  }

  var moveByAnimation;
  var zoomToAnimation;

  var multiTouch;
  var paused = false;

  listenForEvents();

  var api = {
    dispose: dispose,
    moveBy: internalMoveBy,
    moveTo: moveTo,
    smoothMoveTo: smoothMoveTo, 
    centerOn: centerOn,
    zoomTo: publicZoomTo,
    zoomAbs: zoomAbs,
    smoothZoom: smoothZoom,
    smoothZoomAbs: smoothZoomAbs,
    showRectangle: showRectangle,
    rotateTo: rotateTo,

    pause: pause,
    resume: resume,
    isPaused: isPaused,

    getTransform: getTransformModel,

    getMinZoom: getMinZoom,
    setMinZoom: setMinZoom,

    getMaxZoom: getMaxZoom,
    setMaxZoom: setMaxZoom,

    getTransformOrigin: getTransformOrigin,
    setTransformOrigin: setTransformOrigin,

    getZoomSpeed: getZoomSpeed,
    setZoomSpeed: setZoomSpeed
  };

  eventify(api);
  
  var initialX = typeof options.initialX === 'number' ? options.initialX : transform.x;
  var initialY = typeof options.initialY === 'number' ? options.initialY : transform.y;
  var initialZoom = typeof options.initialZoom === 'number' ? options.initialZoom : transform.scale;

  if(initialX != transform.x || initialY != transform.y || initialZoom != transform.scale){
    zoomAbs(initialX, initialY, initialZoom);
  }

  return api;

  function pause() {
    releaseEvents();
    paused = true;
  }

  function resume() {
    if (paused) {
      listenForEvents();
      paused = false;
    }
  }

  function isPaused() {
    return paused;
  }

  function showRectangle(rect) {
    if (affine) return showRectangleAffine(rect);
    return showRectangleLegacy(rect);
  }

  function showRectangleLegacy(rect) {
    // TODO: this duplicates autocenter. I think autocenter should go.
    var clientRect = owner.getBoundingClientRect();
    var size = transformToScreen(clientRect.width, clientRect.height);

    var rectWidth = rect.right - rect.left;
    var rectHeight = rect.bottom - rect.top;
    if (!Number.isFinite(rectWidth) || !Number.isFinite(rectHeight)) {
      throw new Error('Invalid rectangle');
    }

    var dw = size.x / rectWidth;
    var dh = size.y / rectHeight;
    var scale = Math.min(dw, dh);
    transform.x = -(rect.left + rectWidth / 2) * scale + size.x / 2;
    transform.y = -(rect.top + rectHeight / 2) * scale + size.y / 2;
    transform.scale = scale;
  }

  // ---------------------------------------------------------------------------
  // Affine camera mode (opt-in via options.affine === true)
  //
  // The camera only owns the target node's own similarity
  //   M_cam = T(transform.x, transform.y) * S(transform.scale) * R(transform.angle)
  // with a positive angle meaning clockwise on screen (CSS/SVG matrix fields
  // a = s*cos, b = s*sin, c = -s*sin, d = s*cos).
  //
  // Everything outside the target (the DOM owner's CSS affine, ancestor
  // transforms and scrolling; the SVG parent <g>, viewBox and
  // preserveAspectRatio letterboxing) is treated as a fixed external affine
  // map E from camera-parent coordinates to client CSS pixels. E is sampled
  // fresh for every operation so changes between gestures are honoured.
  // ---------------------------------------------------------------------------

  // Plain 2D affine matrix: {a,b,c,d,e,f} with x' = a*x + c*y + e,
  // y' = b*x + d*y + f (same field order as DOMMatrix/SVGMatrix).
  function affineMatrixInverse(m) {
    var det = m.a * m.d - m.b * m.c;
    if (!Number.isFinite(det) || det === 0) return null;
    return {
      a: m.d / det,
      b: -m.b / det,
      c: -m.c / det,
      d: m.a / det,
      e: (m.c * m.f - m.d * m.e) / det,
      f: (m.b * m.e - m.a * m.f) / det
    };
  }

  function affineApply(m, x, y) {
    return { x: m.a * x + m.c * y + m.e, y: m.b * x + m.d * y + m.f };
  }

  // E: camera-parent local coordinates -> client CSS pixels.
  function getAffineExternalMatrix() {
    if (isSvgController) {
      // The camera transform lives on domElement (the target <g>); its parent
      // node's screen CTM is exactly the external chain (parent <g>, viewBox,
      // root svg placement, ancestor CSS transforms and scroll).
      var parentNode = domElement.parentNode;
      var ctm = parentNode && typeof parentNode.getScreenCTM === 'function'
        ? parentNode.getScreenCTM()
        : null;
      if (!ctm) return null;
      return { a: ctm.a, b: ctm.b, c: ctm.c, d: ctm.d, e: ctm.e, f: ctm.f };
    }

    // DOM controller: the camera parent is the owner itself. There is no
    // getScreenCTM on HTMLElement, so sample the owner's real rendered basis
    // with three zero-size probes (origin + two unit axes). This sees the
    // owner's own CSS affine, every ancestor transform and scrolling.
    var probes = [];
    var points = [[0, 0], [100, 0], [0, 100]];
    try {
      for (var i = 0; i < points.length; i++) {
        var probe = document.createElement('i');
        probe.setAttribute('data-panzoom-basis', String(i));
        probe.style.position = 'absolute';
        probe.style.left = points[i][0] + 'px';
        probe.style.top = points[i][1] + 'px';
        probe.style.width = '0';
        probe.style.height = '0';
        probe.style.margin = '0';
        probe.style.padding = '0';
        probe.style.border = '0';
        probe.style.pointerEvents = 'none';
        owner.appendChild(probe);
        probes.push(probe);
      }
      var a = probes[0].getBoundingClientRect();
      var b = probes[1].getBoundingClientRect();
      var c = probes[2].getBoundingClientRect();
      return {
        a: (b.left - a.left) / 100,
        b: (b.top - a.top) / 100,
        c: (c.left - a.left) / 100,
        d: (c.top - a.top) / 100,
        e: a.left,
        f: a.top
      };
    } finally {
      for (var j = 0; j < probes.length; j++) {
        if (probes[j].parentNode) probes[j].parentNode.removeChild(probes[j]);
      }
    }
  }

  // Client point -> camera-parent coordinates. Returns null when the external
  // mapping is missing or not invertible; event handlers ignore such input.
  function affineClientToParent(clientX, clientY) {
    var e = getAffineExternalMatrix();
    if (!e) return null;
    var inv = affineMatrixInverse(e);
    if (!inv) return null;
    return affineApply(inv, clientX, clientY);
  }

  function cancelCameraAnimations() {
    cancelZoomAnimation();
    if (moveByAnimation) {
      moveByAnimation.cancel();
      moveByAnimation = null;
    }
  }

  // rotateTo(x, y, angle): x/y follow the zoom interfaces' convention
  // (clientX/clientY minus owner.getBoundingClientRect().left/top, screen
  // axes). angle is the saved absolute angle in radians, positive clockwise.
  // The current scale is kept and the drawing point under (x, y) stays put.
  function rotateTo(x, y, angle) {
    if (!affine) {
      throw new Error('rotateTo is only supported with the affine: true option');
    }
    if (!Number.isFinite(x) || !Number.isFinite(y) || !Number.isFinite(angle)) {
      throw new TypeError('rotateTo requires finite numbers for x, y and angle');
    }

    var external = getAffineExternalMatrix();
    var externalInv = external && affineMatrixInverse(external);
    if (!externalInv) {
      throw new RangeError('Cannot rotate through a non-invertible external transform');
    }

    // Recover the real client point from the owner-relative convention.
    var ownerRect = owner.getBoundingClientRect();
    var pointerClient = { x: x + ownerRect.left, y: y + ownerRect.top };
    var pivotParent = affineApply(externalInv, pointerClient.x, pointerClient.y);

    // Current camera C(theta) = scale * R(theta); find the drawing point w0
    // currently under the pointer in camera-parent space:
    //   q = C(theta) * w0 + t  =>  w0 = C(theta)^-1 (q - t)
    var theta = typeof transform.angle === 'number' ? transform.angle : 0;
    var scale = transform.scale;
    var cosOld = Math.cos(theta);
    var sinOld = Math.sin(theta);
    var relX = pivotParent.x - transform.x;
    var relY = pivotParent.y - transform.y;
    var w0x = (cosOld * relX + sinOld * relY) / scale;
    var w0y = (-sinOld * relX + cosOld * relY) / scale;

    // Apply the absolute new angle with the same scale and solve the new
    // translation so that C(newAngle) * w0 + t' === pivotParent.
    var cosNew = Math.cos(angle);
    var sinNew = Math.sin(angle);
    var rotatedW0x = scale * (cosNew * w0x - sinNew * w0y);
    var rotatedW0y = scale * (sinNew * w0x + cosNew * w0y);
    var nextX = pivotParent.x - rotatedW0x;
    var nextY = pivotParent.y - rotatedW0y;

    // All validation and math succeeded: take over any running animations and
    // commit from the currently presented camera state.
    cancelCameraAnimations();
    smoothScroll.cancel();

    transform.angle = angle;
    transform.x = nextX;
    transform.y = nextY;

    makeDirty();
  }

  // Affine counterpart of zoomByRatio. (clientX, clientY) use the same
  // owner-relative screen-axis convention as zoomAbs. Rotation is preserved
  // and the drawing point under the pointer remains anchored.
  function affineZoomByRatio(clientX, clientY, ratio) {
    if (isNaN(clientX) || isNaN(clientY) || isNaN(ratio)) {
      throw new Error('zoom requires valid numbers');
    }

    var external = getAffineExternalMatrix();
    var externalInv = external && affineMatrixInverse(external);
    if (!externalInv) {
      // Events must ignore input when the external mapping is irreversible.
      return;
    }

    var nextScale = transform.scale * ratio;
    var effectiveRatio = ratio;
    if (nextScale < minZoom) {
      if (transform.scale === minZoom) return;
      effectiveRatio = minZoom / transform.scale;
    } else if (nextScale > maxZoom) {
      if (transform.scale === maxZoom) return;
      effectiveRatio = maxZoom / transform.scale;
    }
    if (!Number.isFinite(effectiveRatio) || effectiveRatio <= 0) return;

    var ownerRect = owner.getBoundingClientRect();
    var pivotParent = affineApply(
      externalInv,
      clientX + ownerRect.left,
      clientY + ownerRect.top
    );

    // With the angle fixed, C' = effectiveRatio * C, so the anchor solve is
    // t' = q - effectiveRatio * (q - t).
    transform.x = pivotParent.x - effectiveRatio * (pivotParent.x - transform.x);
    transform.y = pivotParent.y - effectiveRatio * (pivotParent.y - transform.y);
    transform.scale = transform.scale * effectiveRatio;

    triggerEvent('zoom');
    makeDirty();
  }

  function showRectangleAffine(rect) {
    if (!rect || typeof rect !== 'object') {
      throw new TypeError('showRectangle requires a rectangle with left/top/right/bottom');
    }
    var rectLeft = rect.left;
    var rectTop = rect.top;
    var rectRight = rect.right;
    var rectBottom = rect.bottom;
    var rectWidth = rectRight - rectLeft;
    var rectHeight = rectBottom - rectTop;
    if (![rectLeft, rectTop, rectRight, rectBottom, rectWidth, rectHeight].every(Number.isFinite) ||
        rectWidth <= 0 || rectHeight <= 0) {
      throw new TypeError('Rectangle width and height must be finite positive numbers');
    }

    // Reversibility of the external chain is a precondition checked before
    // any camera state changes.
    var external = getAffineExternalMatrix();
    var externalInv = external && affineMatrixInverse(external);
    if (!externalInv) {
      throw new RangeError('Cannot frame a rectangle through a non-invertible external transform');
    }

    var ownerRect = owner.getBoundingClientRect();
    var viewWidth;
    var viewHeight;
    var frameLinear; // A_F mapping camera-parent coords -> content-box coords
    var frameTranslation;

    if (isSvgController) {
      // The actual SVG content frame is the root svg's full client area; the
      // viewBox + preserveAspectRatio letterboxing is already inside E's
      // linear/translation chain. Shift E's translation to the owner's border
      // box origin so frame coordinates are CSS pixels inside the svg.
      viewWidth = ownerRect.width;
      viewHeight = ownerRect.height;
      frameLinear = { a: external.a, b: external.b, c: external.c, d: external.d };
      frameTranslation = { x: external.e - ownerRect.left, y: external.f - ownerRect.top };
    } else {
      // DOM: the borderless, paddingless owner is itself the camera parent,
      // so its layout content box (not the CSS-transformed AABB) is the
      // viewport frame. The owner's own CSS affine stays outside the fit.
      viewWidth = typeof owner.clientWidth === 'number' && owner.clientWidth > 0
        ? owner.clientWidth : ownerRect.width;
      viewHeight = typeof owner.clientHeight === 'number' && owner.clientHeight > 0
        ? owner.clientHeight : ownerRect.height;
      frameLinear = { a: 1, b: 0, c: 0, d: 1 };
      frameTranslation = { x: 0, y: 0 };
    }

    var angle = typeof transform.angle === 'number' ? transform.angle : 0;
    var cos = Math.cos(angle);
    var sin = Math.sin(angle);

    // H = A_F * R(angle): drawing coords -> viewport frame at camera scale 1.
    // Field order: H = matrix(ha, hb, hc, hd, ...).
    var ha = frameLinear.a * cos + frameLinear.c * sin;
    var hb = frameLinear.b * cos + frameLinear.d * sin;
    var hc = -frameLinear.a * sin + frameLinear.c * cos;
    var hd = -frameLinear.b * sin + frameLinear.d * cos;

    var corners = [
      [rectLeft, rectTop], [rectRight, rectTop],
      [rectRight, rectBottom], [rectLeft, rectBottom]
    ];
    var minX = Infinity, maxX = -Infinity, minY = Infinity, maxY = -Infinity;
    for (var i = 0; i < corners.length; i++) {
      var wx = corners[i][0], wy = corners[i][1];
      var fx = ha * wx + hc * wy;
      var fy = hb * wx + hd * wy;
      if (fx < minX) minX = fx;
      if (fx > maxX) maxX = fx;
      if (fy < minY) minY = fy;
      if (fy > maxY) maxY = fy;
    }
    var boxWidth = maxX - minX;
    var boxHeight = maxY - minY;
    if (!(boxWidth > 0) || !(boxHeight > 0)) {
      throw new RangeError('Rectangle projects to a degenerate box');
    }

    // Largest uniform camera scale that fits the rotated projected box,
    // capped by maxZoom.
    var fitScale = Math.min(viewWidth / boxWidth, viewHeight / boxHeight);
    var targetScale = Math.min(fitScale, maxZoom);
    if (targetScale < minZoom) {
      throw new RangeError('Rectangle cannot fit without going below minZoom');
    }

    // Center the projected AABB in the content frame. At the chosen scale the
    // drawing->frame linear map is targetScale * H; its linear-only AABB
    // center is computed below, then solved for the new camera translation.
    var sHa = targetScale * ha, sHc = targetScale * hc;
    var sHb = targetScale * hb, sHd = targetScale * hd;
    var pMinX = Infinity, pMaxX = -Infinity, pMinY = Infinity, pMaxY = -Infinity;
    for (var k = 0; k < corners.length; k++) {
      var cxw = corners[k][0], cyw = corners[k][1];
      var px = sHa * cxw + sHc * cyw;
      var py = sHb * cxw + sHd * cyw;
      if (px < pMinX) pMinX = px;
      if (px > pMaxX) pMaxX = px;
      if (py < pMinY) pMinY = py;
      if (py > pMaxY) pMaxY = py;
    }
    var projectedCenterX = (pMinX + pMaxX) / 2;
    var projectedCenterY = (pMinY + pMaxY) / 2;

    // Final frame center = projectedCenter + A_F * t + frameTranslation.
    var wantX = viewWidth / 2 - projectedCenterX - frameTranslation.x;
    var wantY = viewHeight / 2 - projectedCenterY - frameTranslation.y;
    var detF = frameLinear.a * frameLinear.d - frameLinear.c * frameLinear.b;
    var nextTx = (frameLinear.d * wantX - frameLinear.c * wantY) / detF;
    var nextTy = (-frameLinear.b * wantX + frameLinear.a * wantY) / detF;

    // Take over running smoothMoveTo/smoothZoom/smoothZoomAbs animations and
    // commit from the current camera (angle is preserved by design).
    cancelCameraAnimations();
    smoothScroll.cancel();

    transform.scale = targetScale;
    transform.x = nextTx;
    transform.y = nextTy;

    makeDirty();
  }


  function transformToScreen(x, y) {
    if (panController.getScreenCTM) {
      var parentCTM = panController.getScreenCTM();
      var parentScaleX = parentCTM.a;
      var parentScaleY = parentCTM.d;
      var parentOffsetX = parentCTM.e;
      var parentOffsetY = parentCTM.f;
      storedCTMResult.x = x * parentScaleX - parentOffsetX;
      storedCTMResult.y = y * parentScaleY - parentOffsetY;
    } else {
      storedCTMResult.x = x;
      storedCTMResult.y = y;
    }

    return storedCTMResult;
  }

  function autocenter() {
    var w; // width of the parent
    var h; // height of the parent
    var left = 0;
    var top = 0;
    var sceneBoundingBox = getBoundingBox();
    if (sceneBoundingBox) {
      // If we have bounding box - use it.
      left = sceneBoundingBox.left;
      top = sceneBoundingBox.top;
      w = sceneBoundingBox.right - sceneBoundingBox.left;
      h = sceneBoundingBox.bottom - sceneBoundingBox.top;
    } else {
      // otherwise just use whatever space we have
      var ownerRect = owner.getBoundingClientRect();
      w = ownerRect.width;
      h = ownerRect.height;
    }
    var bbox = panController.getBBox();
    if (bbox.width === 0 || bbox.height === 0) {
      // we probably do not have any elements in the SVG
      // just bail out;
      return;
    }
    var dh = h / bbox.height;
    var dw = w / bbox.width;
    var scale = Math.min(dw, dh);
    transform.x = -(bbox.left + bbox.width / 2) * scale + w / 2 + left;
    transform.y = -(bbox.top + bbox.height / 2) * scale + h / 2 + top;
    transform.scale = scale;
  }

  function getTransformModel() {
    // TODO: should this be read only?
    return transform;
  }

  function getMinZoom() {
    return minZoom;
  }

  function setMinZoom(newMinZoom) {
    minZoom = newMinZoom;
  }

  function getMaxZoom() {
    return maxZoom;
  }

  function setMaxZoom(newMaxZoom) {
    maxZoom = newMaxZoom;
  }

  function getTransformOrigin() {
    return transformOrigin;
  }

  function setTransformOrigin(newTransformOrigin) {
    transformOrigin = parseTransformOrigin(newTransformOrigin);
  }

  function getZoomSpeed() {
    return speed;
  }

  function setZoomSpeed(newSpeed) {
    if (!Number.isFinite(newSpeed)) {
      throw new Error('Zoom speed should be a number');
    }
    speed = newSpeed;
  }

  function getPoint() {
    return {
      x: transform.x,
      y: transform.y
    };
  }

  function moveTo(x, y) {
    transform.x = x;
    transform.y = y;

    keepTransformInsideBounds();

    triggerEvent('pan');
    makeDirty();
  }

  function moveBy(dx, dy) {
    moveTo(transform.x + dx, transform.y + dy);
  }

  function keepTransformInsideBounds() {
    var boundingBox = getBoundingBox();
    if (!boundingBox) return;

    var adjusted = false;
    var clientRect = getClientRect();

    var diff = boundingBox.left - clientRect.right;
    if (diff > 0) {
      transform.x += diff;
      adjusted = true;
    }
    // check the other side:
    diff = boundingBox.right - clientRect.left;
    if (diff < 0) {
      transform.x += diff;
      adjusted = true;
    }

    // y axis:
    diff = boundingBox.top - clientRect.bottom;
    if (diff > 0) {
      // we adjust transform, so that it matches exactly our bounding box:
      // transform.y = boundingBox.top - (boundingBox.height + boundingBox.y) * transform.scale =>
      // transform.y = boundingBox.top - (clientRect.bottom - transform.y) =>
      // transform.y = diff + transform.y =>
      transform.y += diff;
      adjusted = true;
    }

    diff = boundingBox.bottom - clientRect.top;
    if (diff < 0) {
      transform.y += diff;
      adjusted = true;
    }
    return adjusted;
  }

  /**
   * Returns bounding box that should be used to restrict scene movement.
   */
  function getBoundingBox() {
    if (!bounds) return; // client does not want to restrict movement

    if (typeof bounds === 'boolean') {
      // for boolean type we use parent container bounds
      var ownerRect = owner.getBoundingClientRect();
      var sceneWidth = ownerRect.width;
      var sceneHeight = ownerRect.height;

      return {
        left: sceneWidth * boundsPadding,
        top: sceneHeight * boundsPadding,
        right: sceneWidth * (1 - boundsPadding),
        bottom: sceneHeight * (1 - boundsPadding)
      };
    }

    return bounds;
  }

  function getClientRect() {
    var bbox = panController.getBBox();
    var leftTop = client(bbox.left, bbox.top);

    return {
      left: leftTop.x,
      top: leftTop.y,
      right: bbox.width * transform.scale + leftTop.x,
      bottom: bbox.height * transform.scale + leftTop.y
    };
  }

  function client(x, y) {
    return {
      x: x * transform.scale + transform.x,
      y: y * transform.scale + transform.y
    };
  }

  function makeDirty() {
    isDirty = true;
    frameAnimation = window.requestAnimationFrame(frame);
  }

  function zoomByRatio(clientX, clientY, ratio) {
    if (isNaN(clientX) || isNaN(clientY) || isNaN(ratio)) {
      throw new Error('zoom requires valid numbers');
    }

    var newScale = transform.scale * ratio;

    if (newScale < minZoom) {
      if (transform.scale === minZoom) return;

      ratio = minZoom / transform.scale;
    }
    if (newScale > maxZoom) {
      if (transform.scale === maxZoom) return;

      ratio = maxZoom / transform.scale;
    }

    var size = transformToScreen(clientX, clientY);

    transform.x = size.x - ratio * (size.x - transform.x);
    transform.y = size.y - ratio * (size.y - transform.y);

    // TODO: https://github.com/anvaka/panzoom/issues/112
    if (bounds && boundsPadding === 1 && minZoom === 1) {
      transform.scale *= ratio;
      keepTransformInsideBounds();
    } else {
      var transformAdjusted = keepTransformInsideBounds();
      if (!transformAdjusted) transform.scale *= ratio;
    }

    triggerEvent('zoom');

    makeDirty();
  }

  function zoomAbs(clientX, clientY, zoomLevel) {
    var ratio = zoomLevel / transform.scale;
    if (affine) return affineZoomByRatio(clientX, clientY, ratio);
    zoomByRatio(clientX, clientY, ratio);
  }

  function centerOn(ui) {
    var parent = ui.ownerSVGElement;
    if (!parent)
      throw new Error('ui element is required to be within the scene');

    // TODO: should i use controller's screen CTM?
    var clientRect = ui.getBoundingClientRect();
    var cx = clientRect.left + clientRect.width / 2;
    var cy = clientRect.top + clientRect.height / 2;

    var container = parent.getBoundingClientRect();
    var dx = container.width / 2 - cx;
    var dy = container.height / 2 - cy;

    internalMoveBy(dx, dy, true);
  }

  function smoothMoveTo(x, y){
    internalMoveBy(x - transform.x, y - transform.y, true);
  }

  function internalMoveBy(dx, dy, smooth) {
    if (!smooth) {
      return moveBy(dx, dy);
    }

    if (moveByAnimation) moveByAnimation.cancel();

    var from = { x: 0, y: 0 };
    var to = { x: dx, y: dy };
    var lastX = 0;
    var lastY = 0;

    moveByAnimation = animate(from, to, {
      step: function (v) {
        moveBy(v.x - lastX, v.y - lastY);

        lastX = v.x;
        lastY = v.y;
      }
    });
  }

  function scroll(x, y) {
    cancelZoomAnimation();
    moveTo(x, y);
  }

  function dispose() {
    releaseEvents();
  }

  function listenForEvents() {
    owner.addEventListener('mousedown', onMouseDown, { passive: false });
    owner.addEventListener('dblclick', onDoubleClick, { passive: false });
    owner.addEventListener('touchstart', onTouch, { passive: false });
    owner.addEventListener('keydown', onKeyDown, { passive: false });

    // Need to listen on the owner container, so that we are not limited
    // by the size of the scrollable domElement
    wheel.addWheelListener(owner, onMouseWheel, { passive: false });

    makeDirty();
  }

  function releaseEvents() {
    wheel.removeWheelListener(owner, onMouseWheel);
    owner.removeEventListener('mousedown', onMouseDown);
    owner.removeEventListener('keydown', onKeyDown);
    owner.removeEventListener('dblclick', onDoubleClick);
    owner.removeEventListener('touchstart', onTouch);

    if (frameAnimation) {
      window.cancelAnimationFrame(frameAnimation);
      frameAnimation = 0;
    }

    smoothScroll.cancel();

    releaseDocumentMouse();
    releaseTouches();
    textSelection.release();

    triggerPanEnd();
  }

  function frame() {
    if (isDirty) applyTransform();
  }

  function applyTransform() {
    isDirty = false;

    // TODO: Should I allow to cancel this?
    panController.applyTransform(transform);

    triggerEvent('transform');
    frameAnimation = 0;
  }

  function onKeyDown(e) {
    var x = 0,
      y = 0,
      z = 0;
    if (e.keyCode === 38) {
      y = 1; // up
    } else if (e.keyCode === 40) {
      y = -1; // down
    } else if (e.keyCode === 37) {
      x = 1; // left
    } else if (e.keyCode === 39) {
      x = -1; // right
    } else if (e.keyCode === 189 || e.keyCode === 109) {
      // DASH or SUBTRACT
      z = 1; // `-` -  zoom out
    } else if (e.keyCode === 187 || e.keyCode === 107) {
      // EQUAL SIGN or ADD
      z = -1; // `=` - zoom in (equal sign on US layout is under `+`)
    }

    if (filterKey(e, x, y, z)) {
      // They don't want us to handle the key: https://github.com/anvaka/panzoom/issues/45
      return;
    }

    if (x || y) {
      e.preventDefault();
      e.stopPropagation();

      var clientRect = owner.getBoundingClientRect();
      // movement speed should be the same in both X and Y direction:
      var offset = Math.min(clientRect.width, clientRect.height);
      var moveSpeedRatio = 0.05;
      var dx = offset * moveSpeedRatio * x;
      var dy = offset * moveSpeedRatio * y;

      // TODO: currently we do not animate this. It could be better to have animation
      internalMoveBy(dx, dy);
    }

    if (z) {
      var scaleMultiplier = getScaleMultiplier(z * 100);
      var offset = transformOrigin ? getTransformOriginOffset() : midPoint();
      publicZoomTo(offset.x, offset.y, scaleMultiplier);
    }
  }

  function midPoint() {
    var ownerRect = owner.getBoundingClientRect();
    return {
      x: ownerRect.width / 2,
      y: ownerRect.height / 2
    };
  }

  function onTouch(e) {
    // let them override the touch behavior
    beforeTouch(e);
    clearPendingClickEventTimeout();

    if (e.touches.length === 1) {
      return handleSingleFingerTouch(e, e.touches[0]);
    } else if (e.touches.length === 2) {
      // handleTouchMove() will care about pinch zoom.
      pinchZoomLength = getPinchZoomLength(e.touches[0], e.touches[1]);
      multiTouch = true;
      startTouchListenerIfNeeded();
    }
  }

  function beforeTouch(e) {
    // TODO: Need to unify this filtering names. E.g. use `beforeTouch`
    if (options.onTouch && !options.onTouch(e)) {
      // if they return `false` from onTouch, we don't want to stop
      // events propagation. Fixes https://github.com/anvaka/panzoom/issues/12
      return;
    }

    e.stopPropagation();
    e.preventDefault();
  }

  function beforeDoubleClick(e) {
    clearPendingClickEventTimeout();

    // TODO: Need to unify this filtering names. E.g. use `beforeDoubleClick``
    if (options.onDoubleClick && !options.onDoubleClick(e)) {
      // if they return `false` from onTouch, we don't want to stop
      // events propagation. Fixes https://github.com/anvaka/panzoom/issues/46
      return;
    }

    e.preventDefault();
    e.stopPropagation();
  }

  function handleSingleFingerTouch(e) {
    lastTouchStartTime = new Date();
    var touch = e.touches[0];
    var offset = getOffsetXY(touch);
    lastSingleFingerOffset = offset;
    if (affine) {
      var touchParent = affineClientToParent(touch.clientX, touch.clientY);
      mouseX = touchParent ? touchParent.x : 0;
      mouseY = touchParent ? touchParent.y : 0;
    } else {
      var point = transformToScreen(offset.x, offset.y);
      mouseX = point.x;
      mouseY = point.y;
    }
    clickX = mouseX;
    clickY = mouseY;

    smoothScroll.cancel();
    startTouchListenerIfNeeded();
  }

  function startTouchListenerIfNeeded() {
    if (touchInProgress) {
      // no need to do anything, as we already listen to events;
      return;
    }

    touchInProgress = true;
    document.addEventListener('touchmove', handleTouchMove);
    document.addEventListener('touchend', handleTouchEnd);
    document.addEventListener('touchcancel', handleTouchEnd);
  }

  function handleTouchMove(e) {
    if (e.touches.length === 1) {
      e.stopPropagation();
      var touch = e.touches[0];

      if (affine) {
        var affineTouchParent = affineClientToParent(touch.clientX, touch.clientY);
        if (!affineTouchParent) return; // irreversible external mapping: ignore
        var affineDx = affineTouchParent.x - mouseX;
        var affineDy = affineTouchParent.y - mouseY;

        if (affineDx !== 0 && affineDy !== 0) {
          triggerPanStart();
        }
        mouseX = affineTouchParent.x;
        mouseY = affineTouchParent.y;
        internalMoveBy(affineDx, affineDy);
        return;
      }

      var offset = getOffsetXY(touch);
      var point = transformToScreen(offset.x, offset.y);

      var dx = point.x - mouseX;
      var dy = point.y - mouseY;

      if (dx !== 0 && dy !== 0) {
        triggerPanStart();
      }
      mouseX = point.x;
      mouseY = point.y;
      internalMoveBy(dx, dy);
    } else if (e.touches.length === 2) {
      // it's a zoom, let's find direction
      multiTouch = true;
      var t1 = e.touches[0];
      var t2 = e.touches[1];
      var currentPinchLength = getPinchZoomLength(t1, t2);

      // since the zoom speed is always based on distance from 1, we need to apply
      // pinch speed only on that distance from 1:
      var scaleMultiplier =
        1 + (currentPinchLength / pinchZoomLength - 1) * pinchSpeed;

      var firstTouchPoint = getOffsetXY(t1);
      var secondTouchPoint = getOffsetXY(t2);
      mouseX = (firstTouchPoint.x + secondTouchPoint.x) / 2;
      mouseY = (firstTouchPoint.y + secondTouchPoint.y) / 2;
      if (transformOrigin) {
        var offset = getTransformOriginOffset();
        mouseX = offset.x;
        mouseY = offset.y;
      }

      publicZoomTo(mouseX, mouseY, scaleMultiplier);

      pinchZoomLength = currentPinchLength;
      e.stopPropagation();
      e.preventDefault();
    }
  }

  function clearPendingClickEventTimeout() {
    if (pendingClickEventTimeout) {
      clearTimeout(pendingClickEventTimeout);
      pendingClickEventTimeout = 0;
    }
  }

  function handlePotentialClickEvent(e) {
    // we could still be in the double tap mode, let's wait until double tap expires,
    // and then notify:
    if (!options.onClick) return;
    clearPendingClickEventTimeout();
    var dx = mouseX - clickX;
    var dy = mouseY - clickY;
    var l = Math.sqrt(dx * dx + dy * dy);
    if (l > 5) return; // probably they are panning, ignore it

    pendingClickEventTimeout = setTimeout(function() {
      pendingClickEventTimeout = 0;
      options.onClick(e);
    }, doubleTapSpeedInMS);
  }

  function handleTouchEnd(e) {
    clearPendingClickEventTimeout();
    if (e.touches.length > 0) {
      var offset = getOffsetXY(e.touches[0]);
      var point = transformToScreen(offset.x, offset.y);
      mouseX = point.x;
      mouseY = point.y;
    } else {
      var now = new Date();
      if (now - lastTouchEndTime < doubleTapSpeedInMS) {
        // They did a double tap here
        if (transformOrigin) {
          var offset = getTransformOriginOffset();
          smoothZoom(offset.x, offset.y, zoomDoubleClickSpeed);
        } else {
          // We want untransformed x/y here.
          smoothZoom(lastSingleFingerOffset.x, lastSingleFingerOffset.y, zoomDoubleClickSpeed);
        }
      } else if (now - lastTouchStartTime < clickEventTimeInMS) {
        handlePotentialClickEvent(e);
      }

      lastTouchEndTime = now;

      triggerPanEnd();
      releaseTouches();
    }
  }

  function getPinchZoomLength(finger1, finger2) {
    var dx = finger1.clientX - finger2.clientX;
    var dy = finger1.clientY - finger2.clientY;
    return Math.sqrt(dx * dx + dy * dy);
  }

  function onDoubleClick(e) {
    beforeDoubleClick(e);
    var offset = getOffsetXY(e);
    if (transformOrigin) {
      // TODO: looks like this is duplicated in the file.
      // Need to refactor
      offset = getTransformOriginOffset();
    }
    smoothZoom(offset.x, offset.y, zoomDoubleClickSpeed);
  }

  function onMouseDown(e) {
    clearPendingClickEventTimeout();

    // if client does not want to handle this event - just ignore the call
    if (beforeMouseDown(e)) return;

    lastMouseDownedEvent = e;
    lastMouseDownTime = new Date();

    if (touchInProgress) {
      // modern browsers will fire mousedown for touch events too
      // we do not want this: touch is handled separately.
      e.stopPropagation();
      return false;
    }
    // for IE, left click == 1
    // for Firefox, left click == 0
    var isLeftButton =
      (e.button === 1 && window.event !== null) || e.button === 0;
    if (!isLeftButton) return;

    smoothScroll.cancel();

    if (affine) {
      // Track the pointer in camera-parent coordinates so drag deltas are
      // converted through the outer affine and follow client displacement.
      var downParent = affineClientToParent(e.clientX, e.clientY);
      clickX = mouseX = downParent ? downParent.x : 0;
      clickY = mouseY = downParent ? downParent.y : 0;
    } else {
      var offset = getOffsetXY(e);
      var point = transformToScreen(offset.x, offset.y);
      clickX = mouseX = point.x;
      clickY = mouseY = point.y;
    }

    // We need to listen on document itself, since mouse can go outside of the
    // window, and we will loose it
    document.addEventListener('mousemove', onMouseMove);
    document.addEventListener('mouseup', onMouseUp);
    textSelection.capture(e.target || e.srcElement);

    return false;
  }

  function onMouseMove(e) {
    // no need to worry about mouse events when touch is happening
    if (touchInProgress) return;

    triggerPanStart();

    if (affine) {
      var moveParent = affineClientToParent(e.clientX, e.clientY);
      if (!moveParent) return; // irreversible external mapping: ignore input
      var affineDx = moveParent.x - mouseX;
      var affineDy = moveParent.y - mouseY;

      mouseX = moveParent.x;
      mouseY = moveParent.y;

      internalMoveBy(affineDx, affineDy);
      return;
    }

    var offset = getOffsetXY(e);
    var point = transformToScreen(offset.x, offset.y);
    var dx = point.x - mouseX;
    var dy = point.y - mouseY;

    mouseX = point.x;
    mouseY = point.y;

    internalMoveBy(dx, dy);
  }

  function onMouseUp() {
    var now = new Date();
    if (now - lastMouseDownTime < clickEventTimeInMS) handlePotentialClickEvent(lastMouseDownedEvent);
    textSelection.release();
    triggerPanEnd();
    releaseDocumentMouse();
  }

  function releaseDocumentMouse() {
    document.removeEventListener('mousemove', onMouseMove);
    document.removeEventListener('mouseup', onMouseUp);
    panstartFired = false;
  }

  function releaseTouches() {
    document.removeEventListener('touchmove', handleTouchMove);
    document.removeEventListener('touchend', handleTouchEnd);
    document.removeEventListener('touchcancel', handleTouchEnd);
    panstartFired = false;
    multiTouch = false;
    touchInProgress = false;
  }

  function onMouseWheel(e) {
    // if client does not want to handle this event - just ignore the call
    if (beforeWheel(e)) return;

    smoothScroll.cancel();

    var delta = e.deltaY;
    if (e.deltaMode > 0) delta *= 100;

    var scaleMultiplier = getScaleMultiplier(delta);

    if (scaleMultiplier !== 1) {
      var offset = transformOrigin
        ? getTransformOriginOffset()
        : getOffsetXY(e);
      publicZoomTo(offset.x, offset.y, scaleMultiplier);
      e.preventDefault();
    }
  }

  function getOffsetXY(e) {
    var offsetX, offsetY;
    // I tried using e.offsetX, but that gives wrong results for svg, when user clicks on a path.
    var ownerRect = owner.getBoundingClientRect();
    offsetX = e.clientX - ownerRect.left;
    offsetY = e.clientY - ownerRect.top;

    return { x: offsetX, y: offsetY };
  }

  function smoothZoom(clientX, clientY, scaleMultiplier) {
    var fromValue = transform.scale;
    var from = { scale: fromValue };
    var to = { scale: scaleMultiplier * fromValue };

    smoothScroll.cancel();
    cancelZoomAnimation();

    zoomToAnimation = animate(from, to, {
      step: function (v) {
        zoomAbs(clientX, clientY, v.scale);
      },
      done: triggerZoomEnd
    });
  }

  function smoothZoomAbs(clientX, clientY, toScaleValue) {
    var fromValue = transform.scale;
    var from = { scale: fromValue };
    var to = { scale: toScaleValue };

    smoothScroll.cancel();
    cancelZoomAnimation();

    zoomToAnimation = animate(from, to, {
      step: function (v) {
        zoomAbs(clientX, clientY, v.scale);
      },
      done: triggerZoomEnd
    });
  }

  function getTransformOriginOffset() {
    var ownerRect = owner.getBoundingClientRect();
    return {
      x: ownerRect.width * transformOrigin.x,
      y: ownerRect.height * transformOrigin.y
    };
  }

  function publicZoomTo(clientX, clientY, scaleMultiplier) {
    smoothScroll.cancel();
    cancelZoomAnimation();
    if (affine) return affineZoomByRatio(clientX, clientY, scaleMultiplier);
    return zoomByRatio(clientX, clientY, scaleMultiplier);
  }

  function cancelZoomAnimation() {
    if (zoomToAnimation) {
      zoomToAnimation.cancel();
      zoomToAnimation = null;
    }
  }

  function getScaleMultiplier(delta) {
    var sign = Math.sign(delta);
    var deltaAdjustedSpeed = Math.min(0.25, Math.abs(speed * delta / 128));
    return 1 - sign * deltaAdjustedSpeed;
  }

  function triggerPanStart() {
    if (!panstartFired) {
      triggerEvent('panstart');
      panstartFired = true;
      smoothScroll.start();
    }
  }

  function triggerPanEnd() {
    if (panstartFired) {
      // we should never run smooth scrolling if it was multiTouch (pinch zoom animation):
      if (!multiTouch) smoothScroll.stop();
      triggerEvent('panend');
    }
  }

  function triggerZoomEnd() {
    triggerEvent('zoomend');
  }

  function triggerEvent(name) {
    api.fire(name, api);
  }
}

function parseTransformOrigin(options) {
  if (!options) return;
  if (typeof options === 'object') {
    if (!isNumber(options.x) || !isNumber(options.y))
      failTransformOrigin(options);
    return options;
  }

  failTransformOrigin();
}

function failTransformOrigin(options) {
  console.error(options);
  throw new Error(
    [
      'Cannot parse transform origin.',
      'Some good examples:',
      '  "center center" can be achieved with {x: 0.5, y: 0.5}',
      '  "top center" can be achieved with {x: 0.5, y: 0}',
      '  "bottom right" can be achieved with {x: 1, y: 1}'
    ].join('\n')
  );
}

function noop() { }

function validateBounds(bounds) {
  var boundsType = typeof bounds;
  if (boundsType === 'undefined' || boundsType === 'boolean') return; // this is okay
  // otherwise need to be more thorough:
  var validBounds =
    isNumber(bounds.left) &&
    isNumber(bounds.top) &&
    isNumber(bounds.bottom) &&
    isNumber(bounds.right);

  if (!validBounds)
    throw new Error(
      'Bounds object is not valid. It can be: ' +
      'undefined, boolean (true|false) or an object {left, top, right, bottom}'
    );
}

function isNumber(x) {
  return Number.isFinite(x);
}

// IE 11 does not support isNaN:
function isNaN(value) {
  if (Number.isNaN) {
    return Number.isNaN(value);
  }

  return value !== value;
}

function rigidScroll() {
  return {
    start: noop,
    stop: noop,
    cancel: noop
  };
}

function autoRun() {
  if (typeof document === 'undefined') return;

  var scripts = document.getElementsByTagName('script');
  if (!scripts) return;
  var panzoomScript;

  for (var i = 0; i < scripts.length; ++i) {
    var x = scripts[i];
    if (x.src && x.src.match(/\bpanzoom(\.min)?\.js/)) {
      panzoomScript = x;
      break;
    }
  }

  if (!panzoomScript) return;

  var query = panzoomScript.getAttribute('query');
  if (!query) return;

  var globalName = panzoomScript.getAttribute('name') || 'pz';
  var started = Date.now();

  tryAttach();

  function tryAttach() {
    var el = document.querySelector(query);
    if (!el) {
      var now = Date.now();
      var elapsed = now - started;
      if (elapsed < 2000) {
        // Let's wait a bit
        setTimeout(tryAttach, 100);
        return;
      }
      // If we don't attach within 2 seconds to the target element, consider it a failure
      console.error('Cannot find the panzoom element', globalName);
      return;
    }
    var options = collectOptions(panzoomScript);
    console.log(options);
    window[globalName] = createPanZoom(el, options);
  }

  function collectOptions(script) {
    var attrs = script.attributes;
    var options = {};
    for (var j = 0; j < attrs.length; ++j) {
      var attr = attrs[j];
      var nameValue = getPanzoomAttributeNameValue(attr);
      if (nameValue) {
        options[nameValue.name] = nameValue.value;
      }
    }

    return options;
  }

  function getPanzoomAttributeNameValue(attr) {
    if (!attr.name) return;
    var isPanZoomAttribute =
      attr.name[0] === 'p' && attr.name[1] === 'z' && attr.name[2] === '-';

    if (!isPanZoomAttribute) return;

    var name = attr.name.substr(3);
    var value = JSON.parse(attr.value);
    return { name: name, value: value };
  }
}

autoRun();
	