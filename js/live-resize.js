// live resize
( function( window, factory ) {
  // universal module definition
  if ( typeof module == 'object' && module.exports ) {
    // CommonJS
    module.exports = factory(
        require('./core'),
    );
  } else {
    // browser global
    factory(
        window.Flickity,
    );
  }

}( typeof window != 'undefined' ? window : this,
    function factory( Flickity ) {

// ----- defaults ----- //

Object.assign( Flickity.defaults, {
  // re-measure & re-layout while dragging or inertia sliding
  liveResize: false,
} );

let proto = Flickity.prototype;

/**
 * resize without stopping an in-progress drag or inertia animation.
 * re-measures container and cells, updates groups, track and controls,
 * while keeping the visible content anchored to the same screen point.
 */
proto.liveResize = function() {
  if ( !this.isActive ) return;

  // snapshot the motion anchor and the current first selected cell before
  // geometry is re-measured (positionCells re-assigns the selected slide)
  let anchor = this._getLiveResizeAnchor();
  let prevSelectedElement = this.selectedElements && this.selectedElements[0];
  // measure container, cells, slides and wrap cells
  this.getSize();
  this.positionCells();
  this._updateWrapShiftCells();
  this.setGallerySize();
  this.emitEvent('resize');
  // keep the original first selected cell inside the selected slide
  this._syncLiveResizeSelection( prevSelectedElement );
  // translate the anchor into the new geometry, keeping motion continuous
  this._applyLiveResizeAnchor( anchor );
};

// ----- pointer geometry ----- //

// viewport-relative screen x of the active pointer
proto._getViewportPointerX = function() {
  let pointer = this.pointerDownPointer;
  if ( !pointer ) return 0;

  let rect = this.viewport.getBoundingClientRect();
  let viewportLeft = rect ? rect.left : 0;
  return pointer.pageX - viewportLeft + ( window.pageXOffset || 0 );
};

// current pointer screen x, down position plus the cumulative drag vector
proto._getCurrentPointerScreenX = function() {
  let screenX = this._getViewportPointerX();
  if ( this.dragMoveVector ) screenX += this.dragMoveVector.x;
  return screenX;
};

// rendered pixel transform of the slider
proto._getSliderPixelX = function() {
  let x = this.x + this.cursorPosition;
  return this.options.rightToLeft ? -x : x;
};

// rendered pixel offset of a cell at logical position R
// percentPosition scaling cancels out, leaving the same pixels as R
proto._getCellRenderPixelX = function( R ) {
  return R * ( this.options.rightToLeft ? -1 : 1 );
};

/**
 * screen position of a rendered cell point.
 * LTR anchors slider & cells on their left edge; RTL anchors on the right.
 * @param {Flickity.Cell} cell
 * @param {Number} ratio - fractional point inside the cell, 0..1
 * @param {Number} R - logical render position, incl. wrap shift
 * @returns {Number} screenX
 */
proto._getCellScreenX = function( cell, ratio, R = cell.x ) {
  let sliderPixel = this._getSliderPixelX();
  let cellPixel = this._getCellRenderPixelX( R );
  return this.options.rightToLeft ?
    this.size.innerWidth + sliderPixel + cellPixel - ( 1 - ratio ) * cell.size.width :
    sliderPixel + cellPixel + ratio * cell.size.width;
};

/**
 * fractional position of a screen point inside a rendered cell copy
 * @param {Flickity.Cell} cell
 * @param {Number} screenX
 * @param {Number} R - logical render position, incl. wrap shift
 * @returns {Number} ratio
 */
proto._getCellRatioAtScreen = function( cell, screenX, R = cell.x ) {
  let sliderPixel = this._getSliderPixelX();
  let cellPixel = this._getCellRenderPixelX( R );
  return this.options.rightToLeft ?
    1 - ( this.size.innerWidth + sliderPixel + cellPixel - screenX ) / cell.size.width :
    ( screenX - sliderPixel - cellPixel ) / cell.size.width;
};

/**
 * find a rendered cell copy under a screen point, including wrap copies
 * @param {Number} screenX
 * @returns {Object} { cell, ratio, shift }
 */
proto._getLiveResizeCellAtScreen = function( screenX ) {
  let shifts = this.isWrapping ? [ -1, 0, 1 ] : [ 0 ];
  for ( let cell of this.cells ) {
    for ( let shift of shifts ) {
      let renderX = cell.x + shift * this.slideableWidth;
      let ratio = this._getCellRatioAtScreen( cell, screenX, renderX );
      if ( ratio >= -1e-6 && ratio <= 1 + 1e-6 ) {
        return {
          cell,
          ratio: Math.max( 0, Math.min( 1, ratio ) ),
          shift,
        };
      }
    }
  }
};

// ----- drag anchor ----- //

// capture the cell hit by pointerdown and the grab ratio inside it
proto._captureDragStartAnchor = function() {
  if ( !this.options.liveResize ) return;

  let screenX = this._getViewportPointerX();
  let hit = this._getLiveResizeCellAtScreen( screenX );
  if ( !hit ) return;

  this.dragMoveCell = hit.cell;
  this.dragMoveCellShift = hit.shift;
  this.dragStartRatio = hit.ratio;
};

/**
 * choose the wrap copy of the original grabbed cell that is visible
 * at the given screen point, so crossing first/last keeps the same copy
 * @param {Number} screenX
 * @returns {Object} { cell, ratio, shift, screenX }
 */
proto._getDragLiveResizeAnchor = function( screenX ) {
  let cell = this.dragMoveCell;
  let ratio = this.dragStartRatio;
  if ( !cell ) return;

  let shifts = this.isWrapping ? [ -1, 0, 1 ] : [ 0 ];
  let best;
  for ( let shift of shifts ) {
    let renderX = cell.x + shift * this.slideableWidth;
    let pointScreen = this._getCellScreenX( cell, ratio, renderX );
    let distance = Math.abs( pointScreen - screenX );
    if ( !best || distance < best.distance ) {
      best = { distance, shift };
    }
  }
  return {
    cell,
    ratio,
    shift: best.shift,
    screenX,
  };
};

proto._getLiveResizeAnchor = function() {
  let anchor = {
    isDragging: this.isDragging,
  };

  if ( this.isDragging ) {
    // grab point: original cell & ratio from pointerdown, at the live pointer
    let screenX = this._getCurrentPointerScreenX();
    let dragAnchor = this._getDragLiveResizeAnchor( screenX );
    if ( dragAnchor ) Object.assign( anchor, dragAnchor );
  } else if ( this.isAnimating ) {
    // inertia: point under the pre-resize viewport center
    let screenX = this.size.innerWidth / 2;
    let hit = this._getLiveResizeCellAtScreen( screenX );
    if ( hit ) Object.assign( anchor, hit, { screenX } );
  }

  return anchor;
};

proto._applyLiveResizeAnchor = function( anchor ) {
  if ( anchor.cell ) {
    let { cell, ratio, screenX, shift } = anchor;
    let R = cell.x + ( this.isWrapping ? shift * this.slideableWidth : 0 );
    // invert _getCellScreenX so the content point stays at screenX
    this.x = this.options.rightToLeft ?
      this.size.innerWidth - screenX - R - ( 1 - ratio ) * cell.size.width -
        this.cursorPosition :
      screenX - this.cursorPosition - R - ratio * cell.size.width;
  }
  // velocity is intentionally untouched, inertia keeps its pixel speed
  if ( anchor.isDragging ) this._syncLiveResizeDrag();
  // render immediately; the running animation loop continues on its own
  this.positionSlider();
};

/**
 * rebase the drag origin so a repeated, identical cumulative displacement
 * resolves to the anchored position instead of snapping back
 */
proto._syncLiveResizeDrag = function() {
  if ( !this.dragMoveVector ) return;

  let moveX = this.dragMoveVector.x;
  let direction = this.options.rightToLeft ? -1 : 1;

  if ( this.isWrapping ) {
    // no slow drag while wrapping; match the modulo used by _getDragX
    let modMoveX = moveX % this.slideableWidth;
    this.dragStartPosition = this.x - modMoveX * direction;
  } else {
    // invert the slow-drag spring, choosing the branch that reproduces this.x
    let originBound = -this.slides[0].target;
    let endBound = -this.getLastSlide().target;
    let candidates = [
      this.x - moveX * direction,
      2 * this.x - originBound - moveX * direction,
      2 * this.x - endBound - moveX * direction,
    ];
    let match = candidates.find( ( start ) => {
      this.dragStartPosition = start;
      return Math.abs( this._getDragX( this.dragMoveVector ) - this.x ) < 1e-9;
    } );
    this.dragStartPosition = match === undefined ? candidates[0] : match;
  }
  // hold the current drag position; no jump on the next dragMove
  this.dragX = this.x;
};

// ----- selection ----- //

proto._syncLiveResizeSelection = function( prevSelectedElement ) {
  if ( !this.slides.length ) return;

  let prevIndex = this.selectedIndex;
  // keep the first cell of the previous selected slide selected
  let newIndex = prevSelectedElement ?
    this.getCellSlideIndex( this.getCell( prevSelectedElement ) ) : -1;
  if ( !this.slides[ newIndex ] ) {
    newIndex = Math.min( prevIndex, this.slides.length - 1 );
  }
  newIndex = Math.max( 0, newIndex );

  this.selectedIndex = newIndex;
  this.updateSelectedSlide();
  // select keeps dots and buttons in sync
  this.dispatchEvent( 'select', null, [ newIndex ] );
  // change only fires when regrouping moved the logical slide index
  if ( newIndex !== prevIndex ) {
    this.dispatchEvent( 'change', null, [ newIndex ] );
  }
};

// -----  ----- //

return Flickity;

} ) );
