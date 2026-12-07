import {Layer} from '../Layer.js';
import {DefaultIcon} from './DefaultIcon.js';
import * as Util from '../../core/Util.js';
import {LatLng} from '../../geo/LatLng.js';
import {Point} from '../../geometry/Point.js';
import * as DomUtil from '../../dom/DomUtil.js';
import * as DomEvent from '../../dom/DomEvent.js';
import {MarkerDrag} from './Marker.Drag.js';
import {pointToGeoJSON} from '../GeoJSONUtil.js';

/** @import {Feature, Point as GeoJSONPoint} from 'geojson' */
/** @import {Defaults, DragEndEvent, DragStartEvent, LatLngExpression, LeafletEvent, MapListeners, MarkerDefaults,
 *    MarkerEventMap, MarkerMoveEvent, MarkerOptions, PointExpression, ZoomAnimEvent} from '../../types.js' */
/** @import {LeafletMap} from '../../map/Map.js' */
/** @import {Icon} from './Icon.js' */

const defaultOptions = {
	/**
	 * Icon instance to use for rendering the marker. See [Icon documentation](#Icon) for details on how
	 * to customize the marker icon. If not specified, a common instance of `DefaultIcon` is used.
	 * @type {Icon}
	 */
	icon: /* @__PURE__ */ new DefaultIcon(),

	// Option inherited from "Interactive layer" abstract class
	interactive: true,

	/** Whether the marker can be tabbed to with a keyboard and, if interactive, clicked by pressing Enter or Space. */
	keyboard: true,

	/**
	 * Text for the browser tooltip that appear on marker hover (no tooltip by default). [Useful for
	 * accessibility](https://leafletjs.com/examples/accessibility/#markers-must-be-labelled).
	 */
	title: '',

	/**
	 * Text for the `alt` attribute of the icon image. [Useful for
	 * accessibility](https://leafletjs.com/examples/accessibility/#markers-must-be-labelled).
	 * @translatable
	 */
	alt: 'Marker',

	/**
	 * By default, marker images zIndex is set automatically based on its latitude. Use
	 * this option if you want to put the marker on top of all others (or below), specifying
	 * a high value like `1000` (or high negative value, respectively).
	 */
	zIndexOffset: 0,

	/** The opacity of the marker. */
	opacity: 1,

	/**
	 * Rotation of the marker icon in degrees, clockwise, around the icon anchor. A rotated marker, even at 0°, has
	 * no shadow, since the shadow of an upright pin looks wrong under a tilted one. `null` means no rotation.
	 * @type {number | null}
	 */
	rotation: null,

	/** If `true`, the marker will get on top of others while the pointer is over it. It always does while it has focus. */
	riseOnHover: false,

	/** The z-index offset used when the marker gets on top of others on hover or focus. */
	riseOffset: 250,

	/** `Map pane` where the markers icon will be added. */
	pane: 'markerPane',

	/** `Map pane` where the markers shadow will be added. */
	shadowPane: 'shadowPane',

	/**
	 * When `true`, a pointer event on this marker will trigger the same event on the
	 * map (unless [`DomEvent.stopPropagation`](#domevent-stoppropagation) is used).
	 */
	bubblingPointerEvents: false,

	/**
	 * When `true`, the map will pan whenever the marker is focused (via e.g. pressing
	 * `tab` on the keyboard) to ensure the marker is visible within the map's bounds
	 */
	autoPanOnFocus: true,

	/**
	 * Whether the marker is draggable with pointer or not. A focused draggable marker can also be moved with the arrow
	 * keys, by 10 pixels or 30 with Shift.
	 * @category Draggable marker options
	 */
	draggable: false,

	/**
	 * Whether to pan the map when dragging this marker near its edge or not.
	 * @category Draggable marker options
	 */
	autoPan: false,

	/**
	 * Distance (in pixels to the left/right and to the top/bottom) of the map edge to start panning the map.
	 * @category Draggable marker options
	 * @type {PointExpression}
	 */
	autoPanPadding: [50, 50],

	/**
	 * Number of pixels the map should pan by.
	 * @category Draggable marker options
	 */
	autoPanSpeed: 10,

	/**
	 * When `true` and the map's CRS defines a finite horizontal wrap range (`crs.wrapLng`, e.g.
	 * `[-180, 180]` for `EPSG3857`), the marker renders one DOM copy for every horizontal projection
	 * period whose anchor falls inside the map viewport's half-open horizontal interval `[0, width)`.
	 * The copies are not separate layers: there is still one `Marker`, one `getLatLng()`, one set of
	 * listeners and one bound popup. Clicking or dragging any copy drives the single marker, and the
	 * copies are created, reused and removed as the viewport changes (panning across worlds, zooming or
	 * resizing the container). Defaults to `false`; CRSs without horizontal wrapping (such as
	 * `SimpleCRS`) behave exactly as before even when the option is set.
	 */
	repeatWorld: false
};

