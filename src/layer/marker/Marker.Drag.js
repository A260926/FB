import {Handler} from '../../core/Handler.js';
import * as DomEvent from '../../dom/DomEvent.js';
import * as DomUtil from '../../dom/DomUtil.js';
import {Draggable} from '../../dom/Draggable.js';
import {Point} from '../../geometry/Point.js';

/** @import {DragEndEvent, DragStartEvent, LeafletEvent, MarkerMoveEvent} from '../../types.js' */
/** @import {LatLng} from '../../geo/LatLng.js' */
/** @import {Marker} from './Marker.js' */

/** @type {Record<string, [number, number]>} */
const arrows = {ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1]};

// Used internally by Marker to make the markers draggable.
export class MarkerDrag extends Handler {
	static initHooks = true;

	/** @param {Marker} marker */
	constructor(marker) {
		super(marker._map);
		this._marker = marker;
		this.callInitHooks();
	}

	addHooks() {
		const icon = /** @type {HTMLElement} */ (this._marker._icon);

		if (!this._draggable) {
			/** @type {Draggable} */
			this._draggable = new Draggable(icon);
		}

		this._wireDraggable(this._draggable);
		this._draggable.enable();

		DomEvent.on(icon, 'keydown keyup blur', this._onKey, this);

		icon.classList.add('leaflet-marker-draggable');

		// copies created while the handler was disabled (or a disable/enable cycle) get their drag surface
		for (const rec of this._marker._worldCopies.values()) {
			if (!rec.draggable) {
				rec.drag = this;
				rec.draggable = this.addCopyDraggable(rec.el, rec.offset);
				rec.el.classList.add('leaflet-marker-draggable');
			}
		}
	}

	removeHooks() {
		this._keyDrag = false; // disabling the Draggable below ends a keyboard drag in progress, as it does a pointer drag

		this._draggable.off({
			down: this._onDragDown,
			dragstart: this._onDragStart,
			predrag: this._onPreDrag,
			drag: this._onDrag,
			dragend: this._onDragEnd
		}, this).disable();

		DomEvent.off(this._draggable._element, 'keydown keyup blur', this._onKey, this);

		this._marker._icon?.classList.remove('leaflet-marker-draggable');

		for (const rec of this._marker._worldCopies.values()) {
			if (rec.draggable) {
				this.removeCopyDraggable(rec.draggable);
				rec.draggable = null;
			}
			rec.el.classList.remove('leaflet-marker-draggable');
		}

		this._activeDraggable = null;
		this._marker._worldDragActive = false;
	}

	/**
	 * Wires a Draggable's session events to this one MarkerDrag controller.
	 * @param {Draggable} draggable
	 */
	_wireDraggable(draggable) {
		draggable.on({
			down: this._onDragDown,
			dragstart: this._onDragStart,
			predrag: this._onPreDrag,
			drag: this._onDrag,
			dragend: this._onDragEnd
		}, this);
	}

	/**
	 * Makes a world-copy element a drag source for the marker. Every copy Draggable shares this same
	 * MarkerDrag session, so a drag from any copy produces exactly one set of marker drag events.
	 * @param {HTMLElement} el
	 * @param {number} worldOffset
	 * @returns {Draggable}
	 */
	addCopyDraggable(el, worldOffset) {
		const draggable = new Draggable(el);
		draggable._markerWorldOffset = worldOffset;
		this._wireDraggable(draggable);
		draggable.enable();
		return draggable;
	}

	/** @param {Draggable} draggable */
	removeCopyDraggable(draggable) {
		draggable.off({
			down: this._onDragDown,
			dragstart: this._onDragStart,
			predrag: this._onPreDrag,
			drag: this._onDrag,
			dragend: this._onDragEnd
		}, this).disable();
	}

	/** Returns `true` if the current or last drag moved the marker, e.g. to ignore the click that ends a drag. */
	moved() {
		return this._activeDraggable?._moved ?? this._draggable?._moved;
	}

	/** The Draggable/element currently (or last) driving the shared marker session. */
	_activeDrag() {
		return /** @type {Draggable} */ (this._activeDraggable || this._draggable);
	}

	/** @param {LeafletEvent} e */
	_onDragDown(e) {
		// Record which copy's gesture started so `moved()` answers for the element the click follows;
		// Draggable resets `_moved` on every pointerdown, so a plain tap on another copy is not suppressed.
		this._activeDraggable = /** @type {Draggable} */ (e.target ?? this._draggable);
		this._activeWorldOffset = this._activeDraggable._markerWorldOffset ?? 0;
	}

