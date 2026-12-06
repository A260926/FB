/**
 * GridEngine
 *
 * Pure, dependency-free geometry + seam-selection core for Sortable's
 * explicit `grid` mode.
 *
 * The engine knows nothing about the DOM or a clock: callers supply fixed
 * geometry snapshots (screen rectangles of the currently visible cards, in
 * *layout* coordinates — CSS transforms from FLIP animations must be removed
 * before measuring) and a drag-center point. It returns the legal insertion
 * seam (an anchor in DOM order) that should be committed.
 *
 * Stability model
 * ---------------
 * Seams are built from visual rows clustered out of card rectangles. A seam
 * owns a boundary segment (the gap between its DOM neighbours) and a hit
 * zone. Once a seam is committed the boundary reference captured *before*
 * the insertion is frozen. While the drag center stays inside that frozen
 * reference exit band the active seam is kept, even if the freshly measured
 * layout (which now contains the drag placeholder and any reflow it caused)
 * would suggest another seam. Leaving a seam therefore always uses the
 * pre-entry reference boundary; the placeholder's own deformation can never
 * be read as the next crossing. Switching to a neighbour requires crossing
 * the inflated exit band, and seams next to spanning/tall cards get a larger
 * edge band so the selection cannot oscillate at a big card's edge.
 */

export const GRID_ENGINE_DEFAULTS = {
	// px: |rect.top - rowTop| within which two cards are considered the same
	// visual row (grid track tops are exact, this only absorbs rounding).
	topEpsilon: 8,

	// px: base extension of a seam hit zone / boundary band.
	zonePadding: 18,

	// px: extra hysteresis added to the frozen exit band of an ordinary seam.
	hysteresis: 12,

	// px: extra hysteresis for seams adjacent to a card that spans columns /
	// rows or is materially taller than the row pitch (the "big card edge").
	edgeHysteresis: 22,

	// A card whose height exceeds rowPitch * ratio is treated as a tall card.
	edgeHeightRatio: 1.45,

	// Minimum inferred gap used when a row has no measurable adjacent gap.
	fallbackGap: 16
};


/**
 * Normalize a rect ({left,top,right,bottom} or {x,y,w,h}) to a common shape.
 * @param  {Object} rect
 * @return {Object}
 */
export function normalizeRect(rect) {
	if (!rect) return null;

	let x = rect.x != null ? rect.x : rect.left;
	let y = rect.y != null ? rect.y : rect.top;
	let w = rect.w != null ? rect.w : (rect.right - rect.left);
	let h = rect.h != null ? rect.h : (rect.bottom - rect.top);

	return {
		x,
		y,
		w,
		h,
		left: x,
		top: y,
		right: x + w,
		bottom: y + h,
		cx: x + w / 2,
		cy: y + h / 2
	};
}


function median(values) {
	let arr = values.filter(v => isFinite(v) && v > 0).sort((a, b) => a - b);
	if (!arr.length) return 0;
	let mid = Math.floor(arr.length / 2);
	return arr.length % 2 ? arr[mid] : (arr[mid - 1] + arr[mid]) / 2;
}


/**
 * Cluster card rectangles into visual rows using their top edge (grid items
 * that start on the same track share their top). Spanning cards keep the top
 * of the row they start in and are flagged via their geometry/span hints.
 *
 * @param  {Array<Object>} cards  `{id, domIndex, rect, spanCols?, spanRows?}`
 * @param  {Object}        options
 * @return {Array<Object>} rows ordered top-to-bottom, cards ordered x-wise
 */