/** @typedef {typeof defaultOptions} MarkerDefaultsValues */

/**
 * @typedef {Object} MarkerEvents
 * @property {MarkerMoveEvent} move Fired when the marker is moved via [`setLatLng`](#marker-setlatlng) or by
 *   [dragging](#marker-dragging). Old and new coordinates are included in event arguments as `oldLatLng`, `latlng`.
 */

/**
 * @category Dragging events
 * @typedef {Object} MarkerDragEvents
 * @property {DragStartEvent} dragstart Fired when the user starts dragging the marker.
 * @property {DragStartEvent} movestart Fired when the marker starts moving (because of dragging).
 * @property {MarkerMoveEvent} drag Fired repeatedly while the user drags the marker.
 * @property {DragEndEvent} dragend Fired when the user stops dragging the marker.
 * @property {LeafletEvent} moveend Fired when the marker stops moving (because of dragging).
 */

/**
 * @typedef {Object} MarkerMoveEventProps
 * @property {LatLng} oldLatLng The previous position of the marker.
 * @property {LatLng} latlng The new position of the marker.
 */

/**
 * Marker is used to display clickable/draggable icons on the map. Extends `Layer`.
 * @example
 * ```js
 * new Marker([50.5, 30.5]).addTo(map);
 * ```
 * @categoryDescription Methods
 * In addition to [shared layer methods](#Layer) like `addTo()` and `remove()` and [popup
 * methods](#Popup) like bindPopup() you can also use the following methods:
 * @categoryDescription Interaction handlers
 * Interaction handlers are properties of a marker instance that allow you to control interaction behavior in
 * runtime, enabling or disabling certain features such as dragging (see `Handler` methods). Example:
 *
 * ```js
 * marker.dragging.disable();
 * ```
 * @template {MarkerOptions} [O=MarkerOptions]
 * @template {MarkerEventMap} [E=MarkerEventMap]
 * @extends {Layer<O & MarkerDefaults, E>}
 */
export class Marker extends Layer {

	static initHooks = true;

	/** @type {Defaults<MarkerOptions>} */
	static defaultOptions = defaultOptions;

	/**
	 * Instantiates a Marker object given a geographical point and optionally an options object.
	 * @param {LatLngExpression} latlng
	 * @param {NoInfer<Partial<O>>} [options]
	 */
	constructor(latlng, options) {
		super();

		Util.setOptions(this, options);
		this._latlng = new LatLng(latlng);

		// World-copy state for the optional `repeatWorld` feature. `_icon` itself is the copy at
		// worldOffset 0; `_worldCopies` holds the extra copies keyed by their integer world offset.
		/** @type {Map<number, {el: HTMLElement, offset: number, draggable: import('../../dom/Draggable.js').Draggable | null, drag: import('./Marker.Drag.js').MarkerDrag | null}>} */
		this._worldCopies = new Map();
		/** @type {Map<Node, number>} Maps every rendered copy element (including `_icon`) to its world offset. */
		this._copyOffsetByEl = new Map();
		/** The world offset the currently open bound popup is anchored to (set by the copy that was clicked). */
		this._popupWorldOffset = 0;
		/** True while a pointer/key drag started from one of the copies is in progress. */
		this._worldDragActive = false;

		// a popup closed by any path (close button, map click, marker removal, a new popup) leaves no
		// world offset behind for later `setLatLng` moves to shift by
		this.on('popupclose', this._resetPopupWorldOffset, this);

		this.callInitHooks();
	}

