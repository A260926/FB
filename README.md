# xterm.js parser core

Subset of [xterm.js](https://github.com/xtermjs/xterm.js) (MIT) containing the escape
sequence parser: the VT500-style state machine, CSI parameters/sub-parameters, the
OSC/DCS/APC sub-parsers with their string handlers, and the UTF-8/UTF-16 input decoders.

```
npm install --offline
npm run build        # tsc -> out/
npm run replay       # replay samples/capture.bin through the parser
```
