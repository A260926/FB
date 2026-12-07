import { getLine } from "../line/utils_line.js"

// Split a string into logical lines, at the same time recording the
// exact separator string that was found at every line boundary. CRLF
// is matched before a lone CR or LF. A trailing separator produces a
// final, empty line.
export function splitLinesWithSeps(str) {
  let lines = [], seps = [], pos = 0, len = str.length
  while (true) {
    let found = -1, sep = null
    for (let i = pos; i < len; ++i) {
      let code = str.charCodeAt(i)
      if (code == 13) {
        found = i
        if (i + 1 < len && str.charCodeAt(i + 1) == 10) {
          sep = "\r\n"
        } else {
          sep = "\r"
        }
        break
      } else if (code == 10) {
        found = i; sep = "\n"; break
      }
    }
    if (found < 0) {
      lines.push(str.slice(pos))
      break
    }
    lines.push(str.slice(pos, found))
    seps.push(sep)
    pos = found + sep.length
  }
  return {lines: lines, seps: seps}
}

// The separator stored on the line that ends a boundary. When a
// boundary was created without any original separator information
// (for example from an internal line array), the document's default
// separator is used.
export function separatorAfter(doc, lineNo) {
  let line = getLine(doc, lineNo)
  return line.sepAfter != null ? line.sepAfter : doc.lineSeparator()
}

// Separator strings for the boundaries after lines from..to-1. Only
// boundaries that actually have a following line in the document are
// returned, so the separator after the last line is never invented.
export function separatorsBetween(doc, from, to) {
  let out = [], last = doc.first + doc.size - 1
  for (let n = from; n < to && n < last; ++n)
    out.push(separatorAfter(doc, n))
  return out
}

// Separator strings for a range given by two positions. getBetween
// always produces end.line - start.line + 1 entries (possibly with
// an empty first or last entry), so the number of joining
// separators is end.line - start.line.
export function separatorsForPositions(doc, start, end) {
  return separatorsBetween(doc, start.line, end.line)
}

// Join an array of line strings using the given (possibly absent)
// separator strings. Missing entries fall back to the document's
// default separator.
export function joinLinesWithSeparators(lines, seps, fallback) {
  let out = lines.length ? lines[0] : ""
  for (let i = 1; i < lines.length; ++i) {
    let sep = seps && seps[i - 1] != null ? seps[i - 1] : fallback
    out += sep + lines[i]
  }
  return out
}