export function buildVisualRows(cards, options = {}) {
	const opts = Object.assign({}, GRID_ENGINE_DEFAULTS, options);

	const sorted = cards
		.map(card => ({ card, rect: normalizeRect(card.rect) }))
		.sort((a, b) => (a.rect.top - b.rect.top) || (a.rect.left - b.rect.left));

	const rows = [];

	sorted.forEach(({ card, rect }) => {
		let row = null;

		for (let i = 0; i < rows.length; i++) {
			if (Math.abs(rows[i].anchorTop - rect.top) <= opts.topEpsilon) {
				row = rows[i];
				break;
			}
		}

		if (!row) {
			row = {
				id: 'grid-row-' + rows.length,
				anchorTop: rect.top,
				top: rect.top,
				bottom: rect.bottom,
				left: rect.left,
				right: rect.right,
				cards: []
			};
			rows.push(row);
		}

		row.cards.push({ card, rect });
		row.top = Math.min(row.top, rect.top);
		row.bottom = Math.max(row.bottom, rect.bottom);
		row.left = Math.min(row.left, rect.left);
		row.right = Math.max(row.right, rect.right);
	});

	// Row pitch from distinct track tops.
	const tops = rows.map(row => row.anchorTop).sort((a, b) => a - b);
	const topDiffs = [];
	for (let i = 1; i < tops.length; i++) {
		const d = tops[i] - tops[i - 1];
		if (d > 1) topDiffs.push(d);
	}
	const rowPitch = median(topDiffs) || median(cards.map(c => normalizeRect(c.rect).h)) || opts.fallbackGap;

	rows.forEach((row, rowIndex) => {
		row.cards.sort((a, b) => a.rect.left - b.rect.left);
		row.pitch = rowPitch;
		row.centerY = (row.top + row.bottom) / 2;
		row.index = rowIndex;
	});

	return rows;
}


/**
 * Infer the median horizontal gap between physically adjacent cards that
 * share a row.
 */
function inferColumnGap(rows, fallback) {
	const gaps = [];
	rows.forEach(row => {
		for (let i = 1; i < row.cards.length; i++) {
			const a = row.cards[i - 1].rect;
			const b = row.cards[i].rect;
			const gap = b.left - a.right;
			if (gap > -2 && gap < 200) gaps.push(gap);
		}
	});
	return median(gaps) || fallback;
}


/**
 * Distance from point p to segment a-b.
 */
export function distanceToSegment(p, a, b) {
	const vx = b.x - a.x;
	const vy = b.y - a.y;
	const lenSq = vx * vx + vy * vy;

	let t = lenSq ? ((p.x - a.x) * vx + (p.y - a.y) * vy) / lenSq : 0;
	t = Math.max(0, Math.min(1, t));

	const qx = a.x + t * vx;
	const qy = a.y + t * vy;
	return Math.hypot(p.x - qx, p.y - qy);
}


/**
 * Distance from point p to an axis-aligned rect (0 when inside).
 */
export function distanceToRect(p, r) {
	const dx = Math.max(r.x - p.x, 0, p.x - (r.x + r.w));
	const dy = Math.max(r.y - p.y, 0, p.y - (r.y + r.h));
	return Math.hypot(dx, dy);
}


/**
 * Convert a seam boundary descriptor into its two segment endpoints.
 */
export function boundarySegment(boundary) {
	if (boundary.axis === 'v') {
		return [
			{ x: boundary.at, y: boundary.from },
			{ x: boundary.at, y: boundary.to }
		];
	}
	return [
		{ x: boundary.from, y: boundary.at },
		{ x: boundary.to, y: boundary.at }
	];
}


function pointInRect(p, r) {
	return p.x >= r.x && p.x <= r.x + r.w && p.y >= r.y && p.y <= r.y + r.h;
}


function isLargeCard(entry, rowPitch, opts) {
	const card = entry.card;
	const rect = entry.rect;
	if ((card.spanCols || 1) >= 2 || (card.spanRows || 1) >= 2) return true;
	return rect.h > rowPitch * opts.edgeHeightRatio;
}


/**
 * Build the ordered list of legal insertion seams for a snapshot.
 *
 * Seam `i` (0..others.length) means "put the dragged card immediately before
 * `others[i]`" (`before:<id>`) for i < others.length, or "append at the end"
 * (`end`) for the last slot. `others` are the visible draggable cards in DOM
 * order with the dragged card filtered out, so seam identity is anchored to
 * stable DOM elements rather than mouse coordinates or a previous sibling.
 *
 * @param  {Object} snapshot `{direction:'ltr'|'rtl', container:Rect, cards:[CardGeom], dragId}`
 * @param  {Object} options
 * @return {{seams:Array, rows:Array, rowByCard:Map}}
 */
