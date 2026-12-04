/**
 * Slot-mode browser suite for Sortable.
 *
 * Executed by `node support/browser.mjs target` in a real browser through the
 * CDP mouse driver. Also runnable under the jsdom verification harness with a
 * geometry/hit-test shim that feeds the same `drag` contract.
 *
 * The suite builds Web-Component-style fixtures: a host element with an open
 * shadow root containing named <slot> elements; the panels are real light-DOM
 * children of the host carrying `slot="<name>"` attributes. Undistributed
 * explanatory nodes stay in the host but never enter the logical lists.
 *
 * Coverage:
 *  - same host, two differently named slots (cross-list per spec)
 *  - cross-host lists, including moving the original node and rewriting slot
 *  - order / index semantics (all assigned elements vs draggable matches)
 *  - toArray / sort / closest with a distributed non-draggable element
 *  - empty named slot with min-height (append to target host end)
 *  - group rejection (put:false) and sort:false
 *  - group move clone (source keeps a copy with the source slot attribute)
 *  - revertOnSpill / removeOnSpill vs. legal drops
 *  - destroy -> cleanup -> recreate -> drag
 *  - a ordinary (non-slot) list as the control
 */

const COMMON_OPTIONS = {
	slotMode: true,
	draggable: '.card',
	forceFallback: true,
	supportPointer: false,
	animation: 0,
	scroll: false
};

const EVENT_TYPES = ['add', 'remove', 'update', 'sort', 'end', 'clone', 'spill', 'change'];

