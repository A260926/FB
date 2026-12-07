// Asynchronous cut controller for a initialized Trix editor.
//
// The selection snapshot and the external clipboard write are taken in the
// same call stack as the triggering click so that browser user activation is
// not lost. The document is only mutated after the write settles and only if
// the original range is still eligible (the body has not changed, no IME
// composition started, and the document was not reloaded).

const activeControllers = new WeakMap();

export class DisposedError extends Error {
  constructor(message = "Async cut controller has been disposed") {
    super(message);
    this.name = "DisposedError";
  }
}

const CHANGE_EVENTS = [
  "trix-document-change",
  "trix-change",
  "trix-attachment-add",
  "trix-attachment-edit",
  "trix-attachment-remove",
];

const isTrixEditorElement = (element) =>
  !!element &&
  typeof element === "object" &&
  element.nodeType === 1 &&
  !!element.editor &&
  typeof element.editor.getSelectedRange === "function" &&
  typeof element.editor.getDocument === "function";

// Map a model selection endpoint through deleting the half-open range [a, b):
//   x < a      -> x
//   a <= x <= b -> a
//   x > b      -> x - (b - a)
export function mapPositionThroughCut(x, a, b) {
  const length = b - a;
  if (x < a) return x;
  if (x <= b) return a;
  return x - length;
}

function mapRangeThroughCut(range, a, b) {
  return [
    mapPositionThroughCut(range[0], a, b),
    mapPositionThroughCut(range[1], a, b),
  ];
}

// Serialize the current Trix selection exactly like the synchronous copy
// path: the serializable selected document rendered through Trix's own
// DocumentView, with the single trailing line feed Trix appends removed from
// the plain text.
function capturePayload(editor) {
  const selectedDocument = editor.getSelectedDocument().toSerializableDocument();
  const plain = selectedDocument.toString().replace(/\n$/, "");
  const html = globalThis.Trix?.views?.DocumentView?.render?.(selectedDocument)?.innerHTML ?? "";
  return { "text/plain": plain, "text/html": html };
}

function getDocumentSelection(element) {
  const ownerDocument = element.ownerDocument;
  return ownerDocument?.getSelection?.() ?? ownerDocument?.defaultView?.getSelection?.() ?? null;
}