	/** @param {LeafletMap} map */
	onAdd(map) {
		this._zoomAnimated = this._zoomAnimated && map.options.markerZoomAnimation;

		if (this._zoomAnimated) {
			map.on('zoomanim', this._animateZoom, this);
		}

		this._initIcon();
		this.update();

		// Panning moves the map pane (the icons ride along via CSS transforms) but changes which copy
		// anchors fall in the viewport interval; resizing changes the interval itself. Reconcile on both.
		if (this._repeatWorldActive()) {
			map.on('move resize', this._syncWorldCopies, this);
		}
	}

	/** @param {LeafletMap} map */
	onRemove(map) {
		if (this._worldDragActive) {
			// the drag handler's teardown below ends the session and releases the global drag lock
			this._worldDragActive = false;
		}

		map.off('move resize', this._syncWorldCopies, this);

		if (this.dragging) {
			// remember whether dragging is on or off (`dragging.disable()`) for when the marker is added again
			this.options.draggable = this.dragging.enabled();
			if (this.options.draggable) { this.dragging.removeHooks(); }
		}
		delete this.dragging;

		if (this._zoomAnimated) {
			map.off('zoomanim', this._animateZoom, this);
		}

		this._disposeWorldCopies();
		this._removeIcon();
		this._removeShadow();
	}

	/** @returns {MapListeners} */
	getEvents() {
		return {
			zoom: this.update,
			viewreset: this.update
		};
	}

	/** Returns the current geographical position of the marker. */
	getLatLng() {
		return this._latlng;
	}

	/**
	 * Changes the marker position to the given point.
	 * @param {LatLngExpression} latlng
	 */
	setLatLng(latlng) {
		const oldLatLng = this._latlng;
		this._latlng = new LatLng(latlng);
		this.update();

		return this.fire('move', {oldLatLng, latlng: this._latlng});
	}

	/**
	 * Changes the [zIndex offset](#marker-zindexoffset) of the marker.
	 * @param {number} offset
	 */
	setZIndexOffset(offset) {
		this.options.zIndexOffset = offset;
		return this.update();
	}

	/**
	 * Returns the current icon used by the marker
	 * @returns {Icon}
	 */
	getIcon() {
		return this.options.icon;
	}

	/**
	 * Changes the marker icon.
	 * @param {Icon} icon
	 */
	setIcon(icon) {

		this.options.icon = icon;

		if (this._map) {
			// extra copies were built from the previous icon; drop them so `update()` recreates all
			// copies (and their interaction targets/drag handlers) from the new icon
			this._disposeWorldCopies();
			this._initIcon();
			this.update();
		}

		return this;
	}

	/**
	 * Returns the instance of [`HTMLElement`](https://developer.mozilla.org/docs/Web/API/HTMLElement)
	 * used by Marker layer.
	 */
	getElement() {
		return this._icon;
	}

	/** Updates the marker position on the map, e.g. after changing its `zIndexOffset` option directly. */
	update() {

		if (this._icon && this._map) {
			const pos = this._map._snapLayerPoint(this._map.latLngToLayerPoint(this._latlng));
			this._setPos(pos);
			this._syncWorldCopies(pos);
		}

		return this;
	}

	_initIcon() {
		const options = this.options,
		classToAdd = `leaflet-zoom-${this._zoomAnimated ? 'animated' : 'hide'}`;

		const icon = options.icon.createIcon(this._icon);
		let addIcon = false;

		// if we're not reusing the icon, remove the old one and init new one
		if (icon !== this._icon) {
			if (this._icon) {
				this._removeIcon();
			}
			addIcon = true;

			if (options.title) {
				icon.title = options.title;
			}

			if (icon instanceof HTMLImageElement) {
				icon.alt = options.alt ? this._map.translate(options.alt) : '';
			}
		}

		icon.classList.add(classToAdd);

		if (options.keyboard) {
			icon.tabIndex = 0;
			if (options.interactive) {
				icon.setAttribute('role', 'button');
				DomEvent.on(icon, 'keydown', this._onKeyDown, this);
			}
		}

		/** @type {HTMLElement | null | undefined} */
		this._icon = icon;

		if (this._popup?._source === this) {
			this._popup._updateSourceAria(this._popup.isOpen());
		}

		DomEvent.on(icon, 'focusin focusout', this._updateRise, this);
		if (options.riseOnHover) {
			DomEvent.on(icon, 'pointerover pointerout', this._updateRise, this);
		}

		if (this.options.autoPanOnFocus) {
			DomEvent.on(icon, 'focus', this._panOnFocus, this);
		}

		const newShadow = options.icon.createShadow?.(this._shadow) ?? null;
		let addShadow = false;

		if (newShadow !== this._shadow) {
			this._removeShadow();
			addShadow = true;
		}

		if (newShadow) {
			newShadow.classList.add(classToAdd);
			newShadow.alt = '';
		}
		/** @type {HTMLImageElement | null | undefined} */
		this._shadow = newShadow;


		if (options.opacity < 1) {
			this._updateOpacity();
		}


		if (addIcon) {
			this.getPane().append(icon);
		}
		this._initInteraction();
		if (newShadow && addShadow) {
			this.getPane(options.shadowPane).append(newShadow);
		}
	}

