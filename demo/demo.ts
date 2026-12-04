import 'prosemirror-view/style/prosemirror.css';
import 'prosemirror-menu/style/menu.css';
import 'prosemirror-example-setup/style/style.css';
import 'prosemirror-gapcursor/style/gapcursor.css';
import '../style/tables.css';

import { exampleSetup, buildMenuItems } from 'prosemirror-example-setup';
import { keymap } from 'prosemirror-keymap';
import { MenuItem, Dropdown } from 'prosemirror-menu';
import { DOMParser, Schema } from 'prosemirror-model';
import { schema as baseSchema } from 'prosemirror-schema-basic';
import { EditorState } from 'prosemirror-state';
import type { Command } from 'prosemirror-state';
import { EditorView } from 'prosemirror-view';

import {
  addColumnAfter,
  addColumnBefore,
  deleteColumn,
  addRowAfter,
  addRowBefore,
  deleteRow,
  mergeCells,
  splitCell,
  setCellAttr,
  toggleHeaderRow,
  toggleHeaderColumn,
  toggleHeaderCell,
  goToNextCell,
  deleteTable,
  fillCellSelection,
  selectedRect,
  CellSelection,
  tableEditing,
  columnResizing,
  tableNodes,
  fixTables,
  tableFillHandle,
} from '../src';

const schema = new Schema({
  nodes: baseSchema.spec.nodes.append(
    tableNodes({
      tableGroup: 'block',
      cellContent: 'block+',
      cellAttributes: {
        background: {
          default: null,
          getFromDOM(dom) {
            return dom.style.backgroundColor || null;
          },
          setDOMAttr(value, attrs) {
            if (value) {
              attrs.style = [
                `background-color: ${value as string}`,
                attrs.style,
              ]
                .filter(Boolean)
                .map(String)
                .join('; ');
            }
          },
        },
      },
    }),
  ),
  marks: baseSchema.spec.marks,
});

const menu = buildMenuItems(schema).fullMenu;
function item(label: string, cmd: (state: EditorState) => boolean) {
  return new MenuItem({ label, select: cmd, run: cmd });
}

// Menu entry for the fill-handle operation: repeat the current cell
// selection to the largest integer-multiple rectangle that fits the table.
const fillSelectionToTable: Command = (state, dispatch) => {
  if (!(state.selection instanceof CellSelection)) return false;
  const rect = selectedRect(state);
  const stepWidth = rect.right - rect.left;
  const stepHeight = rect.bottom - rect.top;
  const right =
    rect.left +
    Math.floor((rect.map.width - rect.left) / stepWidth) * stepWidth;
  const bottom =
    rect.top +
    Math.floor((rect.map.height - rect.top) / stepHeight) * stepHeight;
  if (right <= rect.right || bottom <= rect.bottom) return false;
  return fillCellSelection({ bottom, right })(state, dispatch);
};

const tableMenu = [
  item('Insert column before', addColumnBefore),
  item('Insert column after', addColumnAfter),
  item('Delete column', deleteColumn),
  item('Insert row before', addRowBefore),
  item('Insert row after', addRowAfter),
  item('Delete row', deleteRow),
  item('Delete table', deleteTable),
  item('Merge cells', mergeCells),
  item('Split cell', splitCell),
  item('Fill selection (repeat)', fillSelectionToTable),
  item('Toggle header column', toggleHeaderColumn),
  item('Toggle header row', toggleHeaderRow),
  item('Toggle header cells', toggleHeaderCell),
  item('Make cell green', setCellAttr('background', '#dfd')),
  item('Make cell not-green', setCellAttr('background', null)),
];
menu.splice(2, 0, [new Dropdown(tableMenu, { label: 'Table' })]);

const contentElement = document.querySelector('#content');
if (!contentElement) {
  throw new Error('Failed to find #content');
}
const doc = DOMParser.fromSchema(schema).parse(contentElement);

let state = EditorState.create({
  doc,
  plugins: [
    columnResizing(),
    tableFillHandle(),
    tableEditing(),
    keymap({
      Tab: goToNextCell(1),
      'Shift-Tab': goToNextCell(-1),
    }),
  ].concat(
    exampleSetup({
      schema,
      menuContent: menu,
    }),
  ),
});
const fix = fixTables(state);
if (fix) state = state.apply(fix.setMeta('addToHistory', false));

const view = new EditorView(document.querySelector('#editor'), {
  state,
});

declare global {
  interface Window {
    view?: EditorView;
  }
}

window.view = view;

document.execCommand('enableObjectResizing', false, 'false');
document.execCommand('enableInlineTableEditing', false, 'false');
