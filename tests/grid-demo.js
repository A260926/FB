/*!
 * Grid mode example factory — shared by tests/grid.html (interactive demo)
 * and tests/grid-selftest.html (automated browser checks).
 *
 * It only wires the public Sortable options; all grid geometry / seam
 * decisions live in src/grid/ (bundled into ../Sortable.js).
 */
(function (global) {
	'use strict';

	var MAIN_CARDS = [
		{ id: 'g1', title: 'Overview', meta: '1 column', cls: '' },
		{ id: 'g2', title: 'Analytics', meta: 'span 2 columns', cls: 'grid-card--wide' },
		{ id: 'g3', title: 'Timeline', meta: '1 column', cls: '' },
		{ id: 'g4', title: 'Reports', meta: '1 column', cls: '' },
		{ id: 'g5', title: 'Team', meta: 'span 2 rows', cls: 'grid-card--tall' },
		{ id: 'g6', title: 'Messages', meta: '1 column', cls: '' },
		{ id: 'g7', title: 'Calendar', meta: 'span 2 columns', cls: 'grid-card--wide' },
		{ id: 'g8', title: 'Files', meta: '1 column', cls: '' },
		{ id: 'g9', title: 'Settings', meta: '1 column', cls: '' },
		{ id: 'g10', title: 'Alerts', meta: '1 column', cls: '' },
		{ id: 'g11', title: 'Search', meta: 'span 2 columns', cls: 'grid-card--wide' },
		{ id: 'g12', title: 'Archive', meta: '1 column', cls: '' }
	];

	var POOL_CARDS = [
		{ id: 'p1', title: 'Inbox', meta: 'pool', cls: '' },
		{ id: 'p2', title: 'Drafts', meta: 'span 2 columns', cls: 'grid-card--wide' },
		{ id: 'p3', title: 'Spam', meta: 'pool', cls: '' },
		{ id: 'p4', title: 'Trash', meta: 'pool', cls: '' }
	];

	function orderIds(board) {
		return Array.prototype.map.call(board.querySelectorAll('.grid-card[data-id]'), function (el) {
			return el.getAttribute('data-id');
		});
	}

	function buildCard(card) {
		var el = document.createElement('div');
		el.className = 'grid-card ' + (card.cls || '');
		el.setAttribute('data-id', card.id);
		el.innerHTML =
			'<span class="card-id">' + card.id + '</span>' +
			'<span class="card-title"></span>' +
			'<span class="card-meta">' + (card.meta || '') + '</span>';
		el.querySelector('.card-title').textContent = card.title;
		return el;
	}

	/**
	 * Create a grid workspace.
	 * @param {Object} opts
	 * @param {HTMLElement} opts.board      grid container
	 * @param {Array}       opts.cards      card descriptors
	 * @param {String}      [opts.group]    shared Sortable group (cross-list)
	 * @param {Object}      [opts.grid]     grid engine options
	 * @param {Number}      [opts.animation]
	 * @param {Function}    [opts.onEvent]  (name, evt) => void
	 */
	function createWorkspace(opts) {
		var board = opts.board;
		var cards = opts.cards || [];

		cards.forEach(function (card) {
			board.appendChild(buildCard(card));
		});

		function emit(name, evt) {
			if (typeof opts.onEvent === 'function') opts.onEvent(name, evt);
		}

		var sortable = new global.Sortable(board, {
			group: opts.group || 'grid-workspace',
			// The explicit grid sorting mode. `true` uses the default
			// geometry/hysteresis tuning; an object overrides it.
			grid: opts.grid !== undefined ? opts.grid : {
				hysteresis: 12,
				edgeHysteresis: 24,
				zonePadding: 18,
				topEpsilon: 8
			},
			animation: opts.animation != null ? opts.animation : 180,
			// Fallback pointer events make the demo work everywhere and are
			// what the automated browser checks drive with synthetic events.
			forceFallback: true,
			fallbackOnBody: true,
			ghostClass: 'grid-ghost',
			chosenClass: 'grid-chosen',
			dragClass: 'grid-drag',
			dataIdAttr: 'data-id',

			onStart: function (evt) { emit('start', evt); },
			onChange: function (evt) { emit('change', evt); },
			onUpdate: function (evt) { emit('update', evt); },
			onSort: function (evt) { emit('sort', evt); },
			onAdd: function (evt) { emit('add', evt); },
			onRemove: function (evt) { emit('remove', evt); },
			onEnd: function (evt) { emit('end', evt); },
			onCancel: function (evt) { emit('cancel', evt); }
		});

		return {
			sortable: sortable,
			board: board,
			getOrder: function () { return orderIds(board); },
			getCardEl: function (id) { return board.querySelector('.grid-card[data-id="' + id + '"]'); }
		};
	}

	global.GridDemo = {
		MAIN_CARDS: MAIN_CARDS,
		POOL_CARDS: POOL_CARDS,
		createWorkspace: createWorkspace,
		orderIds: orderIds,
		buildCard: buildCard
	};
})(typeof window !== 'undefined' ? window : globalThis);
