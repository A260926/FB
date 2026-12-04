import '../../../src/quill.js';
import { afterEach, beforeEach, describe, expect, test, vi } from 'vitest';
import Quill from '../../../src/core/quill.js';
import { Range } from '../../../src/core/selection.js';
import ReviewFollow from '../../../src/modules/review-follow.js';
import type {
  ReviewFollowSnapshot,
  ReviewSelectionMessage,
} from '../../../src/modules/review-follow.js';
// Real Quill layout (core/snow) so line boxes and scrolling behave like a page.
import '../../../src/assets/snow.styl';

const sleep = (ms: number) =>
  new Promise<void>((resolve) => {
    setTimeout(resolve, ms);
  });

// Let the module's rAF layout pass (and the scroll-triggered follow-up frame)
// settle. Browser rAF is ~16ms; 60ms is plenty and keeps the suite fast.
const settle = async (ms = 60) => {
  await new Promise<void>((resolve) => requestAnimationFrame(() => resolve()));
  await sleep(ms);
};

interface Harness {
  host: HTMLDivElement;
  quill: Quill;
  rf: ReviewFollow;
}

const harnesses: Harness[] = [];

function mountEditor(
  options: {
    width?: number;
    height?: number;
    text?: string;
    moduleOptions?: ConstructorParameters<typeof ReviewFollow>[1];
  } = {},
): Harness {
  const { width = 560, height = 260, text, moduleOptions } = options;
  const host = document.createElement('div');
  host.style.width = `${width}px`;
  host.style.height = `${height}px`;
  host.style.margin = '0';
  host.style.flex = 'none';
  host.style.position = 'relative';
  document.body.appendChild(host);

  const quill = new Quill(host, { theme: 'snow' });
  // Guarantee a real scroll container with fixed height even if stylesheet
  // injection is unavailable in the runner.
  quill.root.style.height = `${height - 2}px`;
  quill.root.style.overflowY = 'auto';
  quill.root.style.padding = '12px 15px';
  quill.root.style.whiteSpace = 'pre-wrap';
  if (text != null) {
    quill.setText(text);
  }
  const rf = new ReviewFollow(quill, moduleOptions ?? {});
  const harness = { host, quill, rf };
  harnesses.push(harness);
  return harness;
}

function peerGroup(peerId: string): HTMLElement {
  const group = document.querySelector<HTMLElement>(
    `.ql-review-follow-peer[data-review-peer-id="${peerId}"]`,
  );
  if (!group) throw new Error(`peer group for ${peerId} not found`);
  return group;
}

function kindNodes(
  peerId: string,
  kind: 'range' | 'caret' | 'label',
): HTMLElement[] {
  return Array.from(
    document.querySelectorAll<HTMLElement>(
      `[data-review-peer-id="${peerId}"][data-review-kind="${kind}"]`,
    ),
  );
}

function message(
  peerId: string,
  sessionId: string,
  seq: number,
  index: number,
  length: number,
): ReviewSelectionMessage {
  return { peerId, sessionId, seq, range: { index, length } };
}

function setupPeer(
  rf: ReviewFollow,
  peerId: string,
  name: string,
  color: string,
  sessionId = 's1',
): void {
  rf.registerPeer(peerId, { name, color });
  rf.openSession(peerId, sessionId);
}

function nativeLineRects(
  quill: Quill,
  index: number,
  length: number,
): DOMRect[] {
  const [startNode, startOffset, endNode, endOffset] =
    quill.selection.rangeToNative(new Range(index, length));
  if (startNode == null || endNode == null) return [];
  const nativeRange = document.createRange();
  nativeRange.setStart(startNode, startOffset);
  nativeRange.setEnd(endNode, endOffset);
  return Array.from(nativeRange.getClientRects()).filter(
    (rect) => rect.height > 0,
  );
}

const MANY_LINES = Array.from(
  { length: 40 },
  (_, i) =>
    `第${String(i + 1).padStart(2, '0')}行 reviewFollow 真实浏览器多行矩形与滚动测试文本`,
).join('\n');

beforeEach(() => {
  // cleanup.ts already clears body; ensure no stray overlay from a prior file.
  document.body.innerHTML = '';
});

afterEach(() => {
  for (const harness of harnesses.splice(0)) {
    harness.rf.destroy();
  }
  document.body.innerHTML = '';
});

