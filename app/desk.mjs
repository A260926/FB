import { createAsyncCut } from './async-cut.mjs';

const defaultClipboardWrite = (payload) => {
  const items = [
    new ClipboardItem(
      Object.fromEntries(
        Object.entries(payload).map(([type, value]) => [type, new Blob([value], { type })])
      )
    ),
  ];
  return navigator.clipboard.write(items);
};

export async function mountDesk(
  root,
  {
    html = '<div>Alpha <strong>bravo</strong> charlie</div><div>Second line</div>',
    write = defaultClipboardWrite,
  } = {}
) {
  root.innerHTML =
    '<button data-copy>复制选区</button><button data-cut>异步剪切</button><button data-undo>撤销</button><button data-redo>重做</button><output></output><trix-editor></trix-editor>';
  const element = root.querySelector('trix-editor');
  while (!element.editor) await new Promise((r) => setTimeout(r, 0));
  const editor = element.editor;
  editor.loadHTML(html);
  const status = root.querySelector('output');

  const cutter = createAsyncCut({ element, write });

  const desk = {
    element,
    editor,
    status,
    cutter,
    cut() {
      return cutter.cut();
    },
    copySelection(write) {
      const doc = editor.getSelectedDocument().toSerializableDocument();
      const payload = {
        'text/plain': doc.toString().replace(/\n$/, ''),
        'text/html': globalThis.Trix.views.DocumentView.render(doc).innerHTML,
      };
      return write(payload);
    },
    dispose() {
      cutter.dispose();
      root.replaceChildren();
    },
  };

  root.querySelector('[data-copy]').onclick = async () => {
    try {
      await desk.copySelection((p) =>
        navigator.clipboard.write([
          new ClipboardItem(
            Object.fromEntries(
              Object.entries(p).map(([k, v]) => [k, new Blob([v], { type: k })])
            )
          ),
        ])
      );
      status.textContent = 'copied';
    } catch (e) {
      status.textContent = e.message;
    }
  };

  root.querySelector('[data-cut]').onclick = () => {
    desk
      .cut()
      .then(
        (result) => {
          status.textContent =
            result.status +
            (result.reason ? ':' + result.reason : '') +
            (result.range ? ' ' + JSON.stringify(result.range) : '');
        },
        (error) => {
          status.textContent = error?.message ?? String(error);
        }
      );
  };

  root.querySelector('[data-undo]').onclick = () => {
    element.focus();
    editor.undo();
  };
  root.querySelector('[data-redo]').onclick = () => {
    element.focus();
    editor.redo();
  };

  return desk;
}
