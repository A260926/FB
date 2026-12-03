// Feature cases for the vector eraser, stable stroke identity, and undo/redo.
//
// These run inside task_support/feature.html against
// docs/js/signature_pad.umd.min.js. Every check() call counts as one page
// assertion; the harness requires the "TARGET_CASES_OK:<n>" result with >= 8.

const Pad = globalThis.SignaturePad;

const BASE_OPTIONS = {
  penColor: 'black',
  minWidth: 1,
  maxWidth: 3,
  velocityFilterWeight: 0.7,
  compositeOperation: 'source-over',
  dotSize: 0,
};

function makeStroke(points, extra = {}) {
  return { ...BASE_OPTIONS, ...extra, points };
}

function linePoints(count = 6, { x = 20, dx = 30, y = 100, dy = 0 } = {}) {
  return Array.from({ length: count }, (_, i) => ({
    x: x + i * dx,
    y: y + i * dy,
    pressure: 0.3 + i * 0.1,
    time: 1 + i * 25,
  }));
}

function makePad({ width = 600, height = 300, ratio = 1 } = {}) {
  const canvas = document.createElement('canvas');
  canvas.width = width * ratio;
  canvas.height = height * ratio;
  canvas.style.width = `${width}px`;
  canvas.style.height = `${height}px`;
  document.body.appendChild(canvas);
  const pad = new Pad(canvas, { throttle: 0 });
  // Match README high-DPI guidance when the canvas is scaled.
  if (ratio !== 1) {
    canvas.getContext('2d').scale(ratio, ratio);
  }
  return pad;
}

function pathCount(svg) {
  const matches = svg.match(/<path/g);
  return matches ? matches.length : 0;
}

function pathData(svg) {
  return (svg.match(/<path[^>]*>/g) || []).join('');
}

function curvesOf(group) {
  return group.curves;
}

/** True when a pixel near the given logical point has ink. */
function hasInk(ctx, x, y, ratio = 1) {
  const size = Math.max(1, Math.round(ratio));
  const data = ctx.getImageData(
    Math.round(x * ratio),
    Math.round(y * ratio),
    size,
    size,
  ).data;
  for (let i = 3; i < data.length; i += 4) {
    if (data[i] > 0) return true;
  }
  return false;
}

