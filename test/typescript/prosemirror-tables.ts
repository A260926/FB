import { Node as ProsemirrorNode } from 'prosemirror-model';
import { EditorState } from 'prosemirror-state';

import type {
  FillCellSelectionTarget,
  TableFillHandleOptions,
  TableRect,
} from '../../src';
import {
  CellSelection,
  fillCellSelection,
  tableEditing,
  tableFillHandle,
  TableMap,
  toggleHeader,
} from '../../src';

export const tableEditing1 = tableEditing();
export const tableWithNodeSelection = tableEditing({
  allowTableNodeSelection: true,
});

export const fillHandle = tableFillHandle();
export const fillHandleWithOptions = tableFillHandle({
  handleClassName: 'my-fill-handle',
  previewClassName: 'my-fill-preview',
} satisfies TableFillHandleOptions);

const fillTarget: FillCellSelectionTarget = { bottom: 4, right: 6 };
export const fillCommand = fillCellSelection(fillTarget);
export const fillCommandWithoutTarget = fillCellSelection({
  bottom: 2,
  right: 2,
});

const map = new TableMap(0, 0, [], null);
const table = new ProsemirrorNode();

toggleHeader('column');
toggleHeader('row');
toggleHeader('row', { useDeprecatedLogic: false });
toggleHeader('row', { useDeprecatedLogic: true });

export const tableRect: TableRect = {
  left: 10,
  top: 20,
  right: 30,
  bottom: 40,
  tableStart: 20,
  map,
  table,
};

EditorState.create({
  doc: table,
  selection: CellSelection.create(table, 0),
});