	_removeIcon() {
		const icon = /** @type {HTMLElement} */ (this._icon);
		DomEvent.off(icon, 'pointerover pointerout focusin focusout', this._updateRise, this);
		DomEvent.off(icon, 'focus', this._panOnFocus, this);
		DomEvent.off(icon, 'keydown', this._onKeyDown, this);
		this._hovered = this._focused = false;

		icon.remove();
		this.removeInteractiveTarget(icon);

		this._icon = null;
	}

	_removeShadow() {
		this._shadow?.remove();
		this._shadow = null;
	}

	/** @param {Point} pos */
	_setPos(pos) {
		this._positionElements(pos);

		/** @type {number} */
		this._zIndex = Math.round(pos.y) + this.options.zIndexOffset;

		this._updateRise();
	}

	/** @param {Point} pos */
	_positionElements(pos) {
		const rotation = this.options.rotation;

		if (this._icon) {
			DomUtil.setPosition(this._icon, pos);
			if (rotation != null) {
				this._icon.style.transform += ` rotate(${rotation}deg)`;
			}
		}

		if (this._shadow) {
			DomUtil.setPosition(this._shadow, pos);
			this._shadow.style.display = rotation == null ? '' : 'none';
		}
	}

	/** @param {number} offset */
	_updateZIndex(offset) {
		const zIndex = `${this._zIndex + offset}`;
		if (this._icon) {
			this._icon.style.zIndex = zIndex;
		}
		for (const el of this._worldCopyElements()) {
			el.style.zIndex = zIndex;
		}
	}

	/** @param {ZoomAnimEvent} opt */
	_animateZoom(opt) {
		const pos = this._map._latLngToNewLayerPoint(this._latlng, opt.zoom, opt.center)._round();

		this._setPos(pos);
		this._animateWorldCopiesZoom(pos, opt);
	}

	_initInteraction() {

		if (!this.options.interactive) { return; }

		const icon = /** @type {HTMLElement} */ (this._icon);
		icon.classList.add('leaflet-interactive');

		this.addInteractiveTarget(icon);

		// When the icon element is reused, the drag handler still refers to it. Keep that handler, because
		// replacing it ends a drag in progress and forgets that the marker has just been dragged.
		if (this.dragging?._draggable?._element === icon) {
			// the icon has reset the class names of the element
			icon.classList.toggle('leaflet-marker-draggable', this.dragging.enabled());
			return;
		}

		let draggable = this.options.draggable;
		if (this.dragging) {
			draggable = this.dragging.enabled();
			this.dragging.disable();
		}

		/**
		 * Marker dragging handler. Only valid when the marker is on the map (Otherwise set
		 * [`marker.options.draggable`](#marker-draggable)).
		 * @category Interaction handlers
		 * @type {MarkerDrag | undefined}
		 */
		this.dragging = new MarkerDrag(this);

		if (draggable) {
			this.dragging.enable();
		}
	}

	/** Returns the current [rotation](#marker-rotation) of the marker in degrees. */
	getRotation() {
		return this.options.rotation;
	}

	/**
	 * Changes the [rotation](#marker-rotation) of the marker; `null` removes it.
	 * @param {number | null} rotation
	 */
	setRotation(rotation) {
		this.options.rotation = rotation;
		// mid-zoom, the icon is transitioning to a position that update() can't compute yet; the zoom end applies it
		if (this._icon && !this._map._animatingZoom) {
			this._positionElements(DomUtil.getPosition(this._icon));
			this._popup?._updatePosition();
			this._tooltip?._updatePosition();
		}
		return this;
	}

