import { createElement } from '../../src';
import { createHotSwap, HotSwapError } from '../../src';
import type { HotSwapApi, HotReplaceResult, HotSlotMapping } from '../../src';

// Type-level coverage for the explicit opt-in hot-swap API.

const hot: HotSwapApi = createHotSwap({
	onReport: event => {
		if (event.type === 'dropped-update') {
			const oldIndex: number | undefined = event.oldIndex;
			void oldIndex;
		}
	}
});

function Counter(props: { value: number }) {
	return <div>{props.value}</div>;
}

// The stable Slot host takes an id, the initial implementation and forwards
// arbitrary props to the active component version.
const slot = <hot.Slot id="counter" initial={Counter} value={1} />;
void slot;

// Every accepted mapping shape type-checks.
const objectMapping: HotSlotMapping = {
	count: { from: 0, to: 0 },
	tick: [2, 1]
};
const arrayMapping: HotSlotMapping = [
	{ id: 'count', from: 0, to: 0 },
	['tick', 2, 1],
	[0, 0]
];

const result: HotReplaceResult = hot.replace({
	id: 'counter',
	from: Counter,
	to: Counter,
	slots: Math.random() > 0.5 ? objectMapping : arrayMapping,
	onReport: () => {}
});

const migratedId: string = result.migrated[0].id;
const removedKind: string = result.removed[0].kind;
const droppedIndex: number = result.droppedUpdates[0].oldIndex;
const errorCode: HotSwapError['code'] = 'bad-old-index';

const rolledBack = hot.rollback('counter');
const rollbackOk: boolean = rolledBack.ok;

const view = hot.getSlot('counter');
if (view) {
	const target: Function | null = view.target;
	void target;
}

hot.dispose();

void createElement;
void migratedId;
void removedKind;
void droppedIndex;
void errorCode;
void rollbackOk;