	/** @param {LeafletEvent & Partial<MarkerMoveEvent>} e */
	_adjustPan(e) {
		const marker = this._marker,
		map = marker._map,
		speed = this._marker.options.autoPanSpeed,
		padding = new Point(this._marker.options.autoPanPadding),
		draggable = this._activeDrag(),
		icon = /** @type {HTMLElement} */ (draggable._element),
		iconPos = DomUtil.getPosition(icon),
		bounds = map.getPixelBounds(),
		origin = map.getPixelOrigin(),
		min = bounds.min._subtract(origin)._add(padding),
		max = bounds.max._subtract(origin)._subtract(padding),
		// how far the icon is past the padded bounds on each axis (0 if within)
		dx = Math.max(iconPos.x - max.x, 0) + Math.min(iconPos.x - min.x, 0),
		dy = Math.max(iconPos.y - max.y, 0) + Math.min(iconPos.y - min.y, 0);

		if (dx || dy) {
			// pan faster the deeper the icon goes into the padding, but not past maxBounds
			const movement = map._limitOffset(new Point(
				padding.x ? dx / padding.x * speed : Math.sign(dx) * speed,
				padding.y ? dy / padding.y * speed : Math.sign(dy) * speed), map.options.maxBounds)._round();

			if (!movement.x && !movement.y) { return; }

			map.panBy(movement, {animate: false});

			draggable._newPos._add(movement);
			draggable._startPos._add(movement);

			DomUtil.setPosition(icon, draggable._newPos);
			this._onDrag(e);

			/** @type {number} */
			this._panRequest = requestAnimationFrame(this._adjustPan.bind(this, e));
		}
	}

	/** @param {DragStartEvent} e */
	_onDragStart(e) {
		const draggable = /** @type {Draggable} */ (e.target ?? this._draggable);
		this._activeDraggable = draggable;
		this._activeWorldOffset = draggable._markerWorldOffset ?? 0;
		this._marker._worldDragActive = true;

		/** @type {LatLng} */
		this._oldLatLng = this._marker.getLatLng();

		// When using ES6 imports it could not be set when `Popup` was not imported as well
		this._marker.closePopup?.();

		const {originalEvent} = e;
		this._marker
			.fire('movestart', {originalEvent})
			.fire('dragstart', {originalEvent});
	}

	/** @param {LeafletEvent} e */
	_onPreDrag(e) {
		if (this._marker.options.autoPan) {
			cancelAnimationFrame(this._panRequest);
			this._panRequest = requestAnimationFrame(this._adjustPan.bind(this, e));
		}
	}

	/** @param {LeafletEvent & Partial<MarkerMoveEvent>} e */
	_onDrag(e) {
		const marker = this._marker,
		draggable = this._activeDrag(),
		iconPos = DomUtil.getPosition(/** @type {HTMLElement} */ (draggable._element)),
		worldOffset = /** @type {number} */ (draggable._markerWorldOffset ?? 0);

		// A copy at offset k renders the business position shifted by k wrap periods. Remove that shift
		// before unprojecting so the whole-period offset is never written back into the unique LatLng.
		const period = worldOffset ? marker._getWorldPeriod() : 0;
		const anchorPos = worldOffset ? iconPos.subtract(new Point(worldOffset * period, 0)) : iconPos;
		const latlng = marker._map.layerPointToLatLng(anchorPos);
		const {alt} = this._oldLatLng;

		if (alt !== undefined) { latlng.alt = alt; }

		// Move the single business position and let the marker reposition the primary icon and every copy
		// (the grabbed copy lands back on the pointer's position modulo pixel snapping; rotation is re-applied)
		marker._applyDragPosition(latlng);

		e.latlng = latlng;
		e.oldLatLng = this._oldLatLng;

		marker
			.fire('move', e)
			.fire('drag', e);
	}

	/** @param {DragEndEvent} e */
	_onDragEnd(e) {
		cancelAnimationFrame(this._panRequest);

		this._marker._worldDragActive = false;

		this._marker
			.fire('moveend')
			.fire('dragend', e);

		// a natural release may have left copies outside the interval while the grabbed one was held
		if (!e.noInertia && this._marker._map) {
			this._marker._syncWorldCopies();
		}
	}

	// Arrow keys move a focused marker. Holding a key down is one drag, driven through the Draggable like a pointer
	// drag (so the two can't overlap), and ends on keyup or blur.
	/** @param {KeyboardEvent | FocusEvent} e */
	_onKey(e) {
		const k = /** @type {KeyboardEvent} */ (e), // all but blur
		dir = arrows[k.key],
		draggable = this._draggable,
		{options, _map: map} = this._marker;

		if (e.type !== 'keydown') {
			if (this._keyDrag) {
				this._keyDrag = false;
				draggable.finishDrag();
			}

		} else if (dir && k.target === draggable._element && !(k.altKey || k.ctrlKey || k.metaKey)) {
			e.preventDefault(); // don't scroll the page

			if (!this._keyDrag) {
				if (Draggable._dragging) { return; }
				Draggable._dragging = draggable;
				draggable._startPos = draggable._newPos = DomUtil.getPosition(draggable._element);
				draggable._moved = draggable._moving = this._keyDrag = true;
				draggable.fire('dragstart', {originalEvent: k});
			}

			// not through _updatePosition, whose predrag would start the pointer autoPan loop
			draggable._newPos = draggable._newPos.add(new Point(...dir).multiplyBy(k.shiftKey ? 30 : 10));
			DomUtil.setPosition(draggable._element, draggable._newPos);
			draggable.fire('drag', {originalEvent: k});

			if (options.autoPan) {
				map.panInside(this._marker._latlng, {padding: options.autoPanPadding, animate: false});
			}
		}
	}
}
