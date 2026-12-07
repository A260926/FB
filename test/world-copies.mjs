// End-to-end checks for the Marker `repeatWorld` option and `getWorldCopies()`.
// Runs under `node task_support/run.cjs target` with the deterministic undom host in task_support/dom.mjs;
// every group (normal, viewport, events, drag, lifecycle) must exercise the real production code paths.
import {Draggable, DivIcon, DomUtil, EPSG3857, LeafletMap, Marker, SimpleCRS} from '../src/Leaflet.js';

// The deterministic undom host provides only a bare Event, while Leaflet's dblclick simulation constructs
// a MouseEvent for two rapid clicks. Add a minimal constructor backed by the host Event (the README allows
// extending the test host with browser APIs the production paths need).
const HostEvent = globalThis.Event;
if (typeof globalThis.MouseEvent === 'undefined' && HostEvent) {
	class MouseEventShim extends HostEvent {
		constructor(type, init = {}) {
			super(type, init);
			Object.assign(this, init);
		}
	}
	globalThis.MouseEvent = MouseEventShim;
	if (globalThis.window) { globalThis.window.MouseEvent = MouseEventShim; }
}

const WORLD_PERIOD_Z0 = 256; // EPSG:3857 world width in layer pixels at zoom 0

function createMap(env, {width = 1024, height = 512, crs = EPSG3857, ...options} = {}) {
	const host = env.box(env.document.createElement('div'), width, height);
	env.document.body.append(host);
	const map = new LeafletMap(host, {
		center: [0, 0],
		zoom: 0,
		crs,
		zoomAnimation: false,
		fadeAnimation: false,
		markerZoomAnimation: false,
		attributionControl: false,
		zoomControl: false,
		doubleClickZoom: false,
		trackResize: false,
		inertia: false,
		...options
	});
	return {host, map};
}

function makeIcon(props = {}) {
	return new DivIcon({html: 'M', iconSize: [20, 20], ...props});
}

function offsets(marker) {
	return marker.getWorldCopies().map(copy => copy.worldOffset);
}

function copyOf(marker, worldOffset) {
	return marker.getWorldCopies().find(copy => copy.worldOffset === worldOffset)?.element || null;
}

function positionOf(el) {
	return DomUtil.getPosition(el);
}

// The deterministic undom host splices removed nodes out of `childNodes` but keeps the stale parentNode
// link, so detachment is asserted through the parent's element list rather than `isConnected`.
function isChildOf(parent, el) {
	return !!el && parent.children.includes(el);
}

function dispatch(env, el, type, props = {}) {
	const event = env.event(type, {bubbles: true, cancelable: true, ...props});
	el.dispatchEvent(event);
	return event;
}

function pointer(env, el, type, {x = 0, y = 0, pointerId = 1, button = 0, buttons} = {}) {
	return dispatch(env, el, type, {
		clientX: x,
		clientY: y,
		button,
		buttons: buttons ?? (type === 'pointerup' || type === 'pointercancel' ? 0 : 1),
		pointerId,
		pointerType: 'mouse',
		isTrusted: false,
		detail: 0
	});
}

// Drags the copy at `worldOffset` by (dx, dy) through `steps` pointer moves; returns the grabbed element.
function dragCopy(env, marker, worldOffset, dx, dy = 0, steps = 5, {startX = 300, startY = 200} = {}) {
	const el = copyOf(marker, worldOffset) || marker.getElement();
	pointer(env, el, 'pointerdown', {x: startX, y: startY, buttons: 1});
	for (let i = 1; i <= steps; i++) {
		pointer(env, el, 'pointermove', {
			x: startX + dx * i / steps,
			y: startY + dy * i / steps,
			buttons: 1
		});
	}
	pointer(env, el, 'pointerup', {x: startX + dx, y: startY + dy, buttons: 0});
	env.frame();
	return el;
}

function eventCounter(marker) {
	const counts = {};
	const handler = type => () => { counts[type] = (counts[type] || 0) + 1; };
	for (const type of ['movestart', 'dragstart', 'move', 'drag', 'moveend', 'dragend', 'click']) {
		marker.on(type, handler(type));
	}
	return counts;
}