describe('reviewFollow protocol', () => {
  test('rejects messages before an explicit session and enforces per-session increasing seq', () => {
    const { rf } = mountEditor({ text: 'hello world'.repeat(4) });

    // Unknown peer / no open session.
    expect(rf.receiveMessage(message('jia', 's1', 1, 0, 2))).toBe(false);

    rf.registerPeer('jia', { name: '甲', color: '#dc2626' });
    // Registered but session not opened yet.
    expect(rf.receiveMessage(message('jia', 's1', 1, 0, 2))).toBe(false);

    rf.openSession('jia', 's1');
    expect(rf.receiveMessage(message('jia', 's1', 1, 0, 3))).toBe(true);
    expect(rf.getPeerRange('jia')).toEqual({ index: 0, length: 3 });

    // Duplicate / older seq within the same session is ignored.
    expect(rf.receiveMessage(message('jia', 's1', 1, 0, 4))).toBe(false);
    expect(rf.receiveMessage(message('jia', 's1', 0, 0, 4))).toBe(false);
    expect(rf.getPeerRange('jia')?.length).toBe(3);

    // Increasing seq accepted.
    expect(rf.receiveMessage(message('jia', 's1', 2, 2, 5))).toBe(true);
    expect(rf.getPeerRange('jia')).toEqual({ index: 2, length: 5 });

    // Re-opening a session clears the old range and restarts seq.
    rf.openSession('jia', 's2');
    expect(rf.getPeerRange('jia')).toBeNull();
    expect(peerGroup('jia').children.length).toBe(0);

    // Late message from the old session is invalid even with a large seq.
    expect(rf.receiveMessage(message('jia', 's1', 99, 0, 3))).toBe(false);
    // A message claiming a different session than the open one is invalid.
    expect(rf.receiveMessage(message('jia', 's3', 1, 0, 3))).toBe(false);
    // New session seq restarts at 1.
    expect(rf.receiveMessage(message('jia', 's2', 1, 4, 2))).toBe(true);
    expect(rf.getPeerRange('jia')).toEqual({ index: 4, length: 2 });
  });

  test('unknown peer profiles fall back to palette colors and snapshot is exposed', () => {
    const { rf } = mountEditor({ text: 'abcdefghij' });
    rf.registerPeer('p1', 'Peer One');
    rf.openSession('p1', 's');
    rf.receiveMessage(message('p1', 's', 1, 1, 2));
    const snapshot: ReviewFollowSnapshot = rf.getState();
    expect(snapshot.peers[0].name).toBe('Peer One');
    expect(snapshot.peers[0].color).toMatch(/^#[0-9a-f]{6}$/i);
    expect(snapshot.status).toBe('idle');
    expect(snapshot.targetPeerId).toBeNull();
  });
});

describe('reviewFollow rendering in a real browser', () => {
  test('draws one real rectangle per line for a cross-line selection', async () => {
    const { quill, rf } = mountEditor({
      width: 620,
      height: 300,
      text: MANY_LINES.slice(0, 600),
    });
    setupPeer(rf, 'jia', '甲', '#dc2626');

    // Select from line 1 through line 4 (paragraph indices in Quill coords).
    const lines = quill.getText().split('\n');
    const start = 0;
    const end =
      lines[0].length +
      1 +
      lines[1].length +
      1 +
      lines[2].length +
      1 +
      lines[3].length;
    rf.receiveMessage(message('jia', 's1', 1, start, end - start));
    await settle();

    const painted = kindNodes('jia', 'range');
    const native = nativeLineRects(quill, start, end - start);

    // The range spans four short paragraphs; the browser reports >= 4 line boxes.
    expect(native.length).toBeGreaterThanOrEqual(4);
    // The module paints a rectangle for every visible line fragment.
    expect(painted.length).toBe(native.length);

    const rootRect = quill.root.getBoundingClientRect();
    for (let i = 0; i < painted.length; i += 1) {
      const paintedRect = painted[i].getBoundingClientRect();
      const nativeRect = native[i];
      // Geometry matches the real native line rectangles.
      expect(Math.abs(paintedRect.left - nativeRect.left)).toBeLessThan(2);
      expect(Math.abs(paintedRect.top - nativeRect.top)).toBeLessThan(2);
      expect(Math.abs(paintedRect.width - nativeRect.width)).toBeLessThan(2);
      expect(Math.abs(paintedRect.height - nativeRect.height)).toBeLessThan(2);
      // Each decoration is a single line box, never one giant spanning rect.
      expect(paintedRect.height).toBeLessThan(34);
      // Clipped to the editor scroll area.
      expect(paintedRect.top).toBeGreaterThanOrEqual(rootRect.top - 1);
      expect(paintedRect.bottom).toBeLessThanOrEqual(rootRect.bottom + 1);
    }

    // A name label is rendered with the peer name and color.
    const label = kindNodes('jia', 'label')[0];
    expect(label).toBeTruthy();
    expect(label.textContent).toContain('甲');
    expect((label as HTMLElement).style.backgroundColor).toContain('rgb');
  });

  test('renders a collapsed caret plus name label', async () => {
    const { rf } = mountEditor({
      width: 520,
      height: 260,
      text: 'abcdefghijklmnop',
    });
    setupPeer(rf, 'bing', '丙', '#16a34a');
    rf.receiveMessage(message('bing', 's1', 1, 7, 0));
    await settle();

    const caret = kindNodes('bing', 'caret');
    expect(caret.length).toBe(1);
    const caretRect = caret[0].getBoundingClientRect();
    expect(caretRect.width).toBeLessThanOrEqual(4);
    expect(caretRect.height).toBeGreaterThan(12);
    expect(kindNodes('bing', 'label').length).toBe(1);
  });

  test('repositions decorations after scrolling and clips to the scroll area', async () => {
    const { quill, rf } = mountEditor({
      width: 520,
      height: 240,
      text: MANY_LINES,
    });
    setupPeer(rf, 'jia', '甲', '#dc2626');
    // Range on paragraphs 20..23, initially far below the fold.
    const text = quill.getText();
    const lines = text.split('\n');
    let start = 0;
    for (let i = 0; i < 20; i += 1) start += lines[i].length + 1;
    let end = start;
    for (let i = 20; i < 24; i += 1)
      end += lines[i].length + (i === 23 ? 0 : 1);
    const rangeLength = end - start;
    rf.receiveMessage(message('jia', 's1', 1, start, rangeLength));
    await settle();

    // Before scrolling the range is outside the viewport: no painted rects.
    expect(kindNodes('jia', 'range').length).toBe(0);

    // Bring the range end into the real scroll viewport via Quill's own
    // bounds helper (equivalent to the follow scroll path), then let the
    // module's scroll-triggered relayout run.
    const endBounds = quill.selection.getBounds(end, 0);
    expect(endBounds).not.toBeNull();
    quill.scrollRectIntoView(endBounds!);
    quill.root.dispatchEvent(new Event('scroll'));
    await settle();

    const painted = kindNodes('jia', 'range');
    expect(painted.length).toBeGreaterThan(0);
    const rootRect = quill.root.getBoundingClientRect();
    painted.forEach((node) => {
      const rect = node.getBoundingClientRect();
      expect(rect.top).toBeGreaterThanOrEqual(rootRect.top - 1);
      expect(rect.bottom).toBeLessThanOrEqual(rootRect.bottom + 1);
    });

    // Scrolling back to the top clips the far range away again.
    quill.root.scrollTop = 0;
    quill.root.dispatchEvent(new Event('scroll'));
    await settle();
    expect(kindNodes('jia', 'range').length).toBe(0);

    // Window resize triggers a relayout without throwing.
    window.dispatchEvent(new Event('resize'));
    await settle(30);
    expect(kindNodes('jia', 'range').length).toBe(0);
  });
});

describe('reviewFollow following behavior', () => {
  test('scrolls only the viewport to the target end without moving local selection or focus', async () => {
    const { quill, rf } = mountEditor({
      width: 520,
      height: 240,
      text: MANY_LINES,
    });

    // Local caret parked at the very start, with focus.
    quill.setSelection(0, 0, Quill.sources.SILENT);
    await sleep(20); // let Quill's async selectionchange bookkeeping settle

    setupPeer(rf, 'jia', '甲', '#dc2626');
    setupPeer(rf, 'yi', '乙', '#2563eb');

    const lines = quill.getText().split('\n');
    const indexOfLine = (line: number) => {
      let index = 0;
      for (let i = 0; i < line; i += 1) index += lines[i].length + 1;
      return index;
    };
    const jiaStart = indexOfLine(36);
    const jiaEnd = indexOfLine(39) + lines[39].length;
    const yiStart = indexOfLine(12);
    const yiEnd = indexOfLine(14) + lines[14].length;

    rf.receiveMessage(message('jia', 's1', 1, jiaStart, jiaEnd - jiaStart));
    rf.receiveMessage(message('yi', 's1', 1, yiStart, yiEnd - yiStart));

    const selectionSpy = vi.fn();
    quill.on(Quill.events.SELECTION_CHANGE, selectionSpy);

    rf.follow('jia');
    await settle();

    const jiaScrollTop = quill.root.scrollTop;
    expect(jiaScrollTop).toBeGreaterThan(200); // real scrolling happened

    // The local caret and focus are untouched.
    const localRange = quill.getSelection();
    expect(localRange?.index).toBe(0);
    expect(localRange?.length).toBe(0);
    expect(quill.hasFocus()).toBe(true);
    expect(document.activeElement).toBe(quill.root);
    // Following never emits a local selection-change.
    expect(selectionSpy).not.toHaveBeenCalled();

    // The target end is now inside the visible scroll area.
    const jiaRange = rf.getPeerRange('jia')!;
    const endBounds = quill.selection.getBounds(
      jiaRange.index + jiaRange.length,
      0,
    );
    const rootRect = quill.root.getBoundingClientRect();
    expect(endBounds).not.toBeNull();
    expect(endBounds!.bottom).toBeLessThanOrEqual(rootRect.bottom + 2);
    expect(endBounds!.top).toBeGreaterThanOrEqual(rootRect.top - 2);

    // A message from the non-target peer does not move the viewport.
    rf.receiveMessage(
      message('yi', 's1', 2, yiStart + 20, yiEnd - yiStart - 20),
    );
    await settle();
    expect(quill.root.scrollTop).toBeCloseTo(jiaScrollTop, 0);

    // A stale seq from the target itself (pointing at the top) is rejected and
    // must not pull the viewport back.
    const stale = message('jia', 's1', 0, 0, 10);
    expect(rf.receiveMessage(stale)).toBe(false);
    rf.receiveMessage(message('jia', 'old-session', 99, 0, 10));
    await settle();
    expect(quill.root.scrollTop).toBeCloseTo(jiaScrollTop, 0);

    // Switching target to 乙 moves the viewport toward 乙's middle position.
    rf.follow('yi');
    await settle();
    const yiScrollTop = quill.root.scrollTop;
    expect(yiScrollTop).toBeLessThan(jiaScrollTop - 80);
    expect(yiScrollTop).toBeGreaterThan(40);
    expect(quill.container.getAttribute('data-review-follow-target')).toBe(
      'yi',
    );
    expect(rf.getState().status).toBe('following');

    // The stale/queued 甲 frame cannot scroll back to 甲 after the switch:
    // send a fresh 甲 message and switch in the same synchronous tick.
    rf.receiveMessage(message('jia', 's1', 3, 0, 12));
    rf.follow('yi');
    await settle();
    expect(quill.root.scrollTop).toBeCloseTo(yiScrollTop, -1);
  });

  test('user gestures pause follow; decorations keep updating; resume uses latest', async () => {
    const { quill, rf } = mountEditor({
      width: 520,
      height: 240,
      text: MANY_LINES,
    });
    setupPeer(rf, 'jia', '甲', '#dc2626');

    const lines = quill.getText().split('\n');
    const indexOfLine = (line: number) => {
      let index = 0;
      for (let i = 0; i < line; i += 1) index += lines[i].length + 1;
      return index;
    };
    const rangeForLines = (fromLine: number, toLine: number) => {
      const start = indexOfLine(fromLine);
      const end = indexOfLine(toLine) + lines[toLine].length;
      return { index: start, length: end - start };
    };

    // Start following 甲 at the document end; the viewport really scrolls.
    const endRange = rangeForLines(36, 39);
    rf.receiveMessage(message('jia', 's1', 1, endRange.index, endRange.length));
    rf.follow('jia');
    await settle();
    expect(quill.root.scrollTop).toBeGreaterThan(200);
    expect(rf.getState().status).toBe('following');

    // A wheel gesture plus the user's own scroll position pauses follow.
    quill.root.dispatchEvent(
      new WheelEvent('wheel', { bubbles: true, cancelable: true, deltaY: 180 }),
    );
    quill.root.scrollTop = 120;
    quill.root.dispatchEvent(new Event('scroll'));
    expect(rf.getState().status).toBe('paused');
    const pausedScroll = quill.root.scrollTop;
    expect(pausedScroll).toBe(120);

    // While paused, a fresh 甲 selection in the currently visible middle
    // still updates the mapped range and paints rectangles...
    const middleRange = rangeForLines(8, 10);
    rf.receiveMessage(
      message('jia', 's1', 2, middleRange.index, middleRange.length),
    );
    await settle();
    expect(rf.getPeerRange('jia')).toEqual(middleRange);
    expect(kindNodes('jia', 'range').length).toBeGreaterThan(0);
    // ...but the viewport is not moved toward the new position.
    expect(quill.root.scrollTop).toBe(pausedScroll);
    expect(rf.getState().status).toBe('paused');

    // An API-source document update (collaborative edit) maps ranges but
    // must not unpause follow.
    quill.insertText(0, 'API 协作更新', Quill.sources.API);
    await settle();
    expect(rf.getState().status).toBe('paused');
    const mappedAfterInsert = rf.getPeerRange('jia')!;
    expect(mappedAfterInsert.index).toBeGreaterThan(middleRange.index);

    // A USER-source local selection move is a manual takeover too.
    quill.setSelection(10, 0, Quill.sources.USER);
    await settle(20);
    expect(rf.getState().status).toBe('paused');

    // Resume follows the CURRENT latest position (middle range), never an old
    // queued message; the local selection move had scrolled to the top, and
    // the middle range is already near the top of the viewport.
    rf.resume();
    expect(rf.getState().status).toBe('following');
    await settle();
    expect(quill.root.scrollTop).toBeLessThan(60);
    const latest = rf.getPeerRange('jia')!;
    const endBounds = quill.selection.getBounds(
      latest.index + latest.length,
      0,
    );
    const rootRect = quill.root.getBoundingClientRect();
    expect(endBounds).not.toBeNull();
    expect(endBounds!.bottom).toBeLessThanOrEqual(rootRect.bottom + 2);
  });

  test('pointer down and user selection-change pause follow', async () => {
    const { quill, rf } = mountEditor({
      width: 520,
      height: 240,
      text: MANY_LINES,
    });
    setupPeer(rf, 'jia', '甲', '#dc2626');
    rf.receiveMessage(message('jia', 's1', 1, 3000, 200));
    rf.follow('jia');
    await settle();
    expect(rf.getState().status).toBe('following');

    quill.root.dispatchEvent(
      new PointerEvent('pointerdown', { bubbles: true }),
    );
    expect(rf.getState().status).toBe('paused');

    rf.resume();
    await settle();
    expect(rf.getState().status).toBe('following');
    quill.setSelection(20, 0, Quill.sources.USER);
    await sleep(10);
    expect(rf.getState().status).toBe('paused');
  });
});

describe('reviewFollow Delta mapping', () => {
  test('maps ranges through subsequent deltas with start-right / end-left / caret-right bias', () => {
    const { quill, rf } = mountEditor({ text: 'abcdefghij' });
    setupPeer(rf, 'p', 'p', '#000000');

    // Collapsed caret at index 5: right-biased insertion at the boundary moves it.
    rf.receiveMessage(message('p', 's1', 1, 5, 0));
    quill.insertText(5, 'XY', Quill.sources.API);
    expect(rf.getPeerRange('p')).toEqual({ index: 7, length: 0 });

    // Non-collapsed range {5,3}: start right-biased at an insertion on its start.
    rf.openSession('p', 's2');
    rf.receiveMessage(message('p', 's2', 1, 5, 3)); // covers f,g,h; end = 8
    quill.insertText(5, 'AB', Quill.sources.API);
    expect(rf.getPeerRange('p')).toEqual({ index: 7, length: 3 });

    // End left-biased: insertion exactly at the end boundary leaves the end.
    rf.openSession('p', 's3');
    rf.receiveMessage(message('p', 's3', 1, 5, 3)); // end = 8 in current doc
    quill.insertText(8, 'CD', Quill.sources.API);
    const mapped = rf.getPeerRange('p')!;
    expect(mapped.index).toBe(5);
    expect(mapped.length).toBe(3);
  });

  test('counts an embed as a single Delta unit', () => {
    const { quill, rf } = mountEditor({ text: 'abcdefghij' });
    setupPeer(rf, 'e', 'embed-peer', '#9333ea');
    rf.receiveMessage(message('e', 's1', 1, 5, 0));

    quill.insertEmbed(
      5,
      'image',
      'https://example.com/review-follow.png',
      Quill.sources.API,
    );
    // The embed occupies exactly one index unit; the caret shifts by one,
    // not by the length of the URL/value.
    expect(rf.getPeerRange('e')).toEqual({ index: 6, length: 0 });
    expect(quill.getLeaf(6)[0]?.constructor?.name).toBeTruthy();
  });

  test('shrinks a fully deleted range to a caret at the deletion point and stays in document', async () => {
    const { quill, rf } = mountEditor({
      width: 520,
      height: 260,
      text: '0123456789abcdef',
    });
    setupPeer(rf, 'd', 'deleter', '#d97706');
    rf.receiveMessage(message('d', 's1', 1, 2, 4)); // covers 2345
    await settle();
    expect(kindNodes('d', 'range').length).toBe(1);

    quill.deleteText(2, 4, Quill.sources.API);
    await settle();

    expect(rf.getPeerRange('d')).toEqual({ index: 2, length: 0 });
    const caret = kindNodes('d', 'caret');
    expect(caret.length).toBe(1);
    const caretRect = caret[0].getBoundingClientRect();
    const rootRect = quill.root.getBoundingClientRect();
    expect(caretRect.left).toBeGreaterThanOrEqual(rootRect.left - 2);
    expect(caretRect.right).toBeLessThanOrEqual(rootRect.right + 2);

    // Deleting the remaining content must never push decorations outside.
    quill.deleteText(0, quill.getLength(), Quill.sources.API);
    await settle();
    const layer = document.querySelector(
      '[data-review-follow-layer]',
    ) as HTMLElement;
    expect(layer).toBeTruthy();
    Array.from(
      layer.querySelectorAll<HTMLElement>('[data-review-kind]'),
    ).forEach((node) => {
      const rect = node.getBoundingClientRect();
      expect(rect.width).toBeGreaterThanOrEqual(0);
    });
  });
});

describe('reviewFollow isolation and lifecycle', () => {
  test('decorations never enter contents, clipboard markup or text history', async () => {
    const { quill, rf } = mountEditor({
      width: 520,
      height: 260,
      text: 'Some persistent document text.'.repeat(6),
    });
    setupPeer(rf, 'iso', '隔离甲', '#0891b2');
    rf.receiveMessage(message('iso', 's1', 1, 10, 12));
    await settle();

    // The decoration layer lives in the container but outside the editable root.
    expect(quill.root.querySelector('[data-review-follow-layer]')).toBeNull();
    expect(
      quill.container.querySelector('[data-review-follow-layer]'),
    ).toBeTruthy();

    // getContents / getText only see the real document.
    const contents = quill.getContents();
    const serialized = JSON.stringify(contents.ops);
    expect(serialized).not.toContain('review-follow');
    expect(serialized).not.toContain('隔离甲');
    expect(quill.getText()).toContain('Some persistent document text.');

    // Root HTML (the source clipboard reads) contains no decoration markup.
    expect(quill.root.innerHTML).not.toContain('ql-review-follow');

    // A user edit + undo still works and decorations keep rendering.
    quill.insertText(quill.getLength() - 1, 'XYZ', Quill.sources.USER);
    await settle();
    expect(quill.getText()).toContain('XYZ');
    quill.history.undo();
    await settle();
    expect(quill.getText()).not.toContain('XYZ');
    expect(kindNodes('iso', 'label').length).toBe(1);
  });

  test('two editors work independently and destroying one does not affect the other', async () => {
    const a = mountEditor({ width: 420, height: 220, text: MANY_LINES });
    const b = mountEditor({ width: 420, height: 220, text: MANY_LINES });

    setupPeer(a.rf, 'a-jia', 'Editor A 甲', '#dc2626');
    setupPeer(b.rf, 'b-yi', 'Editor B 乙', '#2563eb');

    const lines = a.quill.getText().split('\n');
    const indexOfLine = (quill: Quill, line: number) => {
      const ls = quill.getText().split('\n');
      let index = 0;
      for (let i = 0; i < line; i += 1) index += ls[i].length + 1;
      return index;
    };
    const aStart = indexOfLine(a.quill, 36);
    const aEnd = indexOfLine(a.quill, 39) + lines[39].length;
    const bStart = indexOfLine(b.quill, 10);
    const bEnd = indexOfLine(b.quill, 12) + lines[12].length;

    a.rf.receiveMessage(message('a-jia', 's1', 1, aStart, aEnd - aStart));
    b.rf.receiveMessage(message('b-yi', 's1', 1, bStart, bEnd - bStart));
    a.rf.follow('a-jia');
    b.rf.follow('b-yi');
    await settle();

    expect(a.quill.root.scrollTop).toBeGreaterThan(200);
    expect(b.quill.root.scrollTop).toBeGreaterThan(20);
    expect(a.quill.root.scrollTop).not.toBeCloseTo(b.quill.root.scrollTop, 0);

    // Each editor only knows its own peer.
    expect(a.rf.getState().peers.map((p) => p.peerId)).toEqual(['a-jia']);
    expect(b.rf.getState().peers.map((p) => p.peerId)).toEqual(['b-yi']);
    expect(a.host.querySelectorAll('[data-review-peer-id="b-yi"]').length).toBe(
      0,
    );
    expect(
      b.host.querySelectorAll('[data-review-peer-id="a-jia"]').length,
    ).toBe(0);

    // Destroy A: its nodes/listeners are released; B keeps working.
    a.rf.destroy();
    expect(a.host.querySelector('[data-review-follow-layer]')).toBeNull();
    expect(a.rf.receiveMessage(message('a-jia', 's1', 2, 0, 3))).toBe(false);

    b.rf.receiveMessage(
      message('b-yi', 's1', 2, bStart + 10, bEnd - bStart - 10),
    );
    await settle();
    expect(kindNodes('b-yi', 'range').length).toBeGreaterThan(0);
    expect(b.quill.root.querySelector('[data-review-follow-layer]')).toBeNull();
    expect(b.host.querySelector('[data-review-follow-layer]')).toBeTruthy();

    b.rf.destroy();
    expect(b.host.querySelector('[data-review-follow-layer]')).toBeNull();
  });

  test('late frames after destroy never scroll or resurrect decorations', async () => {
    const { quill, rf, host } = mountEditor({
      width: 520,
      height: 240,
      text: MANY_LINES,
    });
    setupPeer(rf, 'jia', '甲', '#dc2626');
    const lines = quill.getText().split('\n');
    let start = 0;
    for (let i = 0; i < 36; i += 1) start += lines[i].length + 1;
    const end = start + lines[36].length;
    rf.receiveMessage(message('jia', 's1', 1, start, end - start));
    rf.follow('jia');
    await settle();
    const scrollBeforeDestroy = quill.root.scrollTop;
    expect(scrollBeforeDestroy).toBeGreaterThan(100);
    expect(host.querySelector('[data-review-follow-layer]')).toBeTruthy();

    rf.destroy();
    expect(host.querySelector('[data-review-follow-layer]')).toBeNull();
    expect(document.getElementById('ql-review-follow-styles')).toBeNull();

    // Every post-destroy entry point must be a safe no-op.
    expect(rf.receiveMessage(message('jia', 's1', 2, 0, 10))).toBe(false);
    expect(() => rf.follow('jia')).not.toThrow();
    expect(() => rf.resume()).not.toThrow();
    expect(() => rf.pause()).not.toThrow();
    expect(() => rf.refresh()).not.toThrow();
    quill.root.dispatchEvent(new Event('scroll'));
    quill.root.dispatchEvent(new WheelEvent('wheel', { deltaY: 100 }));
    window.dispatchEvent(new Event('resize'));

    await settle(120);
    expect(host.querySelector('[data-review-follow-layer]')).toBeNull();
    expect(quill.root.scrollTop).toBe(scrollBeforeDestroy);
  });

  test('removePeer clears decorations and invalidates the active target frame', async () => {
    const { rf } = mountEditor({ width: 520, height: 240, text: MANY_LINES });
    setupPeer(rf, 'jia', '甲', '#dc2626');
    rf.receiveMessage(message('jia', 's1', 1, 3000, 200));
    rf.follow('jia');
    await settle();
    expect(kindNodes('jia', 'label').length).toBe(1);

    rf.removePeer('jia');
    await settle();
    expect(kindNodes('jia', 'label').length).toBe(0);
    expect(document.querySelector('[data-review-peer-id="jia"]')).toBeNull();
    expect(rf.getState().targetPeerId).toBeNull();
    expect(rf.getState().status).toBe('idle');

    // A queued/late message for the removed peer cannot recreate it.
    expect(rf.receiveMessage(message('jia', 's1', 2, 0, 5))).toBe(false);
    await settle();
    expect(document.querySelector('[data-review-peer-id="jia"]')).toBeNull();
  });
});