export function buildGridSeams(snapshot, options = {}) {
	const opts = Object.assign({}, GRID_ENGINE_DEFAULTS, options);
	const direction = snapshot.direction === 'rtl' ? 'rtl' : 'ltr';
	const container = normalizeRect(snapshot.container) || { x: 0, y: 0, w: 0, h: 0 };
	const cards = (snapshot.cards || []).map(card => Object.assign({}, card, { rect: normalizeRect(card.rect) }));
	const dragId = snapshot.dragId == null ? null : snapshot.dragId;

	const rows = buildVisualRows(cards, opts);
	const rowByCard = new Map();
	rows.forEach(row => row.cards.forEach(entry => rowByCard.set(entry.card.id, row)));

	const gapX = inferColumnGap(rows, opts.fallbackGap);
	const gapY = gapX; // grid gaps are usually uniform; row pitch minus heights is unreliable with spans

	// Cards in DOM order, excluding the dragged one for slot enumeration.
	// Seam identity is anchored to the remaining cards (`before:<id>` / `end`).
	const others = cards.filter(card => card.id !== dragId);
	const cardIndexById = new Map(cards.map((card, i) => [card.id, i]));
	const seams = [];

	for (let i = 0; i <= others.length; i++) {
		const next = i < others.length ? others[i] : null;

		// Geometry neighbours come from the FULL current DOM sequence: when
		// the dragged placeholder already occupies this slot, it is the
		// immediate predecessor and its rect defines the reference gap. This
		// is what makes the initial active reference and post-commit marker
		// line up with the real layout.
		let geomPrev = null;
		if (next) {
			const fullIndex = cardIndexById.get(next.id);
			if (fullIndex > 0) geomPrev = cards[fullIndex - 1];
		} else if (cards.length) {
			geomPrev = cards[cards.length - 1];
		}

		const id = next ? 'before:' + next.id : 'end';

		seams.push(makeSeam({
			id,
			index: i,
			prev: geomPrev,
			next,
			direction,
			container,
			rows,
			rowByCard,
			gapX,
			gapY,
			opts,
			isLarge: (card) => {
				if (!card) return false;
				const row = rowByCard.get(card.id);
				const entry = row && row.cards.find(e => e.card.id === card.id);
				return entry ? isLargeCard(entry, row.pitch, opts) : ((card.spanCols || 1) >= 2 || (card.spanRows || 1) >= 2);
			}
		}));
	}

	return { seams, rows, rowByCard };
}


