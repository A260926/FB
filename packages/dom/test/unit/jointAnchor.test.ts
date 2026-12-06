import {describe, expect, test} from 'vitest';

import {
  createDomJointAnchorFragments,
  measureDomJointAnchorSource,
} from '../../src/jointAnchor';

function fakeDomRect(init: {
  x: number;
  y: number;
  width: number;
  height: number;
}): DOMRect {
  return {
    x: init.x,
    y: init.y,
    left: init.x,
    top: init.y,
    right: init.x + init.width,
    bottom: init.y + init.height,
    width: init.width,
    height: init.height,
    toJSON: () => ({}),
  } as unknown as DOMRect;
}

describe('measureDomJointAnchorSource', () => {
  test('accepts a plain rectangle as a single-line fragment', () => {
    const measurement = measureDomJointAnchorSource({
      x: 10,
      y: 20,
      width: 100,
      height: 12,
    });
    expect(measurement.rects).toEqual([{x: 10, y: 20, width: 100, height: 12}]);
    expect(measurement.rect).toEqual({x: 10, y: 20, width: 100, height: 12});
  });

  test('maps an element’s discrete client rects (wrapped lines)', () => {
    const mark = document.createElement('mark');
    mark.getClientRects = () =>
      [
        fakeDomRect({x: 40, y: 40, width: 200, height: 12}),
        fakeDomRect({x: 40, y: 80, width: 160, height: 12}),
      ] as unknown as DOMRectList;
    mark.getBoundingClientRect = () =>
      fakeDomRect({x: 40, y: 40, width: 200, height: 52});

    const measurement = measureDomJointAnchorSource(mark);
    expect(measurement.rects).toEqual([
      {x: 40, y: 40, width: 200, height: 12},
      {x: 40, y: 80, width: 160, height: 12},
    ]);
    // Union fallback spans both lines.
    expect(measurement.rect).toEqual({x: 40, y: 40, width: 200, height: 52});
  });

  test('maps a Range’s client rects and resolves its start element', () => {
    const host = document.createElement('div');
    const text = document.createTextNode('annotated text');
    host.appendChild(text);
    document.body.appendChild(host);

    const range = document.createRange();
    range.setStart(text, 0);
    range.setEnd(text, 4);
    range.getClientRects = () =>
      [
        fakeDomRect({x: 5, y: 6, width: 40, height: 14}),
      ] as unknown as DOMRectList;
    range.getBoundingClientRect = () =>
      fakeDomRect({x: 5, y: 6, width: 40, height: 14});

    const measurement = measureDomJointAnchorSource(range);
    expect(measurement.rects).toEqual([{x: 5, y: 6, width: 40, height: 14}]);
    // Clip measurement walks the real ancestor chain without throwing.
    expect(measurement.clipRect).toBeDefined();

    host.remove();
  });

  test('passes explicit descriptor rects and clip rect through', () => {
    const measurement = measureDomJointAnchorSource({
      id: 'custom',
      rects: [{x: 1, y: 2, width: 3, height: 4}],
      clipRect: {x: 0, y: 0, width: 100, height: 100},
    });
    expect(measurement.id).toBe('custom');
    expect(measurement.rects).toEqual([{x: 1, y: 2, width: 3, height: 4}]);
    expect(measurement.clipRect).toEqual({x: 0, y: 0, width: 100, height: 100});
  });
});

describe('createDomJointAnchorFragments', () => {
  test('uses data-fragment-id / element id as the stable fragment id', () => {
    const mark = document.createElement('mark');
    mark.setAttribute('data-fragment-id', 'f7');
    mark.getClientRects = () =>
      [
        fakeDomRect({x: 0, y: 0, width: 10, height: 10}),
      ] as unknown as DOMRectList;

    const byDataAttr = createDomJointAnchorFragments([mark]);
    expect(byDataAttr[0].id).toBe('f7');

    const titled = document.createElement('mark');
    titled.id = 'custom-anchor';
    titled.getClientRects = () =>
      [
        fakeDomRect({x: 0, y: 0, width: 10, height: 10}),
      ] as unknown as DOMRectList;
    expect(createDomJointAnchorFragments([titled])[0].id).toBe('custom-anchor');

    const plain = document.createElement('mark');
    plain.getClientRects = () =>
      [
        fakeDomRect({x: 0, y: 0, width: 10, height: 10}),
      ] as unknown as DOMRectList;
    expect(createDomJointAnchorFragments([plain])[0].id).toBe(0);
  });

  test('builds re-measuring fragments with stable ids', async () => {
    const first = document.createElement('mark');
    first.getClientRects = () =>
      [
        fakeDomRect({x: 0, y: 0, width: 10, height: 10}),
      ] as unknown as DOMRectList;

    const second = document.createElement('mark');
    second.getClientRects = () =>
      [
        fakeDomRect({x: 0, y: 100, width: 10, height: 10}),
      ] as unknown as DOMRectList;

    const fragments = createDomJointAnchorFragments([first, second]);
    expect(fragments.map((f) => f.id)).toEqual([0, 1]);
    expect(fragments[0].rects).toEqual([{x: 0, y: 0, width: 10, height: 10}]);

    // Scrolling changes the measured viewport rect; the fragment's measure
    // hook re-reads the live DOM instead of caching stale geometry.
    first.getClientRects = () =>
      [
        fakeDomRect({x: 0, y: 40, width: 10, height: 10}),
      ] as unknown as DOMRectList;
    const remeasured = await fragments[0].measure!();
    expect(remeasured.rects).toEqual([{x: 0, y: 40, width: 10, height: 10}]);
  });
});