export async function run({ Sortable, check, drag }) {
	const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
	const area = document.getElementById('area');

	// ---------------------------------------------------------------------
	// Styling. Metrics are fixed and mirrored by the jsdom geometry shim.
	// ---------------------------------------------------------------------
	if (!document.getElementById('slot-mode-test-css')) {
		const style = document.createElement('style');
		style.id = 'slot-mode-test-css';
		style.textContent = `
html,body{margin:0;padding:0;}
#area{padding:10px;font:14px -apple-system,BlinkMacSystemFont,"Segoe UI",sans-serif;}
.slot-row{display:flex;flex-direction:row;gap:20px;align-items:flex-start;}
.slot-col{flex:0 0 auto;width:250px;}
.fx-host{display:block;width:250px;}
.col-head{font:bold 12px/1.5 sans-serif;color:#333;margin:2px 0;}
.card{height:40px;box-sizing:border-box;margin:0 0 6px;padding:0 10px;line-height:40px;
	background:#9cf;border:1px solid #369;border-radius:4px;font-size:13px;color:#000;
	white-space:nowrap;overflow:hidden;}
.card input.probe-input{width:110px;height:24px;line-height:24px;margin-left:8px;
	vertical-align:middle;box-sizing:border-box;}
.hint{height:26px;line-height:26px;box-sizing:border-box;margin:0 0 6px;padding:0 8px;
	font-size:12px;color:#444;background:#eee;border:1px dashed #999;border-radius:3px;}
.note{margin:6px 0;font-size:12px;color:#a33;line-height:1.4;}
.spill-zone{flex:0 0 auto;width:180px;height:180px;box-sizing:border-box;
	background:#fdecea;border:2px dashed #c62828;border-radius:6px;color:#b71c1c;
	font:bold 13px/1.5 sans-serif;padding:8px;}
.plain-list{display:block;width:220px;box-sizing:border-box;min-height:120px;
	background:#eee;border:1px solid #999;border-radius:4px;padding:6px;}
.plain-list .card{background:#bfe8c9;border-color:#2e7d32;}
`;
		document.head.appendChild(style);
	}

	// ---------------------------------------------------------------------
	// DOM / geometry helpers
	// ---------------------------------------------------------------------
	const $ = (selector, root = document) => root.querySelector(selector);
	const $$ = (selector, root = document) => Array.from(root.querySelectorAll(selector));

	const rectOf = (el) => el.getBoundingClientRect();
	const centerOf = (el) => {
		const r = rectOf(el);
		return { x: r.left + r.width / 2, y: r.top + r.height / 2 };
	};
	const topPoint = (el, inset = 6) => {
		const r = rectOf(el);
		return { x: r.left + r.width / 2, y: r.top + inset };
	};
	const bottomPoint = (el, inset = 6) => {
		const r = rectOf(el);
		return { x: r.left + r.width / 2, y: r.bottom - inset };
	};
	const rightPoint = (el, inset = 12) => {
		const r = rectOf(el);
		return { x: r.right - inset, y: r.top + r.height / 2 };
	};

	const slotIds = (slot) => Array.from(slot.assignedElements()).map((el) => el.dataset.id);
	const slotNodes = (slot) => Array.from(slot.assignedElements());
	const hostSequence = (host) => Array.from(host.children).map((el) => el.dataset.id || el.dataset.note || el.className);

	function card(id, slotName, label, withInput) {
		const el = document.createElement('div');
		el.className = 'card tool-card';
		el.dataset.id = id;
		el.setAttribute('slot', slotName);
		el.appendChild(document.createTextNode(label || id));
		if (withInput) {
			const input = document.createElement('input');
			input.className = 'probe-input';
			input.value = 'keep-me';
			input.dataset.probe = id;
			el.appendChild(input);
		}
		return el;
	}

	function hint(id, slotName, text) {
		const el = document.createElement('p');
		el.className = 'hint slot-hint';
		el.dataset.id = id;
		el.setAttribute('slot', slotName);
		el.textContent = text;
		return el;
	}

	function note(id, text) {
		const el = document.createElement('p');
		el.className = 'note';
		el.dataset.note = id;
		el.textContent = text;
		return el;
	}

	// Build a host with an open shadow root and one or more named slots.
	// slotSpecs: [{ name, title, empty, minHeight }]
	function buildHost(id, slotSpecs) {
		const host = document.createElement('section');
		host.className = 'fx-host slot-host';
		host.id = id;

		const root = host.attachShadow({ mode: 'open' });
		const style = document.createElement('style');
		style.textContent = `
.slot-head{font:bold 12px/1.5 sans-serif;color:#333;margin:2px 0;}
slot{display:block;box-sizing:border-box;width:220px;min-height:96px;margin:0 0 10px;
	background:rgba(255,213,79,.18);outline:1px dashed #b8860b;border-radius:4px;}
`;
		root.appendChild(style);

		const slots = {};
		for (const spec of slotSpecs) {
			if (spec.title) {
				const head = document.createElement('div');
				head.className = 'slot-head';
				head.textContent = spec.title;
				root.appendChild(head);
			}
			const slot = document.createElement('slot');
			slot.name = spec.name;
			slot.className = 'slot-list';
			// The caller enables the slot as a sized block container.
			slot.style.display = 'block';
			slot.style.width = '220px';
			slot.style.minHeight = String(spec.minHeight || (spec.empty ? 120 : 96)) + 'px';
			root.appendChild(slot);
			slots[spec.name] = slot;
		}

		return { host, root, slots };
	}

	function mountStage() {
		area.innerHTML = '';
		const stage = document.createElement('div');
		stage.className = 'slot-row slot-stage';
		area.appendChild(stage);
		return stage;
	}

	// Attach DOM + option-callback recording to a slot's Sortable.
	function createTracked(slot, tag, events, extraOptions) {
		for (const type of EVENT_TYPES) {
			slot.addEventListener(type, (evt) => {
				events.push({
					kind: 'dom', tag, type,
					from: evt.from, to: evt.to,
					oldIndex: evt.oldIndex, newIndex: evt.newIndex,
					oldDraggableIndex: evt.oldDraggableIndex,
					newDraggableIndex: evt.newDraggableIndex,
					pullMode: evt.pullMode
				});
			});
		}

		const optionEvents = {};
		const options = Object.assign({}, COMMON_OPTIONS, extraOptions || {});
		for (const cbName of ['onAdd', 'onRemove', 'onUpdate', 'onSort', 'onEnd', 'onClone', 'onSpill']) {
			const userFn = options[cbName];
			options[cbName] = function (evt) {
				optionEvents[cbName] = (optionEvents[cbName] || 0) + 1;
				events.push({
					kind: 'callback', tag,
					type: cbName.slice(2).toLowerCase(),
					from: evt.from, to: evt.to,
					oldIndex: evt.oldIndex, newIndex: evt.newIndex,
					oldDraggableIndex: evt.oldDraggableIndex,
					newDraggableIndex: evt.newDraggableIndex
				});
				if (typeof userFn === 'function') return userFn.call(this, evt);
			};
		}

		const sortable = Sortable.create(slot, options);
		return { sortable, options, optionEvents };
	}

	const counts = (events, tag, type, kind) =>
		events.filter((e) => e.tag === tag && e.type === type && (!kind || e.kind === kind)).length;

	const byType = (events, tag, type, kind) =>
		events.find((e) => e.tag === tag && e.type === type && (!kind || e.kind === kind));

	const destroyAll = (instances) => {
		for (const inst of instances) {
			try { inst.sortable.destroy(); } catch (e) { /* report below via assertions */ }
		}
	};

	// =====================================================================
	// Scenario 1: same host, two named slots + cross-host move, notes,
	// indices, events, identity/listener preservation.
	// =====================================================================
	{
		const events = [];
		const stage = mountStage();

		const colA = document.createElement('div');
		colA.className = 'slot-col';
		stage.appendChild(colA);
		const dual = buildHost('host-dual', [
			{ name: 'da', title: '宿主 A · 列表 da' },
			{ name: 'db', title: '宿主 A · 列表 db（同名宿主的第二个 slot）' }
		]);
		colA.appendChild(dual.host);
		dual.host.appendChild(note('dn1', '不参与排序的说明元素 n1（无 slot 属性）'));
		const da1 = card('da1', 'da', 'DA1', true);
		const da2 = card('da2', 'da', 'DA2');
		dual.host.appendChild(da1);
		dual.host.appendChild(da2);
		dual.host.appendChild(note('dn2', '说明 n2：夹在两个分发区域之间'));
		const db1 = card('db1', 'db', 'DB1');
		const db2 = card('db2', 'db', 'DB2');
		dual.host.appendChild(db1);
		dual.host.appendChild(db2);
		dual.host.appendChild(note('dn3', '说明 n3：尾部说明'));

		const colB = document.createElement('div');
		colB.className = 'slot-col';
		stage.appendChild(colB);
		const cross = buildHost('host-cross', [{ name: 'dc', title: '宿主 B · 列表 dc（跨宿主）' }]);
		colB.appendChild(cross.host);
		const dc1 = card('dc1', 'dc', 'DC1');
		const dc2 = card('dc2', 'dc', 'DC2');
		cross.host.appendChild(dc1);
		cross.host.appendChild(dc2);

		const colC = document.createElement('div');
		colC.className = 'slot-col';
		stage.appendChild(colC);
		const plainHead = document.createElement('div');
		plainHead.className = 'col-head';
		plainHead.textContent = '普通容器对照（非 slot）';
		colC.appendChild(plainHead);
		const plain = document.createElement('div');
		plain.id = 'plain-control';
		plain.className = 'plain-list';
		colC.appendChild(plain);
		const q1 = card('q1', null, 'Q1'); // slot attr removed below for the plain list
		q1.removeAttribute('slot');
		const q2 = card('q2', null, 'Q2');
		q2.removeAttribute('slot');
		const q3 = card('q3', null, 'Q3');
		q3.removeAttribute('slot');
		plain.appendChild(q1);
		plain.appendChild(q2);
		plain.appendChild(q3);

		const sa = createTracked(dual.slots.da, 'da', events, { group: 'slot-main' });
		const sb = createTracked(dual.slots.db, 'db', events, { group: 'slot-main' });
		const sc = createTracked(cross.slots.dc, 'dc', events, { group: 'slot-main' });
		const sp = createTracked(plain, 'plain', events, { group: 'plain-control', slotMode: false });
		const instances = [sa, sb, sc, sp];

		// --- Initial logical lists ---------------------------------------
		check(sa.sortable.toArray().join(',') === 'da1,da2', 'S1 toArray da = da1,da2');
		check(slotIds(dual.slots.da).join(',') === 'da1,da2', 'S1 assigned da order');
		check(slotIds(dual.slots.db).join(',') === 'db1,db2', 'S1 assigned db order');
		check(sa.sortable.closest(da2) === da2, 'S1 closest returns the draggable node');
		check(Sortable.get(dual.slots.da) === sa.sortable, 'S1 Sortable.get(slot) is the slot instance');
		check(Sortable.get(dual.host) == null, 'S1 expando is on the slot, not the shared host');

		const probeInput = da1.querySelector('input.probe-input');
		let inputChanges = 0;
		probeInput.addEventListener('change', () => { inputChanges++; });

		// --- Drag 1: same host, da -> db (different named slots) -----------
		await drag(da1, topPoint(db1, 6));
		await sleep(60);

		check(slotIds(dual.slots.db).join(',') === 'da1,db1,db2',
			'S1 same-host cross-slot: db order = da1,db1,db2 (got ' + slotIds(dual.slots.db) + ')');
		check(slotIds(dual.slots.da).join(',') === 'da2', 'S1 same-host cross-slot: da left with da2');
		check(da1.getAttribute('slot') === 'db', 'S1 moved node rewrote slot attribute to db');
		check(da1.parentNode === dual.host, 'S1 moved panel stays a real child of the same host');
		check(probeInput === da1.querySelector('input.probe-input'), 'S1 original node reused (input identity)');
		check(probeInput.value === 'keep-me', 'S1 input value preserved');
		probeInput.dispatchEvent(new Event('change', { bubbles: true }));
		check(inputChanges === 1, 'S1 input listener survives the move');

		const seqAfterDrag1 = hostSequence(dual.host);
		check(seqAfterDrag1.join('|') === 'dn1|da2|dn2|da1|db1|db2|dn3',
			'S1 light-DOM sequence with notes preserved: ' + seqAfterDrag1.join('|'));
		check([dual.host.children[0], dual.host.children[2], dual.host.children[6]]
			.map((n) => n.dataset.note).join(',') === 'dn1,dn2,dn3',
			'S1 undistributed note nodes untouched and still host children');

		const end1 = byType(events, 'da', 'end', 'dom');
		const add1 = byType(events, 'db', 'add', 'dom');
		const remove1 = byType(events, 'da', 'remove', 'dom');
		check(!!end1 && end1.from === dual.slots.da && end1.to === dual.slots.db,
			'S1 end event from=da slot to=db slot');
		check(!!add1 && add1.from === dual.slots.da && add1.to === dual.slots.db,
			'S1 add event on db slot with from/to slots');
		check(!!remove1 && remove1.from === dual.slots.da && remove1.to === dual.slots.db,
			'S1 remove event on da slot with from/to slots');
		check(end1.oldIndex === 0 && end1.oldDraggableIndex === 0,
			'S1 source indices old=0 oldDraggable=0 (got ' + end1.oldIndex + '/' + end1.oldDraggableIndex + ')');
		check(end1.newIndex === 0 && end1.newDraggableIndex === 0,
			'S1 target indices new=0 newDraggable=0 (got ' + end1.newIndex + '/' + end1.newDraggableIndex + ')');
		check(counts(events, 'da', 'end', 'dom') === 1 && counts(events, 'da', 'end', 'callback') === 1,
			'S1 source end delivered once to slot listener and once to callback');
		check(counts(events, 'db', 'add', 'dom') === 1 && counts(events, 'db', 'add', 'callback') === 1,
			'S1 target add delivered once to slot listener and once to callback');
		check(counts(events, 'da', 'remove', 'dom') === 1 && counts(events, 'da', 'remove', 'callback') === 1,
			'S1 source remove delivered once to listener and callback');
		check(counts(events, 'db', 'sort', 'dom') === 1 && counts(events, 'da', 'sort', 'dom') === 1,
			'S1 cross-list sort fires once on each slot');
		check(counts(events, 'db', 'update') === 0 && counts(events, 'da', 'update') === 0,
			'S1 cross-slot move must not emit update');

		// --- Drag 2: cross-host, db -> dc ---------------------------------
		await drag(db2, topPoint(dc1, 6));
		await sleep(60);

		check(slotIds(cross.slots.dc).join(',') === 'db2,dc1,dc2',
			'S2 cross-host: dc order = db2,dc1,dc2 (got ' + slotIds(cross.slots.dc) + ')');
		check(slotIds(dual.slots.db).join(',') === 'da1,db1',
			'S2 source db now = da1,db1 (got ' + slotIds(dual.slots.db) + ')');
		check(db2.getAttribute('slot') === 'dc', 'S2 moved node rewrote slot attribute to dc');
		check(db2.parentNode === cross.host, 'S2 original node moved out of source host into target host');
		check(!dual.host.contains(db2), 'S2 source host no longer contains the moved panel');

		const end2 = events.filter((e) => e.tag === 'db' && e.type === 'end' && e.kind === 'dom').pop();
		const add2 = events.filter((e) => e.tag === 'dc' && e.type === 'add' && e.kind === 'dom').pop();
		check(!!end2 && end2.from === dual.slots.db && end2.to === cross.slots.dc,
			'S2 end from=db to=dc slots');
		check(!!add2 && add2.from === dual.slots.db && add2.to === cross.slots.dc,
			'S2 add on dc from=db to=dc');
		check(end2.oldIndex === 2 && end2.oldDraggableIndex === 2,
			'S2 source db2 old index 2/2 in [da1,db1,db2] (got ' + end2.oldIndex + '/' + end2.oldDraggableIndex + ')');
		check(end2.newIndex === 0 && end2.newDraggableIndex === 0,
			'S2 target new index 0/0 (got ' + end2.newIndex + '/' + end2.newDraggableIndex + ')');

		// --- Drag 3: same-list reorder inside db (now [da1,db1]) --------
		await drag(da1, bottomPoint(db1, 4));
		await sleep(60);

		check(slotIds(dual.slots.db).join(',') === 'db1,da1',
			'S3 same-list reorder db = db1,da1 (got ' + slotIds(dual.slots.db) + ')');
		const seqAfterDrag3 = hostSequence(dual.host);
		check(seqAfterDrag3.join('|') === 'dn1|da2|dn2|db1|da1|dn3',
			'S3 only the distributed nodes permute around untouched notes: ' + seqAfterDrag3.join('|'));
		const upd3 = events.filter((e) => e.tag === 'db' && e.type === 'update' && e.kind === 'dom').pop();
		const end3 = events.filter((e) => e.tag === 'db' && e.type === 'end' && e.kind === 'dom').pop();
		check(!!upd3 && upd3.oldIndex === 0 && upd3.newIndex === 1,
			'S3 update indices 0 -> 1 (got ' + (upd3 && upd3.oldIndex) + '->' + (upd3 && upd3.newIndex) + ')');
		check(!!upd3 && upd3.oldDraggableIndex === 0 && upd3.newDraggableIndex === 1,
			'S3 draggable indices 0 -> 1');
		check(!!end3 && end3.oldIndex === 0 && end3.newIndex === 1,
			'S3 end indices match the logical list');
		check(counts(events, 'db', 'update', 'dom') === 1 && counts(events, 'db', 'update', 'callback') === 1,
			'S3 update once on listener and callback');

		destroyAll(instances);
		check(!document.querySelector('.sortable-fallback'), 'S1 cleanup: no fallback ghost left');
		area.innerHTML = '';
		await sleep(30);
	}

	// =====================================================================
	// Scenario 2: sort() with a distributed non-draggable element;
	// toArray returns draggable ids; sort only permutes draggable slots and
	// keeps the hint at its original logical position.
	// =====================================================================
	{
		const events = [];
		const stage = mountStage();
		const col = document.createElement('div');
		col.className = 'slot-col';
		stage.appendChild(col);
		const host = buildHost('host-sort', [{ name: 'so', title: 'sort() 语义' }]);
		col.appendChild(host.host);
		const s1 = card('s1', 'so', 'S1');
		const s2 = card('s2', 'so', 'S2');
		const sh = hint('sh', 'so', '非拖拽子元素（分发但不匹配 .card）');
		const s3 = card('s3', 'so', 'S3');
		host.host.appendChild(s1);
		host.host.appendChild(s2);
		host.host.appendChild(sh);
		host.host.appendChild(s3);

		const tracked = createTracked(host.slots.so, 'so', events, { group: 'sort-only' });
		check(tracked.sortable.toArray().join(',') === 's1,s2,s3', 'S2 toArray only draggable ids');
		check(slotIds(host.slots.so).join(',') === 's1,s2,sh,s3', 'S2 full assigned list includes hint');

		tracked.sortable.sort(['s3', 's1', 's2']);
		check(slotIds(host.slots.so).join(',') === 's3,s1,sh,s2',
			'S2 sort permutes draggable positions, hint stays at logical slot 2 (got ' + slotIds(host.slots.so) + ')');
		check(tracked.sortable.toArray().join(',') === 's3,s1,s2', 'S2 toArray follows new draggable order');
		check(sh.assignedSlot === host.slots.so && sh.parentNode === host.host,
			'S2 hint node identity and assignment unchanged');
		check(tracked.sortable.closest(s3) === s3 && tracked.sortable.closest(sh) == null,
			'S2 closest matches draggable cards only');

		// A second sort restoring the original draggable order.
		tracked.sortable.sort(['s1', 's2', 's3']);
		check(slotIds(host.slots.so).join(',') === 's1,s2,sh,s3', 'S2 sort restore');

		destroyAll([tracked]);
		area.innerHTML = '';
		await sleep(30);
	}

	// =====================================================================
	// Scenario 3: empty named slot with min-height receives a cross-list
	// drop; the node is appended to the TARGET HOST end and gets the target
	// slot name.
	// =====================================================================
	{
		const events = [];
		const stage = mountStage();

		const srcCol = document.createElement('div');
		srcCol.className = 'slot-col';
		stage.appendChild(srcCol);
		const srcHost = buildHost('host-empty-src', [{ name: 'es', title: '源列表' }]);
		srcCol.appendChild(srcHost.host);
		const e1 = card('e1', 'es', 'E1');
		const e2 = card('e2', 'es', 'E2');
		srcHost.host.appendChild(e1);
		srcHost.host.appendChild(e2);

		const dstCol = document.createElement('div');
		dstCol.className = 'slot-col';
		stage.appendChild(dstCol);
		const dstHost = buildHost('host-empty-dst', [{ name: 'em', title: '空 slot（min-height）', empty: true }]);
		dstCol.appendChild(dstHost.host);
		const emptyNote = note('em-note', '目标宿主里的说明节点');
		dstHost.host.appendChild(emptyNote);

		const ts = createTracked(srcHost.slots.es, 'es', events, { group: 'empty-g' });
		const td = createTracked(dstHost.slots.em, 'em', events, { group: 'empty-g' });

		const slotRect = rectOf(dstHost.slots.em);
		check(slotRect.height >= 120, 'S3 empty slot keeps min-height (height=' + slotRect.height + ')');
		check(slotIds(dstHost.slots.em).length === 0, 'S3 target slot starts empty');

		const targetPoint = { x: slotRect.left + slotRect.width / 2, y: slotRect.top + slotRect.height / 2 };
		await drag(e1, targetPoint);
		await sleep(60);

		check(slotIds(dstHost.slots.em).join(',') === 'e1', 'S3 empty slot now assigned e1');
		check(e1.getAttribute('slot') === 'em', 'S3 node got target slot name em');
		check(e1.parentNode === dstHost.host, 'S3 node lives in target host');
		check(hostSequence(dstHost.host).join('|') === 'em-note|e1',
			'S3 empty target appends at target host end, after existing host sibling');
		check(slotIds(srcHost.slots.es).join(',') === 'e2', 'S3 source left with e2');
		const add = byType(events, 'em', 'add', 'dom');
		check(!!add && add.newIndex === 0 && add.newDraggableIndex === 0,
			'S3 add indices 0/0 in previously empty slot');

		destroyAll([ts, td]);
		area.innerHTML = '';
		await sleep(30);
	}

	// =====================================================================
	// Scenario 4: group rejection (put:false) and sort:false constraint.
	// =====================================================================
	{
		const events = [];
		const stage = mountStage();

		const srcCol = document.createElement('div');
		srcCol.className = 'slot-col';
		stage.appendChild(srcCol);
		const srcHost = buildHost('host-rej-src', [{ name: 'ra', title: '允许拖出' }]);
		srcCol.appendChild(srcHost.host);
		const ra1 = card('ra1', 'ra', 'RA1');
		const ra2 = card('ra2', 'ra', 'RA2');
		srcHost.host.appendChild(ra1);
		srcHost.host.appendChild(ra2);

		const tgtCol = document.createElement('div');
		tgtCol.className = 'slot-col';
		stage.appendChild(tgtCol);
		const tgtHost = buildHost('host-rej-tgt', [{ name: 'rb', title: 'put:false 拒绝接收' }]);
		tgtCol.appendChild(tgtHost.host);
		const rb1 = card('rb1', 'rb', 'RB1');
		tgtHost.host.appendChild(rb1);

		const rs = createTracked(srcHost.slots.ra, 'ra', events, { group: 'rej-g' });
		const rt = createTracked(tgtHost.slots.rb, 'rb', events, { group: { name: 'rej-g', put: false } });

		await drag(ra1, topPoint(rb1, 6));
		await sleep(60);

		check(slotIds(srcHost.slots.ra).join(',') === 'ra1,ra2', 'S4 rejected drop: source order unchanged');
		check(slotIds(tgtHost.slots.rb).join(',') === 'rb1', 'S4 rejected drop: target order unchanged');
		check(ra1.getAttribute('slot') === 'ra' && ra1.parentNode === srcHost.host,
			'S4 rejected node keeps source attribution');
		check(counts(events, 'rb', 'add', 'dom') === 0 && counts(events, 'rb', 'add', 'callback') === 0,
			'S4 target emits no add');
		const end = byType(events, 'ra', 'end', 'dom');
		check(!!end && end.oldIndex === 0 && end.newIndex === 0, 'S4 rejected drag ends with unchanged indices');

		// sort:false inside a slot list must not reorder.
		area.innerHTML = '';
		const events2 = [];
		const stage2 = mountStage();
		const col = document.createElement('div');
		col.className = 'slot-col';
		stage2.appendChild(col);
		const noSortHost = buildHost('host-no-sort', [{ name: 'nf', title: 'sort:false' }]);
		col.appendChild(noSortHost.host);
		const n1 = card('n1', 'nf', 'N1');
		const n2 = card('n2', 'nf', 'N2');
		const n3 = card('n3', 'nf', 'N3');
		noSortHost.host.appendChild(n1);
		noSortHost.host.appendChild(n2);
		noSortHost.host.appendChild(n3);
		const ns = createTracked(noSortHost.slots.nf, 'nf', events2, { group: 'nf-g', sort: false });

		await drag(n1, bottomPoint(n3, 4));
		await sleep(60);

		check(slotIds(noSortHost.slots.nf).join(',') === 'n1,n2,n3', 'S4b sort:false keeps order');
		check(counts(events2, 'nf', 'update', 'dom') === 0, 'S4b sort:false emits no update');
		check(counts(events2, 'nf', 'end', 'dom') === 1, 'S4b sort:false still fires end');

		destroyAll([rs, rt, ns]);
		area.innerHTML = '';
		await sleep(30);
	}

	// =====================================================================
	// Scenario 5: clone group (pull:'clone'). The original enters the target
	// slot; the source keeps a clone copy retaining the source slot name.
	// =====================================================================
	{
		const events = [];
		const stage = mountStage();

		const srcCol = document.createElement('div');
		srcCol.className = 'slot-col';
		stage.appendChild(srcCol);
		const srcHost = buildHost('host-clone-src', [{ name: 'cs', title: 'clone 源（pull:clone）' }]);
		srcCol.appendChild(srcHost.host);
		const c1 = card('c1', 'cs', 'C1');
		const c2 = card('c2', 'cs', 'C2');
		srcHost.host.appendChild(c1);
		srcHost.host.appendChild(c2);

		const tgtCol = document.createElement('div');
		tgtCol.className = 'slot-col';
		stage.appendChild(tgtCol);
		const tgtHost = buildHost('host-clone-tgt', [{ name: 'cd', title: 'clone 目标' }]);
		tgtCol.appendChild(tgtHost.host);
		const d1 = card('d1', 'cd', 'D1');
		tgtHost.host.appendChild(d1);

		const cs = createTracked(srcHost.slots.cs, 'cs', events, { group: { name: 'clone-g', pull: 'clone' } });
		const cd = createTracked(tgtHost.slots.cd, 'cd', events, { group: { name: 'clone-g' } });

		await drag(c1, topPoint(d1, 6));
		await sleep(80);

		// Original moved into target.
		check(slotIds(tgtHost.slots.cd).join(',') === 'c1,d1',
			'S5 clone: original enters target slot (got ' + slotIds(tgtHost.slots.cd) + ')');
		check(c1.parentNode === tgtHost.host && c1.getAttribute('slot') === 'cd',
			'S5 clone: dragged original is the target host node with target slot name');

		// Source keeps a distinct copy with the source slot attribute.
		const srcItems = slotNodes(srcHost.slots.cs);
		check(srcItems.length === 2, 'S5 clone: source slot still has two assigned nodes');
		const cloneCopy = srcItems.find((el) => el !== c1 && el.dataset.id === 'c1');
		check(!!cloneCopy, 'S5 clone: source contains a leftover copy with data-id c1');
		check(!!cloneCopy && cloneCopy !== c1, 'S5 clone: copy is a different node from the dragged original');
		check(!!cloneCopy && cloneCopy.getAttribute('slot') === 'cs',
			'S5 clone: leftover copy retains the source slot attribute cs');
		check(srcItems[1] === c2 || srcItems.findIndex((el) => el === c2) === 1,
			'S5 clone: original sibling c2 remains after the copy');

		check(counts(events, 'cs', 'clone', 'dom') === 1 && counts(events, 'cs', 'clone', 'callback') === 1,
			'S5 clone event once on source slot listener and callback');
		check(counts(events, 'cd', 'add', 'dom') === 1, 'S5 clone: target add once');
		check(counts(events, 'cs', 'remove', 'dom') === 1, 'S5 clone: source remove once (original left)');
		check(counts(events, 'cs', 'end', 'dom') === 1, 'S5 clone: end once');
		check(counts(events, 'cs', 'spill') === 0 && counts(events, 'cd', 'spill') === 0,
			'S5 clone: no spill events on a legal clone drop');

		destroyAll([cs, cd]);
		check(!document.querySelector('.sortable-fallback'), 'S5 cleanup: no ghost');
		area.innerHTML = '';
		await sleep(30);
	}

	// =====================================================================
	// Scenario 6: spill plugins.
	//  6a: revertOnSpill enabled -- a LEGAL slot-to-slot drop must not be
	//      treated as spill; a drop on the outside zone restores source.
	//  6b: removeOnSpill enabled -- legal drop keeps the panel; outside drop
	//      removes it.
	// =====================================================================
	{
		const events = [];
		const stage = mountStage();
		const hostCol = document.createElement('div');
		hostCol.className = 'slot-col';
		stage.appendChild(hostCol);
		const host = buildHost('host-spill-revert', [
			{ name: 'rv-a', title: 'revert 源列表' },
			{ name: 'rv-b', title: 'revert 同宿主目标' }
		]);
		hostCol.appendChild(host.host);
		const a1 = card('a1', 'rv-a', 'A1');
		const a2 = card('a2', 'rv-a', 'A2');
		const a3 = card('a3', 'rv-a', 'A3');
		host.host.appendChild(a1);
		host.host.appendChild(a2);
		host.host.appendChild(a3);
		const b1 = card('b1', 'rv-b', 'B1');
		const b2 = card('b2', 'rv-b', 'B2');
		host.host.appendChild(b1);
		host.host.appendChild(b2);

		const spillZone = document.createElement('div');
		spillZone.className = 'spill-zone';
		spillZone.id = 'spill-zone-revert';
		spillZone.textContent = '真正的接收区外：松手触发 revertOnSpill';
		stage.appendChild(spillZone);

		const ra = createTracked(host.slots['rv-a'], 'rv-a', events, {
			group: 'rv-g', revertOnSpill: true
		});
		const rb = createTracked(host.slots['rv-b'], 'rv-b', events, {
			group: 'rv-g', revertOnSpill: true
		});

		// 6a-legal: drop a1 onto b1 -- must be accepted, no spill.
		await drag(a1, topPoint(b1, 6));
		await sleep(60);
		check(slotIds(host.slots['rv-b']).join(',') === 'a1,b1,b2',
			'S6a legal drop with revertOnSpill: rv-b = a1,b1,b2 (got ' + slotIds(host.slots['rv-b']) + ')');
		check(a1.getAttribute('slot') === 'rv-b', 'S6a legal drop rewrote slot');
		check(counts(events, 'rv-a', 'spill') === 0 && counts(events, 'rv-b', 'spill') === 0,
			'S6a legal received panel is NOT judged as spill');

		// 6a-spill: drag a2 (first remaining in rv-a) to the outside zone at
		// the same row height as the source card.
		const spillEventStart = events.length;
		const a2Rect = rectOf(a2);
		const zoneRect = rectOf(spillZone);
		const spillPoint = {
			x: zoneRect.left + zoneRect.width / 2,
			y: Math.min(Math.max(a2Rect.top + a2Rect.height / 2, zoneRect.top + 12), zoneRect.bottom - 12)
		};
		await drag(a2, spillPoint);
		await sleep(80);

		const spillEvents = events.slice(spillEventStart);
		check(slotIds(host.slots['rv-a']).join(',') === 'a2,a3',
			'S6a spill revert restores source order (got ' + slotIds(host.slots['rv-a']) + ')');
		check(a2.getAttribute('slot') === 'rv-a' && a2.parentNode === host.host,
			'S6a spill revert restores source slot attribution and host node');
		check(spillEvents.filter((e) => e.tag === 'rv-a' && e.type === 'spill' && e.kind === 'dom').length === 1,
			'S6a exactly one spill event on source slot');
		check(!spillEvents.some((e) => e.tag === 'rv-a' && (e.type === 'add' || e.type === 'remove')),
			'S6a canceled spill produces no add/remove for the spill drag');
		const endSpill = spillEvents.filter((e) => e.tag === 'rv-a' && e.type === 'end' && e.kind === 'dom').pop();
		check(!!endSpill, 'S6a end still fires after spill revert');

		destroyAll([ra, rb]);
		area.innerHTML = '';
		await sleep(30);
	}

	{
		const events = [];
		const stage = mountStage();
		const hostCol = document.createElement('div');
		hostCol.className = 'slot-col';
		stage.appendChild(hostCol);
		const host = buildHost('host-spill-remove', [
			{ name: 'rm-a', title: 'remove 源列表' },
			{ name: 'rm-b', title: 'remove 同宿主目标' }
		]);
		hostCol.appendChild(host.host);
		const m1 = card('m1', 'rm-a', 'M1');
		const m2 = card('m2', 'rm-a', 'M2');
		const m3 = card('m3', 'rm-a', 'M3');
		host.host.appendChild(m1);
		host.host.appendChild(m2);
		host.host.appendChild(m3);
		const k1 = card('k1', 'rm-b', 'K1');
		const k2 = card('k2', 'rm-b', 'K2');
		host.host.appendChild(k1);
		host.host.appendChild(k2);

		const spillZone = document.createElement('div');
		spillZone.className = 'spill-zone';
		spillZone.id = 'spill-zone-remove';
		spillZone.textContent = '接收区外：松手触发 removeOnSpill';
		stage.appendChild(spillZone);

		const rma = createTracked(host.slots['rm-a'], 'rm-a', events, {
			group: 'rm-g', removeOnSpill: true
		});
		const rmb = createTracked(host.slots['rm-b'], 'rm-b', events, {
			group: 'rm-g', removeOnSpill: true
		});

		// Legal move first: panel must survive and no spill.
		await drag(m1, topPoint(k1, 6));
		await sleep(60);
		check(slotIds(host.slots['rm-b']).join(',') === 'm1,k1,k2',
			'S6b legal drop with removeOnSpill accepted');
		check(m1.isConnected && m1.parentNode === host.host && m1.getAttribute('slot') === 'rm-b',
			'S6b legally received panel is not removed');
		check(counts(events, 'rm-a', 'spill') === 0 && counts(events, 'rm-b', 'spill') === 0,
			'S6b legal drop is not a spill');

		// Outside drop removes m2.
		const removeEventStart = events.length;
		const m2Rect = rectOf(m2);
		const zoneRect = rectOf(spillZone);
		const spillPoint = {
			x: zoneRect.left + zoneRect.width / 2,
			y: Math.min(Math.max(m2Rect.top + m2Rect.height / 2, zoneRect.top + 12), zoneRect.bottom - 12)
		};
		await drag(m2, spillPoint);
		await sleep(80);

		const removeEvents = events.slice(removeEventStart);
		check(!m2.isConnected && m2.parentNode === null, 'S6b removeOnSpill detaches the spilled node');
		check(slotIds(host.slots['rm-a']).join(',') === 'm3',
			'S6b source slot now only m3 (got ' + slotIds(host.slots['rm-a']) + ')');
		check(removeEvents.filter((e) => e.tag === 'rm-a' && e.type === 'spill' && e.kind === 'dom').length === 1,
			'S6b one spill event for the outside drop');
		check(removeEvents.filter((e) => e.tag === 'rm-a' && e.type === 'end' && e.kind === 'dom').length === 1,
			'S6b end fires after removal');

		destroyAll([rma, rmb]);
		area.innerHTML = '';
		await sleep(30);
	}

	// =====================================================================
	// Scenario 7: destroy clears ghost / expando / listeners; recreating on
	// the same slot works and a fresh drag reorders.
	// =====================================================================
	{
		const events = [];
		const stage = mountStage();
		const col = document.createElement('div');
		col.className = 'slot-col';
		stage.appendChild(col);
		const host = buildHost('host-recreate', [{ name: 'dc', title: 'destroy / recreate' }]);
		col.appendChild(host.host);
		const d1 = card('d1', 'dc', 'D1');
		const d2 = card('d2', 'dc', 'D2', true);
		const d3 = card('d3', 'dc', 'D3');
		host.host.appendChild(d1);
		host.host.appendChild(d2);
		host.host.appendChild(d3);

		const first = createTracked(host.slots.dc, 'dc', events, { group: 'dc-g' });
		await drag(d1, bottomPoint(d3, 4));
		await sleep(60);
		check(slotIds(host.slots.dc).join(',') === 'd2,d3,d1' || slotIds(host.slots.dc).join(',') === 'd2,d1,d3',
			'S7 first instance drag reordered (got ' + slotIds(host.slots.dc) + ')');

		first.sortable.destroy();
		await sleep(40);
		check(Sortable.get(host.slots.dc) == null, 'S7 destroy clears the slot expando');
		check(!document.querySelector('.sortable-fallback'), 'S7 destroy removes the drag ghost');
		check(!document.querySelector('.sortable-chosen'), 'S7 destroy removes chosen classes');

		// Recreate on the same slot.
		const second = createTracked(host.slots.dc, 'dc2', events, { group: 'dc-g' });
		check(Sortable.get(host.slots.dc) === second.sortable, 'S7 recreate registers the new instance');
		// Move the current last card to the top of the current first card.
		const currentNodes = slotNodes(host.slots.dc);
		const firstNode = currentNodes[0];
		const lastNode = currentNodes[currentNodes.length - 1];
		const firstId = firstNode.dataset.id;
		const lastId = lastNode.dataset.id;
		await drag(lastNode, topPoint(firstNode, 6));
		await sleep(60);
		const afterIds = slotIds(host.slots.dc);
		check(afterIds[0] === lastId,
			'S7 recreated instance can drag again: last ' + lastId + ' moved to front (before first=' + firstId + ', after=' + afterIds + ')');
		check(counts(events, 'dc2', 'end', 'dom') === 1, 'S7 recreated instance fires end once');

		second.sortable.destroy();
		area.innerHTML = '';
		await sleep(30);
	}

	// =====================================================================
	// Scenario 8: ordinary (non-slot) list control -- upstream behaviour.
	// =====================================================================
	{
		const events = [];
		const stage = mountStage();
		const col = document.createElement('div');
		col.className = 'slot-col';
		stage.appendChild(col);
		const head = document.createElement('div');
		head.className = 'col-head';
		head.textContent = '普通列表对照（无 slotMode）';
		col.appendChild(head);
		const list = document.createElement('div');
		list.id = 'plain-final';
		list.className = 'plain-list';
		col.appendChild(list);
		const p1 = card('p1', null, 'P1'); p1.removeAttribute('slot');
		const p2 = card('p2', null, 'P2'); p2.removeAttribute('slot');
		const p3 = card('p3', null, 'P3'); p3.removeAttribute('slot');
		list.appendChild(p1);
		list.appendChild(p2);
		list.appendChild(p3);

		const tracked = createTracked(list, 'plain-final', events, { group: 'plain-final', slotMode: false });
		check(tracked.sortable.options.slotMode === false, 'S8 plain list has slotMode disabled');
		check(tracked.sortable.toArray().join(',') === 'p1,p2,p3', 'S8 plain toArray initial');
		check(list.children[0] === p1 && list.children[1] === p2 && list.children[2] === p3,
			'S8 plain list items are direct children of the container');

		await drag(p3, topPoint(p1, 4));
		await sleep(60);

		const order = Array.from(list.children).map((el) => el.dataset.id).join(',');
		check(order === 'p3,p1,p2' || order === 'p3,p2,p1',
			'S8 plain control drag reorders (got ' + order + ')');
		check(tracked.sortable.toArray().join(',') === order, 'S8 plain toArray matches DOM order');
		const end = byType(events, 'plain-final', 'end', 'dom');
		check(!!end && end.from === list && end.to === list, 'S8 plain end from/to is the container itself');
		check(counts(events, 'plain-final', 'end', 'dom') === 1, 'S8 plain end once');

		tracked.sortable.destroy();
		check(!document.querySelector('.sortable-fallback'), 'S8 plain cleanup no ghost');
		area.innerHTML = '';
		await sleep(30);
	}

	check(true, 'SLOT_MODE_ALL_SCENARIOS_COMPLETED');
}