function makeSeam(ctx) {
	const { id, index, prev, next, direction, container, rowByCard, gapX, gapY, opts, isLarge } = ctx;

	const prevRow = prev ? rowByCard.get(prev.id) : null;
	const nextRow = next ? rowByCard.get(next.id) : null;
	const sameRow = !!(prev && next && prevRow && nextRow && prevRow.id === nextRow.id);

	// Spanning / tall neighbours widen the hysteresis band.
	const edgeCardIds = [prev, next].filter(c => c && isLarge(c)).map(c => c.id);
	const edge = edgeCardIds.length > 0;
	const exitBand = opts.zonePadding + (edge ? opts.edgeHysteresis : opts.hysteresis);

	let descriptor;

	if (sameRow && intervalsDisjointAlongX(prev.rect, next.rect)) {
		// ── Intra-row column gap: vertical boundary segment ──────────────
		const a = Math.min(prev.rect.right, next.rect.right); // right edge of the left projection
		const b = Math.max(prev.rect.left, next.rect.left);  // left edge of the right projection
		const at = (a + b) / 2;
		const gapWidth = Math.max(0, b - a);

		// Shared vertical extent of the two neighbours (where they are side by
		// side); fall back to the union for unusual alignments.
		let y0 = Math.max(prev.rect.top, next.rect.top);
		let y1 = Math.min(prev.rect.bottom, next.rect.bottom);
		if (y1 <= y0) {
			y0 = Math.min(prev.rect.top, next.rect.top);
			y1 = Math.max(prev.rect.bottom, next.rect.bottom);
		}

		const halfWidth = opts.zonePadding + gapWidth / 2;
		descriptor = {
			kind: 'column',
			anchor: { x: at, y: (y0 + y1) / 2 },
			boundary: { axis: 'v', at, from: y0, to: y1 },
			band: { y0: prevRow.top - gapY / 2, y1: prevRow.bottom + gapY / 2 },
			zone: {
				x: at - halfWidth,
				y: y0 - opts.zonePadding,
				w: halfWidth * 2,
				h: (y1 - y0) + opts.zonePadding * 2
			}
		};
	} else if (next && !prev) {
		// ── First slot: outer leading edge of the first card's row ───────
		const row = nextRow;
		const rtl = direction === 'rtl';
		const at = rtl ? row.right + gapX / 2 : row.left - gapX / 2;
		const y0 = row.top;
		const y1 = row.bottom;
		const halfWidth = opts.zonePadding + gapX / 2;

		descriptor = {
			kind: 'start-edge',
			anchor: { x: at, y: (y0 + y1) / 2 },
			boundary: { axis: 'v', at, from: y0, to: y1 },
			band: { y0: row.top - gapY / 2, y1: row.bottom + gapY / 2 },
			zone: {
				x: at - halfWidth,
				y: y0 - opts.zonePadding,
				w: halfWidth * 2,
				h: (y1 - y0) + opts.zonePadding * 2
			}
		};
	} else if (next) {
		// ── Slot before a card that starts (or belongs to) another row: the
		// seam is the row-wrap boundary at the leading edge of next's row ──
		const row = nextRow;
		const rtl = direction === 'rtl';

		// Horizontal segment in the gap just above the next row, spanning the
		// row's width (the wrap slot belongs to the whole row transition).
		const lineY = next.rect.top - gapY / 2;
		const x0 = Math.min(row.left, container.left) - gapX / 2;
		const x1 = Math.max(row.right, container.right) + gapX / 2;
		const halfHeight = opts.zonePadding + gapY / 2;

		descriptor = {
			kind: 'row-break',
			anchor: { x: next.rect.cx, y: lineY },
			boundary: { axis: 'h', at: lineY, from: x0, to: x1 },
			// This seam inserts at the START of the next row, so its row
			// territory is that next row's band (not the gap line alone).
			band: { y0: row.top - gapY / 2, y1: row.bottom + gapY / 2 },
			zone: {
				x: x0 - opts.zonePadding,
				y: lineY - halfHeight,
				w: (x1 - x0) + opts.zonePadding * 2,
				h: halfHeight * 2
			},
			// The visual insertion point is the leading slot of the new row.
			leadPoint: {
				x: rtl ? row.right + gapX / 2 : row.left - gapX / 2,
				y: next.rect.cy
			}
		};
	} else {
		// ── End slot: outer trailing edge of the last card's row ──────────
		const row = prevRow;
		const rtl = direction === 'rtl';
		const at = rtl ? row.left - gapX / 2 : row.right + gapX / 2;
		const y0 = row.top;
		const y1 = row.bottom;
		const halfWidth = opts.zonePadding + gapX / 2;

		descriptor = {
			kind: 'end-edge',
			anchor: { x: at, y: (y0 + y1) / 2 },
			boundary: { axis: 'v', at, from: y0, to: y1 },
			band: { y0: row.top - gapY / 2, y1: row.bottom + gapY / 2 },
			zone: {
				x: at - halfWidth,
				y: y0 - opts.zonePadding,
				w: halfWidth * 2,
				h: (y1 - y0) + opts.zonePadding * 2
			}
		};
	}

	return Object.assign({
		id,
		index,
		edge,
		edgeCardIds,
		exitBand,
		ref: null,
		// Vertical band of the visual row this seam serves. Scoring uses it to
		// keep a pointer inside a row from being claimed by the horizontal
		// wrap boundary of the row below (whose segment spans full width).
		band: descriptor.band || null
	}, descriptor);
}


function intervalsDisjointAlongX(a, b) {
	// True when the two x-projections are separated by a gap (a small
	// tolerance absorbs sub-pixel rounding). The gap may be wide because the
	// drag placeholder sits between the DOM neighbours.
	return Math.max(a.left, b.left) > Math.min(a.right, b.right) + 1;
}


