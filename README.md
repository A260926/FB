**This repository has moved to https://code.haverbeke.berlin/codemirror/codemirror5**

# CodeMirror 5

**NOTE:** [CodeMirror 6](https://codemirror.net/) exists, and is more mobile-friendly, more accessible, better designed, and much more actively maintained.

CodeMirror is a versatile text editor implemented in JavaScript for
the browser. It is specialized for editing code, and comes with over
100 language modes and various addons that implement more advanced
editing functionality. Every language comes with fully-featured code
and syntax highlighting to help with reading and editing complex code.

A rich programming API and a CSS theming system are available for
customizing CodeMirror to fit your application, and extending it with
new functionality.

You can find more information (and the
[manual](https://codemirror.net/5/doc/manual.html)) on the [project
page](https://codemirror.net/5/). For questions and discussion, use the
[discussion forum](https://discuss.codemirror.net/).

See
[CONTRIBUTING.md](https://code.haverbeke.berlin/codemirror/codemirror5/src/branch/main/CONTRIBUTING.md)
for contributing guidelines.

The CodeMirror community aims to be welcoming to everybody. We use the
[Contributor Covenant
(1.1)](http://contributor-covenant.org/version/1/1/0/) as our code of
conduct.

### Mixed line separators

By default CodeMirror splits text at CRLF, CR and LF and serializes every
boundary back as a single separator (LF unless `lineSeparator` is set).
To edit files that mix CRLF, CR and LF while keeping each real boundary
verbatim, construct the document with the option:

```js
const doc = new CodeMirror.Doc(source, null, 0, null, null,
                               {preserveLineSeparators: true})
```

The option is only read at construction time; it is not switched at
runtime and is inherited by `copy()` and `linkedDoc()`. With it enabled:

* Strings are still split into logical lines at CRLF first, then CR, then
  LF. The optional `lineSep` argument is only a default for boundaries
  created without original separator information (omitted means LF). A
  trailing separator yields a final empty line.
* `getValue`, `getRange`, `getSelection` and `getSelections` join the
  range's real separators when no separator argument is given. An explicit
  non-empty string still forces that separator, `false` still returns the
  line array, and `''` keeps its per-method behavior.
* `indexFromPos` / `posFromIndex` measure UTF-16 offsets of the exact
  serialization. An offset inside a CRLF maps to the end of the previous
  line; the next line starts two code units later, and legal logical
  positions round-trip.
* String-form `setValue`, `replaceRange`, `replaceSelection(s)` and pasting
  keep the inserted text's own separators; boundaries outside the changed
  range are untouched. Newly created boundaries that have no original
  information use the default separator.
* Boundaries are stored on the document and in the change/history records,
  so undo/redo, `copy(true)` and `getHistory`/`setHistory` JSON round-trips
  restore the original separator kinds. Replacing a CRLF with a CR is a real
  change even when `getValue(false)` is identical.
* `linkedDoc` inherits the mode and propagates the actual boundaries in both
  directions through the shared history. The separator after a child's last
  line is not part of the child.

A browser demo is in `examples/mixed-separators.html`.

### Installation

Either get the [zip file](https://codemirror.net/5/codemirror.zip) with
the latest version, or make sure you have [Node](https://nodejs.org/)
installed and run:

    npm install codemirror@5

**NOTE**: This is the source repository for the library, and not the
distribution channel. Cloning it is not the recommended way to install
the library, and will in fact not work unless you also run the build
step.

### Quickstart

To build the project, make sure you have Node.js installed (at least version 6)
and then `npm install`. To run, just open `index.html` in your
browser (you don't need to run a webserver). Run the tests with `npm test`.