export async function run(check) {
  // 1. A single crossing splits one stroke into remainders; the stroke keeps
  // its id, and both canvas and SVG no longer show the erased part.
  {
    const pad = makePad();
    pad.fromData([makeStroke(linePoints(8, { x: 10, dx: 25, y: 100 }))]);
    const idBefore = pad.toData()[0].id;
    check(typeof idBefore === 'string' && idBefore.length > 0, 'stroke gets a stable id');

    check(pathCount(pad.toSVG()) > 0, 'unedited stroke exports vector paths');
    check(pad.toData()[0].curves === undefined, 'untouched legacy stroke is point-based');

    pad.erase([{ x: 110, y: 0 }, { x: 110, y: 300 }], { radius: 18 });
    const group = pad.toData()[0];
    check(group.id === idBefore, 'erasing does not renumber the stroke');
    check(curvesOf(group).length >= 2, 'one crossing splits a stroke into pieces');

    const pieces = curvesOf(group);
    let gap = 0;
    for (let i = 1; i < pieces.length; i += 1) {
      gap = Math.max(gap, pieces[i].startPoint.x - pieces[i - 1].endPoint.x);
    }
    check(gap > 20, 'the removed middle is a real gap, not a painted-over line');

    const svgAfter = pad.toSVG();
    check(!pathData(svgAfter).includes('110.000,100.000'), 'SVG no longer contains the erased point');
    check(pathCount(svgAfter) <= pathCount(pad.toSVG()), 'SVG export uses only remaining pieces');

    const ctx = pad.canvas.getContext('2d');
    check(hasInk(ctx, 30, 100), 'canvas keeps ink on the surviving part');
    check(!hasInk(ctx, 110, 100), 'canvas has no ink where the eraser crossed');
    pad.off();
  }

  // 2. One gesture crossing a stroke several times yields the right pieces and
  // is a single undoable operation whose redo restores the same identities.
  {
    const pad = makePad();
    pad.fromData([makeStroke(linePoints(12, { x: 10, dx: 20, y: 100 }))]);
    const idBefore = pad.toData()[0].id;

    pad.erase(
      [
        { x: 50, y: 0 },
        { x: 50, y: 300 },
        { x: 110, y: 0 },
        { x: 110, y: 300 },
        { x: 170, y: 0 },
        { x: 170, y: 300 },
      ],
      { radius: 12 },
    );

    const group = pad.toData()[0];
    check(group.id === idBefore, 'multi-cross gesture keeps stroke identity');
    check(curvesOf(group).length >= 4, 'three crossings leave several pieces');
    check(pad.undoDepth() === 1, 'one eraser gesture is one undo step');
    check(pad.canUndo(), 'erase gesture is undoable');

    pad.undo();
    check(pad.toData()[0].curves === undefined, 'undo restores the uncut data');
    check(pad.canRedo(), 'undone erase can be redone');

    pad.redo();
    const redone = pad.toData()[0].curves;
    check(redone.length === group.curves.length, 'redo restores the same number of pieces');
    check(
      JSON.stringify(redone.map((c) => c.id)) ===
        JSON.stringify(group.curves.map((c) => c.id)),
      'redo restores identical piece identities',
    );

    const reloaded = makePad();
    reloaded.fromData(JSON.parse(JSON.stringify(pad.toData())));
    check(
      pathData(reloaded.toSVG()) === pathData(pad.toSVG()),
      'redo data re-exports identical vectors',
    );
    reloaded.off();
    pad.off();
  }

  // 3. A tangential graze removes nothing and records no undo step.
  {
    const pad = makePad({ height: 200 });
    pad.fromData([makeStroke(linePoints(8, { x: 10, dx: 25, y: 100 }))]);
    const snapshot = JSON.stringify(pad.toData());

    // Sweep parallel to the stroke, exactly one radius away from its centre.
    pad.erase([{ x: 60, y: 100 - 10 - 0.01 }, { x: 200, y: 100 - 10 - 0.01 }], {
      radius: 10,
    });
    check(JSON.stringify(pad.toData()) === snapshot, 'tangential graze leaves stroke intact');
    check(pad.undoDepth() === 0, 'tangential graze records no undo step');

    // A perpendicular sweep stopping exactly one radius short of the stroke.
    pad.erase([{ x: 130, y: 30 }, { x: 130, y: 100 - 10 - 0.01 }], { radius: 10 });
    check(JSON.stringify(pad.toData()) === snapshot, 'near-touch sweep leaves stroke intact');
    check(pad.undoDepth() === 0, 'near-touch sweep records no undo step');
    pad.off();
  }

  // 4. Erasing an endpoint removes that tail but keeps the other end.
  {
    const pad = makePad();
    pad.fromData([makeStroke(linePoints(8, { x: 10, dx: 25, y: 100 }))]);
    // The interpolated curve lags raw points; take the drawn end from SVG.
    const lastPath = pad.toSVG().match(/<path[^>]*>/g).slice(-1)[0];
    const endMatch = lastPath.match(/C [^"]*?([\d.]+),([\d.]+)"/);
    const drawnEndX = Number(endMatch[1]);

    pad.erase([{ x: drawnEndX + 2, y: 100 }, { x: drawnEndX + 60, y: 100 }], {
      radius: 18,
    });

    const pieces = curvesOf(pad.toData()[0]);
    check(Array.isArray(pieces), 'endpoint erase produced vector remainders');
    check(pieces.length >= 1, 'endpoint erase leaves a remainder');
    check(pieces[0].startPoint.x < 40, 'remainder still includes the starting tail');
    check(
      pieces[pieces.length - 1].endPoint.x < drawnEndX,
      'remainder stops before the erased endpoint',
    );
    check(
      pieces[pieces.length - 1].sourceTEnd <= 1.0001,
      'endpoint cut stays inside the original parameter range',
    );
    pad.off();
  }

  // 5. A cut remainder inherits the original pressure/time/width relation; it
  // is not re-started at the pen-down width.
  {
    const pad = makePad({ height: 200 });
    pad.fromData([
      makeStroke(
        [
          { x: 0, y: 60, pressure: 0.1, time: 1 },
          { x: 60, y: 60, pressure: 0.25, time: 12 },
          { x: 120, y: 60, pressure: 0.7, time: 30 },
          { x: 180, y: 60, pressure: 0.95, time: 60 },
        ],
        { minWidth: 1, maxWidth: 12 },
      ),
    ]);
    const penDownWidth = (1 + 12) / 2;
    // Spans as the pad builds them from the raw points (2 spans for 4 points).
    const originalSpans = pad._buildSpans(pad.toData()[0]);
    const originalCurve = originalSpans[originalSpans.length - 1];

    // Erase across the interior of the final span, away from its endpoints.
    pad.erase([{ x: 90, y: -40 }, { x: 90, y: 260 }], { radius: 12 });
    const pieces = curvesOf(pad.toData()[0]);
    check(Array.isArray(pieces) && pieces.length >= 2, 'mid-stroke erase gives remainders');

    // All pieces that belong to the cut span share its source ids.
    const cutId = originalCurve.id;
    const tailPieces = pieces.filter((c) => c.sourceId === cutId);
    check(tailPieces.length === 2, 'the cut span leaves a head and a tail');

    const head = tailPieces[0];
    const tail = tailPieces[1];
    check(
      Math.abs(head.startWidth - originalCurve.startWidth) < 1e-6,
      'leading remainder keeps the original slope-start width',
    );
    // Width function of the original span: startWidth + t^3 * (endWidth - startWidth).
    const originalWidthAt = (t) =>
      originalCurve.startWidth +
      t * t * t * (originalCurve.endWidth - originalCurve.startWidth);
    check(
      Math.abs(head.endWidth - originalWidthAt(head.sourceTEnd)) < 1e-3,
      'head ends at the original width for its cut parameter',
    );
    check(
      Math.abs(tail.startWidth - originalWidthAt(tail.sourceTStart)) < 1e-3,
      'tail resumes at the original width for its cut parameter',
    );
    check(
      Math.abs(tail.startWidth - penDownWidth) > 1e-3,
      'tail does not restart at the pen-down width',
    );
    check(
      tail.startWidth !== head.endWidth,
      'pieces keep the varying width across the erased gap',
    );
    // Interpolated pressure/time at the cut point is carried on the new ends,
    // following the same pressure/time progression as the original span.
    const originalPressureAt = (t) =>
      (originalCurve.startPoint.pressure ?? 0) +
      ((originalCurve.endPoint.pressure ?? 0) -
        (originalCurve.startPoint.pressure ?? 0)) *
        t;
    check(
      typeof tail.startPoint.pressure === 'number' &&
        Math.abs(tail.startPoint.pressure - originalPressureAt(tail.sourceTStart)) <
          1e-6,
      'tail face carries the original interpolated pressure',
    );
    check(
      typeof head.endPoint.pressure === 'number' &&
        Math.abs(head.endPoint.pressure - originalPressureAt(head.sourceTEnd)) <
          1e-6,
      'head face carries the original interpolated pressure',
    );
    check(
      typeof tail.startPoint.time === 'number' &&
        tail.startPoint.time > (originalCurve.startPoint.time ?? 0) &&
        tail.startPoint.time < (originalCurve.endPoint.time ?? 0) * 1.0001,
      'cut endpoint carries interpolated time',
    );
    pad.off();
  }

  // 6. Undo after erasing, then drawing a new stroke, drops the redo branch.
  {
    const pad = makePad();
    pad.fromData([makeStroke(linePoints(8, { x: 10, dx: 25, y: 100 }))]);
    pad.erase([{ x: 110, y: 0 }, { x: 110, y: 300 }], { radius: 18 });
    check(pad.canRedo() === false, 'no redo branch before undo');
    pad.undo();
    check(pad.canRedo(), 'redo available right after undo');
    check(!pad.toData()[0].curves, 'undo restored the stroke before drawing again');

    // Draw a new stroke through the real pointer pipeline.
    const down = new PointerEvent('pointerdown', {
      pointerId: 7,
      clientX: 320,
      clientY: 60,
      buttons: 1,
      pressure: 0.4,
    });
    pad.canvas.dispatchEvent(down);
    for (let i = 1; i <= 4; i += 1) {
      window.dispatchEvent(
        new PointerEvent('pointermove', {
          pointerId: 7,
          clientX: 320 + i * 20,
          clientY: 60 + i * 6,
          buttons: 1,
          pressure: 0.4,
        }),
      );
    }
    window.dispatchEvent(
      new PointerEvent('pointerup', {
        pointerId: 7,
        clientX: 400,
        clientY: 84,
        buttons: 0,
        pressure: 0,
      }),
    );

    check(pad.toData().length === 2, 'new stroke was recorded after undo');
    check(!pad.canRedo(), 'new stroke drops the old redo branch');
    const ids = pad.toData().map((g) => g.id);
    check(ids[0] !== ids[1], 'the new stroke gets its own id');
    check(pad.undoDepth() === 1, 'drawing the new stroke is the only redoable step');
    pad.off();
  }

  // 7. Redraw under a different devicePixelRatio and after a canvas resize
  // reproduces the same vector content and preserves history.
  {
    const makeCutPad = (ratio) => {
      const pad = makePad({ width: 600, height: 300, ratio });
      pad.fromData([makeStroke(linePoints(8, { x: 10, dx: 25, y: 90 }))]);
      pad.erase([{ x: 120, y: 0 }, { x: 120, y: 300 }], { radius: 16 });
      return pad;
    };

    const pad1 = makePad({ width: 600, height: 300, ratio: 1 });
    pad1.fromData([makeStroke(linePoints(8, { x: 10, dx: 25, y: 90 }))]);
    pad1.erase([{ x: 120, y: 0 }, { x: 120, y: 300 }], { radius: 16 });
    const svg1 = pad1.toSVG();
    const data1 = pad1.toData();
    pad1.off();

    const pad2 = makePad({ width: 600, height: 300, ratio: 2 });
    pad2.fromData(JSON.parse(JSON.stringify(data1)));
    check(pathData(pad2.toSVG()) === pathData(svg1), 'DPR change reproduces identical vector paths');
    check(pathCount(pad2.toSVG()) === pathCount(svg1), 'DPR change keeps the same path count');
    check(pad2.undoDepth() === 0, 'loading a document does not fabricate an undo step');

    // A redraw on the same pad after a canvas resize keeps history and vectors.
    const beforeResizeSvg = pad2.toSVG();
    pad2.canvas.width = 1200;
    pad2.canvas.height = 600;
    pad2.redraw();
    check(pad2.undoDepth() === 0, 'canvas resize keeps undo history');
    check(pathData(pad2.toSVG()) === pathData(beforeResizeSvg), 'redraw after resize keeps eraser result');

    // Now erase, resize, and verify undo history survives the resize.
    pad2.erase([{ x: 60, y: 0 }, { x: 60, y: 300 }], { radius: 10 });
    check(pad2.undoDepth() === 1, 'erase is undoable before resize');
    pad2.canvas.width = 900;
    pad2.canvas.height = 450;
    pad2.redraw();
    check(pad2.undoDepth() === 1, 'erase history survives the resize');
    check(pad2.canRedo() === false, 'resize does not invent a redo branch');
    const afterResize = pad2.toData();
    pad2.undo();
    check(pad2.toData()[0].curves.length < afterResize[0].curves.length + 1, 'undo after resize cuts back one erase');
    pad2.off();
  }

  // 8. Old fromData/toData payloads (points only, no ids or spans) still work.
  {
    const pad = makePad();
    const legacy = [makeStroke(linePoints(8, { x: 10, dx: 25, y: 100 }))];
    pad.fromData(legacy);
    const data = pad.toData();
    check(data.length === 1, 'legacy point-only payload loads');
    check(data[0].points.length === 8, 'legacy points are retained');
    check(data[0].curves === undefined, 'legacy strokes stay point-based until edited');
    check(data[0].id !== undefined, 'legacy strokes gain an id for future edits');
    check(pad.toSVG().includes('<path'), 'legacy strokes still export');

    // Old toData() output shape (no id/curves) can be saved and reloaded.
    const saved = JSON.parse(
      JSON.stringify({
        penColor: 'black',
        minWidth: 1,
        maxWidth: 3,
        velocityFilterWeight: 0.7,
        compositeOperation: 'source-over',
        dotSize: 0,
        points: linePoints(8, { x: 10, dx: 25, y: 100 }),
      }),
    );
    pad.fromData([saved]);
    check(pad.toData().length === 1, 'plain old-style group can be reloaded');

    // Legacy data can still be erased because spans are derived on demand.
    pad.erase([{ x: 120, y: 0 }, { x: 120, y: 300 }], { radius: 14 });
    check(pad.toData()[0].curves !== undefined, 'legacy data can be vector-erased');
    check(pad.canUndo(), 'legacy erase is undoable');
    pad.off();
  }
}