/**
 * Freeze the geometry of a seam as the reference used while it is active.
 * The snapshot must be the one measured *before* the committing insertion.
 */
export function freezeSeamRef(seam, options) {
	const opts = Object.assign({}, GRID_ENGINE_DEFAULTS, options);
	return {
		id: seam.id,
		kind: seam.kind,
		boundary: {
			axis: seam.boundary.axis,
			at: seam.boundary.at,
			from: seam.boundary.from,
			to: seam.boundary.to
		},
		zone: Object.assign({}, seam.zone),
		anchor: Object.assign({}, seam.anchor),
		exitBand: seam.exitBand || (opts.zonePadding + (seam.edge ? opts.edgeHysteresis : opts.hysteresis)),
		edge: !!seam.edge
	};
}


/**
 * Stateful seam selector with sticky hysteresis.
 */
export class GridEngine {
	constructor(options) {
		this.options = Object.assign({}, GRID_ENGINE_DEFAULTS, options);
		this.snapshot = null;
		this.seams = [];
		this.rows = [];
		this.active = null; // { id, index, ref }
		this.history = [];  // committed seam ids (for diagnostics/tests)
		this.lastDecision = null;
	}

	/** Replace the geometry snapshot and rebuild candidate seams. */
	update(snapshot) {
		this.snapshot = snapshot;
		const built = buildGridSeams(snapshot, this.options);
		this.seams = built.seams;
		this.rows = built.rows;
		return this.seams;
	}

	/**
	 * Set the initial active seam to the dragged card's current DOM slot,
	 * freezing the reference geometry from the current (pre-drag-move) layout.
	 */
	initializeDrag(dragId) {
		if (!this.snapshot) return null;

		const cards = this.snapshot.cards || [];
		const dragIndex = cards.findIndex(c => c.id === dragId);
		const others = cards.filter(c => c.id !== dragId);
		let slot;

		if (dragIndex === -1) {
			// Drag is not (yet) inside this container (cross-list target).
			slot = null;
		} else {
			// Number of non-drag cards preceding the drag in DOM order.
			slot = cards.slice(0, dragIndex).filter(c => c.id !== dragId).length;
		}

		if (slot == null) {
			this.active = null;
			return null;
		}

		const seamId = slot < others.length ? 'before:' + others[slot].id : 'end';
		const seam = this.seams.find(s => s.id === seamId) || this.seams[slot];
		if (!seam) return null;

		this.active = { id: seam.id, index: seam.index, ref: freezeSeamRef(seam, this.options) };
		this.history = [seam.id];
		return this.active;
	}

	/**
	 * Evaluate a drag-center point.
	 * @return {Object|null} decision `{id,index,kind,state:'enter'|'stable'|'switch'|'hold',x,y,seam}`
	 */
	resolve(x, y) {
		const p = { x, y };

		if (!this.seams.length) {
			this.lastDecision = null;
			return null;
		}

		const scored = this.seams
			.map(seam => ({ seam, score: this._score(seam, p) }))
			.sort((a, b) => a.score - b.score);

		const best = scored[0].seam;

		if (this.active) {
			const ref = this.active.ref;

			// Stability rule: the active seam owns the pointer while the
			// center remains inside its FROZEN reference exit band. The frozen
			// geometry predates the insertion, so post-insertion reflow /
			// placeholder deformation cannot kick us out.
			if (this._insideReferenceExit(p, ref)) {
				return this._decision(this.active.id, 'stable', p, best);
			}

			// The center crossed the reference boundary with hysteresis.
			if (best.id !== this.active.id && this._isTargetPlausible(best, p)) {
				return this._decision(best.id, 'switch', p, best);
			}

			// The nearest seam is still the active one (or no target is
			// plausible): keep the committed position.
			return this._decision(this.active.id, 'stable', p, best);
		}

		if (this._isTargetPlausible(best, p)) {
			return this._decision(best.id, 'enter', p, best);
		}

		return null;
	}

