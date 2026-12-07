Node.js 22+ runs the supplied production source directly. No install command or network is required. The complete Domino 2.1.6 runtime and BSD license are tracked under vendor/domino; no node_modules is used. Tabulator's MIT license and production JavaScript/SCSS closure are included.

Run node task_support/run.cjs baseline for existing nested columns, ordinary sibling moves and input editing. This imports TabulatorFull and executes actual ColumnManager/MoveColumns/Row code with Domino DOM mutation and deterministic geometry. The geometry shim is not a CSS layout engine; it cannot establish actual browser pixels.

The requested new suite belongs at test/column-tree.cjs. Register the tree, identity, gesture, redraw and legacy groups through task_support/check.cjs test(name, async t => ...). Assertions are t.ok/equal/notEqual/deepEqual/notDeepEqual/match/throws/rejects. Each group must execute an assertion; skip/todo and duplicate or absent groups fail. Run node task_support/run.cjs target. The target file is intentionally absent in the initial workspace.

fixtures/columns.mjs supplies columns(), rows(), byTitle(table,title), and leafOrder(table). task_support/table.mjs supplies createTable(options), returning {table}. task_support/dom.mjs supplies the Window, document, settle(), scroll(), and deterministic frame processing. Helpers create actual production tables, not alternate column state.

node task_support/serve.cjs serves example/index.html and native ESM sources for a normal browser. example/tabulator.css was generated from the included upstream SCSS with Sass 1.89.2 and needs no runtime compiler.

The bundler-oriented upstream package metadata is replaced by an ESM workspace package. Three extensionless imports in SelectRange/Range.js, Spreadsheet/Sheet.js and Spreadsheet/Spreadsheet.js only gained .js so the unbundled source entry can load. Production behavior is otherwise unmodified. The corresponding originals and exact patch are source provenance records.