export default async function run({check, group, env}) {
	await group('normal', async () => {
		// A plain Marker keeps the exact single-icon production path.
		const {map} = createMap(env);
		check.equal(map.getSize().x, 1024);
		check.equal(map.getPixelWorldBounds().getSize().x, WORLD_PERIOD_Z0);

		const marker = new Marker([0, 0], {icon: makeIcon(), draggable: true}).addTo(map);
		const pane = map.getPane('markerPane');

		check.equal(marker.options.repeatWorld, false);
		check.equal(pane.children.length, 1);
		check.equal(map.hasLayer(marker), true);
		check.equal(marker.getElement(), pane.children[0]);

		const atCenter = positionOf(marker.getElement());
		check.near(atCenter.x, 512, 1e-6);
		check.near(atCenter.y, 256, 1e-6);

		check.deepEqual(marker.getWorldCopies(), [{worldOffset: 0, element: marker.getElement()}]);

		marker.setLatLng([0, 90]);
		const moved = positionOf(marker.getElement());
		check.near(moved.x, 576, 1e-6);
		check.equal(marker.getLatLng().lng, 90);
		check.equal(pane.children.length, 1);

		marker.setOpacity(0.4);
		check.near(Number(marker.getElement().style.opacity), 0.4, 1e-9);

		// A CRS without horizontal wrapping ignores repeatWorld and stays a single marker.
		const simple = createMap(env, {width: 800, height: 400, crs: SimpleCRS});
		const flat = new Marker([0, 0], {icon: makeIcon(), repeatWorld: true}).addTo(simple.map);
		check.equal(simple.map.getPane('markerPane').children.length, 1);
		check.equal(flat.getWorldCopies().length, 1);
		check.equal(flat.getWorldCopies()[0].worldOffset, 0);
		simple.map.panBy([100, 0], {animate: false});
		check.near(flat.getLatLng().lng, 0, 1e-9);
		check.equal(simple.map.getPane('markerPane').children.length, 1);

		marker.remove();
		check.equal(pane.children.length, 0);
		check.equal(map.hasLayer(marker), false);
		map.remove();
		simple.map.remove();
	});

	await group('viewport', async () => {
		const {map} = createMap(env);
		const marker = new Marker([0, 90], {icon: makeIcon(), repeatWorld: true}).addTo(map);
		const pane = map.getPane('markerPane');

		// At zoom 0 the 1024px viewport fits the four anchors at x = 64, 320, 576, 832.
		check.deepEqual(offsets(marker), [-2, -1, 0, 1]);
		const list = marker.getWorldCopies();
		check.equal(list.length, 4);
		check.equal(pane.children.length, 4);
		for (const copy of list) {
			check.ok(copy.element.parentNode === pane);
			const p = positionOf(copy.element);
			check.near(p.x, 576 + copy.worldOffset * WORLD_PERIOD_Z0, 1e-6);
			check.near(p.y, 256, 1e-6);
		}

		// Half-open horizontal interval: anchor exactly on the left edge is kept, exactly on the right is not.
		const leftEdge = createMap(env, {width: 1024, height: 512});
		const atLeft = new Marker([0, -720], {icon: makeIcon(), repeatWorld: true}).addTo(leftEdge.map);
		check.deepEqual(offsets(atLeft), [0, 1, 2, 3]);
		check.equal(copyOf(atLeft, 0), atLeft.getElement());
		check.near(positionOf(atLeft.getElement()).x, 0, 1e-6);
		leftEdge.map.remove();

		const rightEdge = createMap(env, {width: 1024, height: 512});
		const atRight = new Marker([0, 720], {icon: makeIcon(), repeatWorld: true}).addTo(rightEdge.map);
		check.deepEqual(offsets(atRight), [-4, -3, -2, -1]);
		check.equal(copyOf(atRight, 0), null); // the offset-0 primary sits exactly at the excluded right edge
		rightEdge.map.remove();

		// Panning one world shifts the offset set; copies still visible keep their DOM nodes.
		const before = new Map(marker.getWorldCopies().map(c => [c.worldOffset, c.element]));
		map.panBy([WORLD_PERIOD_Z0, 0], {animate: false});
		check.deepEqual(offsets(marker), [-1, 0, 1, 2]);
		for (const k of [-1, 0, 1]) {
			check.equal(copyOf(marker, k), before.get(k));
		}
		check.equal(isChildOf(pane, before.get(-2)), false);
		check.equal(pane.children.length, 4);
		check.notEqual(copyOf(marker, 2), before.get(-2));

		// Zoom changes the period (512px at zoom 1) and re-syncs immediately; the surviving k=1 DOM is reused.
		const k1BeforeZoom = copyOf(marker, 1);
		map.setZoom(1);
		check.deepEqual(offsets(marker), [0, 1]);
		check.equal(copyOf(marker, 1), k1BeforeZoom);
		check.near(positionOf(copyOf(marker, 0)).x, 128, 1e-6);
		check.near(positionOf(copyOf(marker, 1)).x, 640, 1e-6);

		// Container width changes (with invalidateSize, as the ResizeObserver path would call) reconcile again.
		const resize = createMap(env, {width: 800, height: 400});
		const wide = new Marker([0, 0], {icon: makeIcon(), repeatWorld: true}).addTo(resize.map);
		check.deepEqual(offsets(wide), [-1, 0, 1]);
		const widthBefore = new Map(wide.getWorldCopies().map(c => [c.worldOffset, c.element]));
		env.box(resize.host, 1400, 400);
		resize.map.invalidateSize();
		check.equal(resize.map.getSize().x, 1400);
		check.deepEqual(offsets(wide), [-2, -1, 0, 1, 2]);
		for (const k of [-1, 0, 1]) {
			check.equal(copyOf(wide, k), widthBefore.get(k));
		}
		check.equal(resize.map.getPane('markerPane').children.length, 5);

		map.remove();
		resize.map.remove();
	});

	await group('events', async () => {
		const {map} = createMap(env);
		const marker = new Marker([0, 90], {
			icon: makeIcon({popupAnchor: [0, -14]}),
			repeatWorld: true
		}).bindPopup('World marker');
		marker.addTo(map);

		const clicks = [];
		marker.on('click', e => clicks.push(e));

		const clickedOffset = 1;
		const clicked = copyOf(marker, clickedOffset);
		check.ok(clicked);
		const clickedPos = positionOf(clicked);

		dispatch(env, clicked, 'click', {detail: 1, clientX: clickedPos.x, clientY: clickedPos.y});

		check.equal(clicks.length, 1);
		check.equal(clicks[0].target, marker);
		check.equal(clicks[0].sourceTarget, marker);
		check.ok(marker.isPopupOpen());

		const popup = marker.getPopup();
		check.ok(popup.isOpen());
		// the popup opened in the clicked world: business longitude + one wrap period
		check.near(popup.getLatLng().lng, marker.getLatLng().lng + 360 * clickedOffset, 1e-6);
		check.near(popup.getLatLng().lat, 0, 1e-9);

		const popupPos = positionOf(popup.getElement());
		check.near(popupPos.x, clickedPos.x, 1e-6);
		check.near(popupPos.y, clickedPos.y - 14, 1e-6); // icon popupAnchor

		// A later setLatLng keeps the popup anchored to that same world offset.
		marker.setLatLng([0, 120]);
		check.ok(popup.isOpen());
		check.near(popup.getLatLng().lng, 120 + 360, 1e-6);
		const k1AfterMove = copyOf(marker, 1);
		check.near(positionOf(popup.getElement()).x, positionOf(k1AfterMove).x, 1e-6);
		check.near(positionOf(popup.getElement()).y, positionOf(k1AfterMove).y - 14, 1e-6);
		check.equal(map.getPane('popupPane').children.length, 1);
		check.equal(map._popup, popup);

		// Clicking another circle after closing fires the same single Marker click and opens in that world
		// (the business longitude was moved to 120 by the setLatLng above, so offset -2 is 120 - 720).
		marker.closePopup();
		check.equal(marker.isPopupOpen(), false);
		const other = copyOf(marker, -2);
		dispatch(env, other, 'click', {detail: 1});
		check.equal(clicks.length, 2);
		check.equal(clicks[1].target, marker);
		check.ok(marker.isPopupOpen());
		check.near(marker.getPopup().getLatLng().lng, 120 - 720, 1e-6);

		map.remove();
	});

	await group('drag', async () => {
		// Dragging from a non-primary copy updates the unique business LatLng without the period offset.
		const {map} = createMap(env);
		const marker = new Marker([0, 90], {
			icon: makeIcon(),
			repeatWorld: true,
			draggable: true
		}).addTo(map);
		const counts = eventCounter(marker);

		const grabbedOffset = 1;
		const grabbed = copyOf(marker, grabbedOffset);
		check.ok(grabbed);
		let heldWhileDragging = false;
		let dragLockElement = null;
		marker.on('drag', () => {
			heldWhileDragging = isChildOf(map.getPane('markerPane'), grabbed);
			dragLockElement = Draggable._dragging?._element || null;
		});

		dragCopy(env, marker, grabbedOffset, -500, 0, 5);

		check.equal(counts.movestart, 1);
		check.equal(counts.dragstart, 1);
		check.ok(counts.move >= 3);
		check.equal(counts.move, counts.drag);
		check.equal(counts.moveend, 1);
		check.equal(counts.dragend, 1);
		check.equal(Draggable._dragging, false);
		check.ok(heldWhileDragging, 'grabbed copy stays in the pane for the whole drag');
		check.equal(dragLockElement, grabbed, 'the grabbed DOM owned the drag lock');

		// The business coordinate is the unshifted position (≈ lng -613.125), never the copy's shifted one.
		check.near(marker.getLatLng().lng, -613.125, 1e-3);
		const grabbedPos = positionOf(grabbed);
		const businessAnchor = grabbedPos.subtract({x: WORLD_PERIOD_Z0 * grabbedOffset, y: 0});
		const expectedBusiness = map.layerPointToLatLng(businessAnchor);
		check.near(marker.getLatLng().lng, expectedBusiness.lng, 1e-6);

		// Every surviving copy follows the single business position with its integer period shift.
		const primaryPos = positionOf(marker.getElement());
		for (const copy of marker.getWorldCopies()) {
			check.near(positionOf(copy.element).x, primaryPos.x + copy.worldOffset * WORLD_PERIOD_Z0, 1e-6);
			check.near(positionOf(copy.element).y, primaryPos.y, 1e-6);
		}
		check.equal(copyOf(marker, grabbedOffset), grabbed);

		// Crossing the antimeridian in the other direction: business longitude passes +180 unwrapped.
		const dateline = createMap(env);
		const nearLine = new Marker([0, 178], {icon: makeIcon(), repeatWorld: true, draggable: true}).addTo(dateline.map);
		const dc = eventCounter(nearLine);
		const rightCopy = copyOf(nearLine, 1);
		check.deepEqual(offsets(nearLine), [-2, -1, 0, 1]);
		dragCopy(env, nearLine, 1, 60, 0, 4);
		check.ok(nearLine.getLatLng().lng > 180, `business lng crossed the dateline: ${nearLine.getLatLng().lng}`);
		check.equal(dc.movestart, 1);
		check.equal(dc.dragstart, 1);
		check.equal(dc.moveend, 1);
		check.equal(dc.dragend, 1);
		check.equal(Draggable._dragging, false);
		for (const copy of nearLine.getWorldCopies()) {
			const p = positionOf(copy.element);
			check.near(p.x, positionOf(nearLine.getElement()).x + copy.worldOffset * WORLD_PERIOD_Z0, 1e-6);
		}
		dateline.map.remove();
		map.remove();

		// autoPan: dragging a copy into the padded edge pans the map through the real rAF loop while the
		// same drag session stays alive and still emits exactly one terminal event pair.
		const auto = createMap(env, {width: 600, height: 400});
		const autoMarker = new Marker([0, 0], {
			icon: makeIcon(),
			repeatWorld: true,
			draggable: true,
			autoPan: true,
			autoPanPadding: [20, 20],
			autoPanSpeed: 10
		}).addTo(auto.map);
		const ac = eventCounter(autoMarker);
		const autoEl = copyOf(autoMarker, 1);
		check.ok(autoEl);
		const autoHeld = {value: false};
		autoMarker.on('drag', () => { autoHeld.value = isChildOf(auto.map.getPane('markerPane'), autoEl); });

		pointer(env, autoEl, 'pointerdown', {x: 300, y: 200, buttons: 1});
		for (let i = 1; i <= 6; i++) {
			pointer(env, autoEl, 'pointermove', {x: 300 + 20 * i, y: 200, buttons: 1});
		}
		for (let i = 0; i < 5; i++) { env.frame(); }
		check.ok(auto.map.getCenter().lng > 50, `autoPan moved the map: ${auto.map.getCenter().lng}`);
		check.ok(autoHeld.value, 'grabbed copy stays mounted while autoPan runs');
		pointer(env, autoEl, 'pointerup', {x: 420, y: 200, buttons: 0});
		env.frame();

		check.equal(ac.movestart, 1);
		check.equal(ac.dragstart, 1);
		check.equal(ac.moveend, 1);
		check.equal(ac.dragend, 1);
		check.equal(Draggable._dragging, false);
		auto.map.remove();
	});

	await group('lifecycle', async () => {
		const {map} = createMap(env);
		const marker = new Marker([0, 0], {icon: makeIcon(), repeatWorld: true, draggable: true}).addTo(map);
		check.deepEqual(offsets(marker), [-2, -1, 0, 1]);

		// setLatLng syncs every copy (tuple order is [lat, lng]).
		marker.setLatLng([30, 20]);
		const base = positionOf(marker.getElement());
		check.near(marker.getLatLng().lat, 30, 1e-9);
		check.near(marker.getLatLng().lng, 20, 1e-9);
		for (const copy of marker.getWorldCopies()) {
			const p = positionOf(copy.element);
			check.near(p.x, base.x + copy.worldOffset * WORLD_PERIOD_Z0, 1e-6);
			check.near(p.y, base.y, 1e-6);
		}

		// setOpacity and setZIndexOffset reach all copies.
		marker.setOpacity(0.35);
		for (const copy of marker.getWorldCopies()) {
			check.near(Number(copy.element.style.opacity), 0.35, 1e-9);
		}
		marker.setZIndexOffset(123);
		check.equal(marker.options.zIndexOffset, 123);
		for (const copy of marker.getWorldCopies()) {
			check.equal(copy.element.style.zIndex, String(marker._zIndex));
		}

		// setIcon rebuilds/refreshers all copies from the new icon.
		marker.setIcon(makeIcon({html: 'NEW'}));
		check.equal(map.getPane('markerPane').children.length, 4);
		for (const copy of marker.getWorldCopies()) {
			check.ok(copy.element.innerHTML.includes('NEW'), `copy ${copy.worldOffset} uses the new icon`);
		}

		// Removal releases copies, interactive targets and the drag lock; re-adding the same Layer rebinds once.
		let clickCalls = 0;
		const onClick = () => { clickCalls++; };
		marker.on('click', onClick);

		const oldElements = marker.getWorldCopies().map(c => c.element);
		for (const el of oldElements) {
			check.equal(map._targets[el._leaflet_id], marker);
		}

		marker.remove();
		check.equal(map.hasLayer(marker), false);
		check.equal(map.getPane('markerPane').children.length, 0);
		check.equal(marker.dragging, undefined);
		for (const el of oldElements) {
			check.equal(map._targets[el._leaflet_id], undefined);
			check.equal(isChildOf(map.getPane('markerPane'), el), false);
		}

		marker.addTo(map);
		check.equal(map.hasLayer(marker), true);
		const readded = marker.getWorldCopies();
		check.equal(readded.length, 4);
		for (const copy of readded) {
			check.equal(map._targets[copy.element._leaflet_id], marker);
			// exactly one Draggable pointerdown binding per fresh copy element
			check.equal(copy.element.__handlers?.pointerdown?.length || 0, 1);
		}

		const readdedClickTarget = copyOf(marker, 1);
		dispatch(env, readdedClickTarget, 'click', {detail: 1});
		check.equal(clickCalls, 1); // the single marker listener fires once through the re-registered target

		// a drag after remove/re-add still produces one session and releases the lock
		const counts = eventCounter(marker);
		dragCopy(env, marker, 0, 80, 0, 3);
		check.equal(counts.dragstart, 1);
		check.equal(counts.dragend, 1);
		check.equal(Draggable._dragging, false);

		map.remove();

		// Programmatic remove in the middle of a copy drag fully ends and releases the session, and the
		// same marker can be added back and interacted with again.
		const lifecycle = createMap(env);
		const doomed = new Marker([0, 0], {icon: makeIcon(), repeatWorld: true, draggable: true})
			.addTo(lifecycle.map);
		const doomedEl = copyOf(doomed, 1);
		pointer(env, doomedEl, 'pointerdown', {x: 200, y: 200, buttons: 1});
		pointer(env, doomedEl, 'pointermove', {x: 260, y: 200, buttons: 1});
		check.equal(Draggable._dragging?._element, doomedEl);
		doomed.remove();
		env.frame();
		check.equal(Draggable._dragging, false);
		check.equal(lifecycle.map.getPane('markerPane').children.length, 0);

		doomed.addTo(lifecycle.map);
		check.equal(doomed.getWorldCopies().length, 4);
		const after = copyOf(doomed, 1);
		const clicksAfter = [];
		doomed.on('click', e => clicksAfter.push(e));
		dispatch(env, after, 'click', {detail: 1});
		check.equal(clicksAfter.length, 1);
		check.equal(clicksAfter[0].target, doomed);
		lifecycle.map.remove();
	});
}