	/**
	 * Confirm that a decision was committed to the DOM. The reference for the
	 * new active seam is frozen from the PRE-insertion seam descriptor (the
	 * engine's current seams were built from the pre snapshot).
	 */
	commit(decision, preSnapshot) {
		const seam = this.seams.find(s => s.id === decision.id) ||
			(preSnapshot && buildGridSeams(preSnapshot, this.options).seams.find(s => s.id === decision.id));

		if (!seam) return this.active;

		this.active = {
			id: seam.id,
			index: seam.index,
			ref: freezeSeamRef(seam, this.options)
		};

		if (this.history[this.history.length - 1] !== seam.id) {
			this.history.push(seam.id);
		}
		return this.active;
	}

	reset() {
		this.active = null;
		this.history = [];
		this.lastDecision = null;
	}

	getActiveId() {
		return this.active ? this.active.id : null;
	}

	// ── internals ──────────────────────────────────────────────────────────

	_score(seam, p) {
		const [a, b] = boundarySegment(seam.boundary);
		const dBoundary = distanceToSegment(p, a, b);

		const dZone = distanceToRect(p, seam.zone);

		// Strong row-territory preference: a seam serves one visual row; a
		// pointer well outside that row's band should not be claimed by the
		// seam (notably a full-width row-break line).
		let dBand = 0;
		if (seam.band) {
			dBand = Math.max(seam.band.y0 - p.y, 0, p.y - seam.band.y1);
		}

		// Boundary proximity is the primary signal; zone containment breaks
		// ties and keeps strips that span a whole row transition competitive.
		return dBoundary + dZone * 0.25 + dBand * 2;
	}

	_insideReferenceExit(p, ref) {
		const [a, b] = boundarySegment(ref.boundary);

		// Generous band around the frozen boundary segment.
		if (distanceToSegment(p, a, b) <= ref.exitBand) return true;

		// Also stay while inside the frozen hit zone (expanded by hysteresis).
		const z = ref.zone;
		const expanded = {
			x: z.x - this.options.hysteresis,
			y: z.y - this.options.hysteresis,
			w: z.w + this.options.hysteresis * 2,
			h: z.h + this.options.hysteresis * 2
		};
		return pointInRect(p, expanded);
	}

	_isTargetPlausible(seam, p) {
		// Any seam is a legal DOM slot; this only rejects points far outside
		// the grid area (e.g. stray coordinates before a drag starts).
		const reach = this.options.zonePadding + 220;
		const [a, b] = boundarySegment(seam.boundary);
		return distanceToRect(p, seam.zone) <= reach || distanceToSegment(p, a, b) <= reach;
	}

	_decision(id, state, p, best) {
		const seam = this.seams.find(s => s.id === id) || best;
		const decision = {
			id,
			index: seam ? seam.index : -1,
			kind: seam ? seam.kind : null,
			state,
			x: p.x,
			y: p.y,
			edge: seam ? seam.edge : false,
			seam
		};
		this.lastDecision = decision;
		return decision;
	}
}


/**
 * Compare two snapshots and report whether the committed insertion changed
 * the visual row packing (wrapping). Row assignment is keyed by card id and
 * compared on cluster anchors.
 */
export function detectWrap(preSnapshot, postSnapshot, options) {
	const preRows = buildVisualRows(preSnapshot.cards || [], options);
	const postRows = buildVisualRows(postSnapshot.cards || [], options);

	const preRowOf = new Map();
	preRows.forEach(row => row.cards.forEach(e => preRowOf.set(e.card.id, row.anchorTop)));
	const postRowOf = new Map();
	postRows.forEach(row => row.cards.forEach(e => postRowOf.set(e.card.id, row.anchorTop)));

	const moved = [];
	preRowOf.forEach((top, id) => {
		const postTop = postRowOf.get(id);
		if (postTop == null || Math.abs(postTop - top) > (options && options.topEpsilon || GRID_ENGINE_DEFAULTS.topEpsilon)) {
			moved.push(id);
		}
	});

	return {
		wrapped: preRows.length !== postRows.length || moved.length > 0,
		preRowCount: preRows.length,
		postRowCount: postRows.length,
		movedCards: moved
	};
}

export default GridEngine;