export function createAsyncCut({ element, write } = {}) {
  if (!isTrixEditorElement(element)) {
    throw new TypeError("createAsyncCut requires a connected, initialized trix-editor element");
  }
  if (typeof write !== "function") {
    throw new TypeError("createAsyncCut requires a write(payload) function");
  }
  if (activeControllers.has(element)) {
    throw new Error("An active async-cut controller is already bound to this trix-editor element");
  }

  const editor = element.editor;
  const ownerDocument = element.ownerDocument ?? globalThis.document;

  let stateValue = "idle"; // idle | writing | disposed
  let disposed = false;
  let composing = false;
  let current = null; // the in-flight cut record

  const bindings = [];
  const listen = (target, type, handler, options) => {
    target.addEventListener(type, handler, options);
    bindings.push([target, type, handler, options]);
  };

  const markExternalChange = () => {
    if (current && !current.settled) current.changed = true;
  };

  const onCompositionStart = () => {
    composing = true;
    // A compositionstart invalidates the waiting cut even if the composition
    // never commits any text (e.g. it is cancelled).
    if (current && !current.settled) current.compositionInvalid = true;
  };
  const onCompositionEnd = () => {
    composing = false;
  };

  listen(element, "compositionstart", onCompositionStart);
  listen(element, "compositionend", onCompositionEnd);
  listen(element, "compositioncancel", onCompositionEnd);
  for (const type of CHANGE_EVENTS) {
    listen(element, type, markExternalChange);
  }

  function state() {
    return stateValue;
  }

  function dispose() {
    if (disposed) return;
    disposed = true;
    stateValue = "disposed";
    for (const [target, type, handler, options] of bindings) {
      target.removeEventListener(type, handler, options);
    }
    bindings.length = 0;
    activeControllers.delete(element);
    // The already-issued write is not cancelled here: its settlement is
    // still observed by the in-flight promise chain below.
  }

  function settleWriteFailure(record, error) {
    record.settled = true;
    if (current === record) current = null;
    if (!disposed) stateValue = "idle";
    // No undo entry, document or selection change, and no redo clearing.
    record.rejectCut(error);
  }

  function evaluateReason(record) {
    if (disposed) return "disposed";
    if (!element.isConnected) return "detached";
    if (record.compositionInvalid || composing) return "composition";
    const managerReplaced = editor.undoManager !== record.undoManager;
    const revisionChanged = editor.composition?.revision !== record.revision;
    if (record.changed || managerReplaced || revisionChanged) return "edited";
    return null;
  }

  // Perform the actual deletion. Runs synchronously inside the settled write
  // reaction. Returns the mapped model selection.
  function commitCut(record) {
    const currentRange = Array.from(editor.getSelectedRange());
    const [a, b] = record.range;
    const mapped = mapRangeThroughCut(currentRange, a, b);

    // Remember whether the DOM Selection currently lives inside the editor.
    // Trix's render sync locks/clears/restores its own selection around the
    // document sync, so an outside selection has to be put back afterwards.
    const selection = getDocumentSelection(element);
    let domRangeInsideEditor = false;
    let outsideRange = null;
    if (selection && selection.rangeCount > 0) {
      const domRange = selection.getRangeAt(0);
      if (element.contains(domRange.startContainer) && element.contains(domRange.endContainer)) {
        domRangeInsideEditor = true;
      } else {
        try {
          outsideRange = domRange.cloneRange();
        } catch {
          outsideRange = null;
        }
      }
    }
    const focusInsideEditor = !!(ownerDocument.activeElement && element.contains(ownerDocument.activeElement));
    const syncDomSelection = focusInsideEditor || domRangeInsideEditor;

    // One independent undo step. Its snapshot captures the document before the
    // deletion and the CURRENT model selection at commit time (not the
    // original trigger range).
    editor.recordUndoEntry("Async Cut");

    // Delete exactly the original [a, b) through Trix's document pipeline;
    // Composition.setDocument drives the same synchronous render/sync path as
    // Trix's own deleteInDirection.
    const nextDocument = editor.getDocument().removeTextAtRange([a, b]);
    editor.composition.setDocument(nextDocument);

    if (syncDomSelection) {
      editor.setSelectedRange(mapped);
    } else {
      // Update only Trix's cached model location range; do not call
      // SelectionManager.setLocationRange because that writes the DOM
      // Selection and would steal it from another control.
      const locationRange = editor.getDocument().locationRangeFromRange(mapped);
      editor.selectionManager.updateCurrentLocationRange(locationRange);

      if (outsideRange) {
        try {
          const outsideSelection = getDocumentSelection(element);
          outsideSelection?.removeAllRanges();
          outsideSelection?.addRange(outsideRange);
        } catch {
          // The outside control may have disappeared; focus/selection state
          // is best-effort here and the model selection is already correct.
        }
      }
    }

    return mapped;
  }

  function settleWriteSuccess(record) {
    record.settled = true;
    const reason = evaluateReason(record);

    if (reason) {
      if (current === record) current = null;
      if (!disposed) stateValue = "idle";
      record.resolveCut({ status: "copied", reason });
      return;
    }

    try {
      commitCut(record);
      if (current === record) current = null;
      stateValue = "idle";
      record.resolveCut({ status: "cut", range: [record.range[0], record.range[1]] });
    } catch (error) {
      if (current === record) current = null;
      if (!disposed) stateValue = "idle";
      record.rejectCut(error);
    }
  }

  function cut() {
    if (disposed) {
      return Promise.reject(new DisposedError());
    }
    if (stateValue === "writing") {
      return Promise.resolve({ status: "busy" });
    }

    // Everything below runs in the caller's call stack: the selection read and
    // payload capture happen before any await or write settlement.
    let range;
    try {
      range = editor.getSelectedRange();
    } catch (error) {
      return Promise.reject(error);
    }
    if (!Array.isArray(range) || range.length !== 2 || range[0] === range[1]) {
      return Promise.resolve({ status: "empty" });
    }
    if (composing) {
      return Promise.resolve({ status: "blocked" });
    }

    let payload;
    try {
      payload = capturePayload(editor);
    } catch (error) {
      return Promise.reject(error);
    }

    const record = {
      range: [range[0], range[1]],
      payload,
      revision: editor.composition?.revision ?? 0,
      undoManager: editor.undoManager,
      compositionInvalid: false,
      changed: false,
      settled: false,
      resolveCut: null,
      rejectCut: null,
    };
    const cutPromise = new Promise((resolveCut, rejectCut) => {
      record.resolveCut = resolveCut;
      record.rejectCut = rejectCut;
    });

    current = record;
    stateValue = "writing"; // before write so a synchronous reentrant cut sees busy

    let writeResult;
    try {
      writeResult = write(payload);
    } catch (error) {
      settleWriteFailure(record, error);
      return cutPromise;
    }

    Promise.resolve(writeResult).then(
      () => settleWriteSuccess(record),
      (error) => settleWriteFailure(record, error),
    );

    return cutPromise;
  }

  const controller = { cut, state, dispose };
  activeControllers.set(element, controller);
  return controller;
}

export default createAsyncCut;