	/**
	 * Changes the opacity of the marker.
	 * @param {number} opacity
	 */
	setOpacity(opacity) {
		this.options.opacity = opacity;
		if (this._map) {
			this._updateOpacity();
		}

		return this;
	}

	/**
	 * Coordinates values are rounded with [`formatNum`](#util-formatnum) function
	 * with given `precision`. Returns a [`GeoJSON`](https://en.wikipedia.org/wiki/GeoJSON)
	 * representation of the marker (as a GeoJSON `Point` Feature).
	 * @category Other methods
	 * @param {number | false} [precision]
	 * @returns {Feature<GeoJSONPoint>}
	 */
	toGeoJSON(precision) {
		return pointToGeoJSON(this, precision);
	}

	_updateOpacity() {
		for (const el of [this._icon, this._shadow, ...this._worldCopyElements()]) {
			if (el) {
				el.style.opacity = `${this.options.opacity}`;
			}
		}
	}

	/** @param {Event} [e] */
	_updateRise(e) {
		if (e?.type.startsWith('pointer')) {
			/** @type {boolean} */
			this._hovered = e.type === 'pointerover';
		} else if (e) {
			/** @type {boolean} */
			this._focused = e.type === 'focusin';
		}
		if (this._hovered || this._focused) {
			this._bringToFront();
		} else {
			this._resetZIndex();
		}
	}

	_bringToFront() {
		this._updateZIndex(this.options.riseOffset);
	}

	_resetZIndex() {
		this._updateZIndex(0);
	}

	/** @param {KeyboardEvent} e */
	_onKeyDown(e) {
		// a key pressed on a focusable element inside a DivIcon (e.g. a <button>) already clicks it natively
		const el = /** @type {HTMLElement} */ (e.target);
		const isMarkerEl = el === this._icon || this._copyOffsetByEl.has(el);
		if (isMarkerEl && !e.repeat && (e.key === 'Enter' || e.key === ' ')) {
			e.preventDefault(); // stop Space from scrolling the page
			el.click?.();

			// the popup comes after all markers in the tab order, so move focus into the popup this opened
			const popup = this._map?._popup;
			if (popup?.isOpen() && popup._ariaSource === this._icon) {
				/** @type {HTMLElement | null} */ (popup.getElement()?.querySelector(
					'a[href], button, input, select, textarea, [tabindex="0"]'))?.focus({preventScroll: true});
			}
		}
	}

	_panOnFocus(e) {
		const map = this._map;
		if (!map) { return; }

		const icon = /** @type {HTMLElement} */ (e?.target ?? this._icon),
		offset = this._copyOffsetByEl.get(icon) ?? 0,
		latlng = offset ? this._shiftWorldLatLng(this._latlng, offset) : this._latlng,
		style = getComputedStyle(icon),
		anchor = new Point(-parseFloat(style.marginLeft) || 0, -parseFloat(style.marginTop) || 0),
		size = new Point(icon.offsetWidth, icon.offsetHeight);

		map.panInside(latlng, {
			paddingTopLeft: anchor,
			paddingBottomRight: size.subtract(anchor)
		});
	}

	// ---------------------------------------------------------------------------
	// repeatWorld: render all in-viewport horizontal copies of this one marker
	// ---------------------------------------------------------------------------

	/**
	 * Whether the `repeatWorld` option is enabled and the current CRS has a finite horizontal wrap cycle.
	 * @returns {boolean}
	 */
	_repeatWorldActive() {
		return this.options.repeatWorld === true && this._map != null && this._getWorldPeriod() != null;
	}

	/**
	 * Pixel width of one horizontal wrap period at `zoom` (the current zoom by default). A copy at integer
	 * world offset `k` is `k * period` layer pixels away from the business position.
	 * @param {number} [zoom]
	 * @returns {number | null}
	 */
	_getWorldPeriod(zoom) {
		const map = this._map;
		const crs = map?.options?.crs;
		const wrap = crs?.wrapLng;
		if (!Array.isArray(wrap) || !Number.isFinite(wrap[0]) || !Number.isFinite(wrap[1])) { return null; }
		const span = wrap[1] - wrap[0];
		if (!(span > 0)) { return null; }

		const z = zoom ?? map.getZoom();
		const lat = this._latlng.lat;
		const atStart = map.project(new LatLng(lat, wrap[0]), z);
		const atEnd = map.project(new LatLng(lat, wrap[0] + span), z);
		const period = atEnd.x - atStart.x;
		if (Number.isFinite(period) && period > 0) { return period; }

		const worldWidth = map.getPixelWorldBounds?.(z)?.getSize().x;
		return Number.isFinite(worldWidth) && worldWidth > 0 ? worldWidth : null;
	}

	/**
	 * Integer world offsets whose (snapped) anchor falls in the viewport's half-open horizontal interval
	 * `[0, size.x)`: the left edge is included, the right edge is excluded.
	 * @param {number} period
	 * @returns {number[]}
	 */
	_computeVisibleWorldOffsets(period) {
		const map = this._map;
		const basePos = map._snapLayerPoint(map.latLngToLayerPoint(this._latlng));
		const paneX = map._getMapPanePos().x;
		const width = map.getSize().x;
		const baseX = basePos.x + paneX;

		// scan one candidate beyond the mathematically derived range to absorb floating-point rounding
		const kMin = Math.floor(-baseX / period) - 1;
		const kMax = Math.ceil((width - baseX) / period) + 1;
		const offsets = [];
		for (let k = kMin; k <= kMax; k++) {
			const copyLayerX = map._snapLayerPoint(new Point(basePos.x + k * period, basePos.y)).x;
			const containerX = copyLayerX + paneX;
			if (containerX >= 0 && containerX < width) {
				offsets.push(k);
			}
		}
		return offsets.sort((a, b) => a - b);
	}

	/** All extra copy elements currently managed for this marker (the primary `_icon` excluded). */
	_worldCopyElements() {
		return Array.from(this._worldCopies.values(), rec => rec.el);
	}

	/**
	 * Reconciles the rendered copy set with the viewport and positions every copy from the single business
	 * `_latlng`. Called from `update()` and from the map's `move`/`resize` events; a map event object or no
	 * argument is accepted (the base position is recomputed).
	 * @param {Point} [pos]
	 */
	_syncWorldCopies(pos) {
		if (!this._map || !this._icon) { return; }

		if (this.options.repeatWorld !== true) {
			this._disposeWorldCopies();
			return;
		}
		const period = this._getWorldPeriod();
		if (period == null) {
			// CRS without a horizontal wrap cycle: the marker keeps working as a single icon
			this._disposeWorldCopies();
			return;
		}

		if (!(pos instanceof Point)) {
			pos = this._map._snapLayerPoint(this._map.latLngToLayerPoint(this._latlng));
		}

		this._copyOffsetByEl.set(this._icon, 0);
		this._icon.setAttribute('data-world-offset', '0');
		const desired = this._computeVisibleWorldOffsets(period);
		const visible = new Set(desired);

		for (const k of desired) {
			if (k === 0) {
				this._positionCopyEl(this._icon, 0, pos, period);
				continue;
			}
			let rec = this._worldCopies.get(k);
			if (!rec) {
				rec = this._createWorldCopy(k);
			}
			this._positionCopyEl(rec.el, k, pos, period);
		}

		// remove copies whose anchor left the interval. While a drag is in progress the grabbed copy is
		// held until release even if its anchor is temporarily outside the viewport
		const heldOffset = this._worldDragActive ? this.dragging?._activeWorldOffset ?? null : null;
		for (const k of Array.from(this._worldCopies.keys())) {
			if (!visible.has(k) && k !== heldOffset) {
				this._removeWorldCopy(k);
			}
		}
	}

	/**
	 * Creates the DOM copy for integer world offset `k`, wires the same interaction surface as the primary
	 * icon and registers it as an interactive target of this one Marker layer.
	 * @param {number} k
	 * @returns {{el: HTMLElement, offset: number, draggable: import('../../dom/Draggable.js').Draggable | null, drag: import('./Marker.Drag.js').MarkerDrag | null}}
	 */
	_createWorldCopy(k) {
		const options = this.options;
		const icon = /** @type {HTMLElement} */ (options.icon.createIcon(null));
		const classToAdd = `leaflet-zoom-${this._zoomAnimated ? 'animated' : 'hide'}`;

		icon.classList.add(classToAdd);
		icon.setAttribute('data-world-offset', String(k));

		if (options.title) {
			icon.title = options.title;
		}
		if (icon instanceof HTMLImageElement) {
			icon.alt = options.alt ? this._map.translate(options.alt) : '';
		}

		if (options.keyboard) {
			icon.tabIndex = 0;
			if (options.interactive) {
				icon.setAttribute('role', 'button');
			}
			DomEvent.on(icon, 'keydown', this._onKeyDown, this);
		}

		DomEvent.on(icon, 'focusin focusout', this._updateRise, this);
		if (options.riseOnHover) {
			DomEvent.on(icon, 'pointerover pointerout', this._updateRise, this);
		}
		if (options.autoPanOnFocus) {
			DomEvent.on(icon, 'focus', this._panOnFocus, this);
		}

		if (options.opacity < 1) {
			icon.style.opacity = `${options.opacity}`;
		}

		this.getPane().append(icon);

		/** @type {{el: HTMLElement, offset: number, draggable: import('../../dom/Draggable.js').Draggable | null, drag: import('./Marker.Drag.js').MarkerDrag | null}} */
		const rec = {el: icon, offset: k, draggable: null, drag: null};
		this._worldCopies.set(k, rec);
		this._copyOffsetByEl.set(icon, k);

		if (options.interactive) {
			icon.classList.add('leaflet-interactive');
			this.addInteractiveTarget(icon);

			if (this.dragging?.enabled()) {
				rec.drag = this.dragging;
				rec.draggable = this.dragging.addCopyDraggable(icon, k);
				icon.classList.add('leaflet-marker-draggable');
			}
		}

		return rec;
	}

	/**
	 * Removes one extra copy: its drag handler, DOM listeners, interactive target and element.
	 * @param {number} k
	 */
	_removeWorldCopy(k) {
		const rec = this._worldCopies.get(k);
		if (!rec) { return; }

		if (rec.draggable && rec.drag) {
			rec.drag.removeCopyDraggable(rec.draggable);
		}

		const el = rec.el;
		DomEvent.off(el, 'pointerover pointerout focusin focusout', this._updateRise, this);
		DomEvent.off(el, 'focus', this._panOnFocus, this);
		DomEvent.off(el, 'keydown', this._onKeyDown, this);
		this.removeInteractiveTarget(el);
		this._copyOffsetByEl.delete(el);
		el.remove();

		this._worldCopies.delete(k);
	}

	/** Removes every extra copy (used on removal and before an icon replacement rebuilds them). */
	_disposeWorldCopies() {
		for (const k of Array.from(this._worldCopies.keys())) {
			this._removeWorldCopy(k);
		}
		this._worldCopies.clear();
		this._copyOffsetByEl.clear();
		this._popupWorldOffset = 0;
		this._worldDragActive = false;
	}

	/**
	 * Positions one copy at the business base layer point plus `k` horizontal periods, re-applying rotation
	 * the way `_positionElements` does for the primary icon.
	 * @param {HTMLElement} el
	 * @param {number} k
	 * @param {Point} basePos
	 * @param {number} period
	 */
	_positionCopyEl(el, k, basePos, period) {
		const pos = this._map._snapLayerPoint(new Point(basePos.x + k * period, basePos.y));
		DomUtil.setPosition(el, pos);
		const rotation = this.options.rotation;
		if (rotation != null) {
			el.style.transform += ` rotate(${rotation}deg)`;
		}
		return pos;
	}

	/** Called by MarkerDrag after a drag-derived business position was computed; moves all copies with it. */
	_applyDragPosition(latlng) {
		this._latlng = latlng;
		const pos = this._map._snapLayerPoint(this._map.latLngToLayerPoint(this._latlng));
		this._setPos(pos);
		this._syncWorldCopies(pos);
	}

	/** Repositions existing copies during a zoom animation at the target zoom's period. */
	_animateWorldCopiesZoom(basePos, opt) {
		if (!this._worldCopies.size) { return; }
		const currentPeriod = this._getWorldPeriod();
		if (currentPeriod == null) { return; }
		const crs = this._map.options.crs;
		const newPeriod = currentPeriod * (crs.scale(opt.zoom) / crs.scale(this._map.getZoom()));
		for (const rec of this._worldCopies.values()) {
			this._positionCopyEl(rec.el, rec.offset, basePos, newPeriod);
		}
	}

	/**
	 * Returns the copies currently visible in the viewport's horizontal half-open interval, ordered by
	 * `worldOffset`. Each entry is `{worldOffset, element}`; `worldOffset: 0` is the marker's own icon and
	 * `worldOffset: k` is the business position shifted by `k` `wrapLng` periods. When `repeatWorld` is off
	 * (or the CRS does not wrap horizontally) the single primary icon is returned at offset `0`.
	 * @returns {Array<{worldOffset: number, element: HTMLElement}>}
	 */
	getWorldCopies() {
		if (!this._map || !this._icon) { return []; }

		const period = this._repeatWorldActive() ? this._getWorldPeriod() : null;
		if (period == null) {
			return [{worldOffset: 0, element: this._icon}];
		}

		return this._computeVisibleWorldOffsets(period).map(k => ({
			worldOffset: k,
			element: k === 0 ? this._icon : this._worldCopies.get(k)?.el ?? this._icon
		})).filter(entry => entry.element);
	}

	/** @param {LatLng} latlng @param {number} k */
	_shiftWorldLatLng(latlng, k) {
		const wrap = this._map?.options?.crs?.wrapLng;
		const span = Array.isArray(wrap) && wrap[1] > wrap[0] ? wrap[1] - wrap[0] : 360;
		return new LatLng(latlng.lat, latlng.lng + k * span, latlng.alt);
	}

	/** Resolves the world offset of the copy element a DOM event originated on (walking up from its target). */
	_worldOffsetForEvent(e) {
		let el = /** @type {Node | null | undefined} */ (e?.originalEvent?.target ?? e?.target);
		const container = this._map?.getContainer();
		while (el && el !== container) {
			const k = this._copyOffsetByEl.get(el);
			if (k != null) { return k; }
			el = el.parentNode;
		}
		return 0;
	}

	_resetPopupWorldOffset() {
		this._popupWorldOffset = 0;
	}

	/**
	 * Opens the bound popup in the world circle of the copy that was clicked: the click event's latlng is
	 * shifted by that copy's integer offset before the standard Layer popup flow runs.
	 * @param {LeafletPointerEvent} e
	 * @override
	 */
	_openPopup(e) {
		if (!this._popup || !this._map) { return; }

		const k = this._worldOffsetForEvent(e);
		this._popupWorldOffset = k;

		if (k !== 0 && e.latlng) {
			const shifted = this._shiftWorldLatLng(e.latlng, k);
			e.latlng = shifted;
			e.containerPoint = this._map.latLngToContainerPoint(shifted);
			e.layerPoint = this._map.containerPointToLayerPoint(e.containerPoint);
		}

		Layer.prototype._openPopup.call(this, e);
	}

	/**
	 * Keeps an open popup anchored to the world it was opened in when the business position changes via
	 * `setLatLng` or a drag (the default Layer forwarding would move it back to the offset-0 world).
	 * @param {{latlng?: LatLng}} e
	 * @override
	 */
	_movePopup(e) {
		const popup = this._popup;
		if (!popup) { return; }

		const base = e.latlng ?? this._latlng;
		const latlng = this._popupWorldOffset ? this._shiftWorldLatLng(base, this._popupWorldOffset) : base;
		popup.setLatLng(latlng);
	}

	/** @returns {Point} */
	_getPopupAnchor() {
		return this._rotateAnchor(this.options.icon.options.popupAnchor);
	}

	/** @param {string} [direction] */
	_getTooltipAnchor(direction) {
		return this._rotateAnchor(this.options.icon._getTooltipAnchor(direction));
	}

	/**
	 * Anchors are offsets from the icon anchor, which is also the rotation origin.
	 * @param {PointExpression} anchor
	 */
	_rotateAnchor(anchor) {
		const angle = (this.options.rotation ?? 0) * Math.PI / 180;
		if (!angle || !anchor) { return anchor; }

		const {x, y} = new Point(anchor),
		cos = Math.cos(angle),
		sin = Math.sin(angle);
		return new Point(x * cos - y * sin, x * sin + y * cos);
	}
}
