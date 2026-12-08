export type IncompleteJsonOptions = {
  /**
   * When enabled, strings will only be emitted when their full value has been read.
   */
  prohibitPartialStrings?: boolean

  /**
   * When enabled, numbers will only be emitted when their full value has been read.
   *
   * *Note*: In plain parse mode, if the JSON consists of only a single numeric value and this option is enabled,
   * the value will *never* be emitted, as it is impossible to tell whether the number is complete.
   * This is not the case in ReadableStream mode, as the ending is explicitly signaled.
   */
  prohibitPartialNumbers?: boolean
}

/**
 * A container frame of the incremental value builder. Frames are mutable
 * scratch state; every value handed out by {@link IncompleteJson.readValue}
 * is a detached snapshot built from these frames, so published objects are
 * never mutated by later chunks.
 */
type BuilderFrame =
  | { kind: "object"; keys: string[]; values: Record<string, unknown>; currentKey: string | undefined }
  | { kind: "array"; items: unknown[] }

const SCALAR_CHARS = new Set([
  "-",
  "+",
  ".",
  "0",
  "1",
  "2",
  "3",
  "4",
  "5",
  "6",
  "7",
  "8",
  "9",
  "e",
  "E",
  "t",
  "r",
  "u",
  "f",
  "a",
  "l",
  "s",
  "n",
])

function decodeSimpleEscape(escaped: string): string {
  switch (escaped) {
    case '"':
      return '"'
    case "\\":
      return "\\"
    case "/":
      return "/"
    case "b":
      return "\b"
    case "f":
      return "\f"
    case "n":
      return "\n"
    case "r":
      return "\r"
    case "t":
      return "\t"
    default:
      return escaped
  }
}

function parseScalarRaw(raw: string): unknown {
  if (raw === "true") return true
  if (raw === "false") return false
  if (raw === "null") return null
  const n = Number(raw)
  if (Number.isNaN(n)) throw new SyntaxError(`Invalid scalar token: ${raw}`)
  return n
}

/**
 * Exact content equality used by {@link IncompleteJson.fromReadable} to decide
 * whether a chunk has produced a new value. Symbol keys carrying
 * {@link ItemDoneStreaming} are compared as well. This allocates nothing on
 * the happy shared-structure path (identical references short-circuit).
 */
function sameContent(a: unknown, b: unknown): boolean {
  if (a === b) return true
  if (a === null || b === null || typeof a !== "object" || typeof b !== "object") return false
  if (Array.isArray(a) || Array.isArray(b)) {
    if (!Array.isArray(a) || !Array.isArray(b) || a.length !== b.length) return false
    for (let i = 0; i < a.length; i++) if (!sameContent(a[i], b[i])) return false
    return sameSymbolMarkers(a, b)
  }
  const ka = Object.keys(a)
  const kb = Object.keys(b)
  if (ka.length !== kb.length) return false
  for (let i = 0; i < ka.length; i++) {
    const k = ka[i]
    if (!sameContent((a as Record<string, unknown>)[k], (b as Record<string, unknown>)[k])) return false
  }
  return sameSymbolMarkers(a, b)
}

function sameSymbolMarkers(a: object, b: object): boolean {
  const sa = Object.getOwnPropertySymbols(a)
  const sb = Object.getOwnPropertySymbols(b)
  if (sa.length !== sb.length) return false
  for (const s of sa) {
    if (!sameContent((a as any)[s], (b as any)[s])) return false
  }
  return true
}

type CheckpointKind = "none" | "string" | "number"

export class IncompleteJson<T> {
  /**
   * Parse a prefix of a JSON serialized string into as much data as possible
   * Options available to ensure atomic string/number parsing and mark completed objects
   */
  static parse<T>(
    string: string,
    options?: IncompleteJsonOptions,
  ): Incomplete<T> {
    if (!string) return undefined

    const parser = new IncompleteJson<T>(options)
    parser.addChunk(string)
    if (!options?.prohibitPartialNumbers || !string.match(/(\d|\.)$/)) {
      parser.done()
    }

    return parser.readValue()
  }

  /**
   * Parse a ReadableStream<string> of JSON data into a ReadableStream<TData> of
   * as much data as can be extracted from the stream at each moment in time.
   */
  static fromReadable<T>(
    readable: ReadableStream<string>,
    options?: IncompleteJsonOptions,
  ): ReadableStream<Incomplete<T>> {
    const parser = new IncompleteJson<T>(options)
    let prior: Incomplete<T>

    const transformer = new TransformStream<string, Incomplete<T>>({
      start() {},
      transform(chunk, controller) {
        parser.addChunk(chunk)
        const next = parser.readValue()

        // Emit after every consumed chunk whose content differs from the last
        // handed-out value; identical snapshots (e.g. a chunk that only
        // continued an unmarked token) are not enqueued again.
        if (!sameContent(next, prior)) {
          controller.enqueue(next)
          prior = next
        }
      },
      flush(controller) {
        parser.done()
        const next = parser.readValue()
        if (!sameContent(next, prior)) {
          controller.enqueue(next)
          prior = next
        }
      },
    })
    return readable.pipeThrough(transformer)
  }

  // --- chunk-boundary-safe lexical state -----------------------------------
  /**
   * Segments of the transformed (sentinel-wrapped) text. Kept as an array and
   * joined only on {@link done}, so per-character consumption does not allocate
   * a fresh growing string on every input character.
   */
  private consumedParts: string[] = []
  private unconsumed = ""
  private inString = false
  private inNumber = false

  private charsNeededToClose: string = ""
  private context: ("key" | "val" | "arr")[] = []

  private isDone = false

  // --- incremental value builder (mutable scratch, never published directly)
  private frames: BuilderFrame[] = []
  /** decoded content of the string currently being read */
  private stringValue = ""
  /** raw characters of the bare scalar token currently being read */
  private scalarRaw = ""
  /** value of a completed root-level container/scalar */
  private rootValue: unknown

  // --- latest checkpoint descriptor (the last truncation spot) -------------
  // Marks are recorded while a chunk is consumed; the snapshot tree is built
  // once per readValue call (i.e. once per chunk) from the last descriptor.
  private hasCheckpoint = false
  private checkpointDirty = false
  private cpKind: CheckpointKind = "none"
  private cpString = ""
  private cpNumber: number | undefined
  private cpDepth = 0
  /** collection length of the top frame at the mark, so non-marking tail
   *  events (a key being closed, a trailing number attached on whitespace)
   *  cannot change the checkpoint view */
  private cpTopCount = 0
  private checkpointResult: Incomplete<T> | undefined

  // --- final (done) result -------------------------------------------------
  private finalResult: Incomplete<T> | undefined

  private internalObjectStreamComplete: string
  private internalObjectRawLiteral = "value"

  private options?: IncompleteJsonOptions

  constructor(options?: IncompleteJsonOptions) {
    this.options = options
    this.internalObjectStreamComplete =
      "__" +
      Number(String(Math.random()).slice(2)).toString(36) +
      Number(String(Math.random()).slice(2)).toString(36) +
      Number(String(Math.random()).slice(2)).toString(36)
  }

  /**
   * Add a chunk of data to the stream.
   *
   * This runs in time linear to the size of the chunk.
   */
  addChunk(chunk: string) {
    if (this.isDone) throw Error("Cannot add chunk to parser marked done")

    const partialStrings = !this.options?.prohibitPartialStrings
    const partialNumbers = !this.options?.prohibitPartialNumbers

    // consume everything we didn't consume last time, then the new chunk
    const toConsume = this.unconsumed + chunk

    this.unconsumed = ""

    for (let i = 0; i < toConsume.length; i++) {
      const c = toConsume[i]

      // evaluated per character against the current context stack, so that
      // chunk boundaries (a chunk may open a container and immediately start
      // its key string) behave exactly like feeding the same text one char at
      // a time
      const inKey = this.context[0] === "key"

      // atomically consume escape sequences
      if (this.inString && c === "\\") {
        // we have seen the `\`
        i++
        const escaped = toConsume[i]
        // unicode escapes are of the form \uXXXX
        if (escaped === "u") {
          if (toConsume[i + 4] !== undefined) {
            // if we can grab 4 chars forward, consume the whole sequence
            const hex = toConsume.slice(i + 1, i + 5)
            this.consumedParts.push(c + escaped + hex)
            this.stringValue += String.fromCharCode(parseInt(hex, 16))
          } else {
            // otherwise, save the rest of the string for later
            this.unconsumed = c + escaped + toConsume.slice(i + 1, i + 5)
          }
          // we have seen either 4 chars or until the end of the string
          // (if this goes over the end the loop exists normally)
          i += 4
        } else if (escaped !== undefined) {
          // standard two char escape (\n, \t, etc.)
          this.consumedParts.push(c + escaped)
          this.stringValue += decodeSimpleEscape(escaped)
        } else {
          // end of chunk. save the \ to tack onto front of next chunk
          this.unconsumed = c
        }

        // restart from after the sequence
        continue
      }

      if (!this.inString && !isNaN(+c)) {
        this.inNumber = true
      }
      if (
        this.inNumber &&
        isNaN(+c) &&
        c !== "-" &&
        c !== "e" &&
        c !== "+" &&
        c !== "E" &&
        c !== "."
      ) {
        this.inNumber = false
        this.finishScalar()
      }

      // accumulate the raw text of a bare scalar token
      if (!this.inString) {
        if (SCALAR_CHARS.has(c)) {
          this.scalarRaw += c
        } else if (this.scalarRaw !== "") {
          this.finishScalar()
        }
      }

      // Container bookkeeping. The transformed sentinel text is retained only
      // for the exact force-complete parse in done(); the live value tree is
      // built incrementally alongside the same context/closer stack.
      if (!this.inString && c === "}") {
        this.consumedParts.push(`}, "${this.internalObjectStreamComplete}": true}`)
        this.charsNeededToClose = this.charsNeededToClose.slice(2)
        this.closeBuilderFrame()
        this.commitCheckpoint("none")
      } else if (!this.inString && c === "{") {
        this.consumedParts.push(
          `{"${this.internalObjectStreamComplete}": false, "${this.internalObjectRawLiteral}": {`,
        )
        this.charsNeededToClose = "}" + this.charsNeededToClose
        this.pushBuilderFrame("object")
      } else if (!this.inString && c === "[") {
        this.consumedParts.push(
          `{"${this.internalObjectStreamComplete}": false, "${this.internalObjectRawLiteral}": [`,
        )
        this.charsNeededToClose = "}" + this.charsNeededToClose
        this.pushBuilderFrame("array")
      } else if (!this.inString && c === "]") {
        this.consumedParts.push(`], "${this.internalObjectStreamComplete}": true}`)
        this.charsNeededToClose = this.charsNeededToClose.slice(2)
        this.closeBuilderFrame()
        this.commitCheckpoint("none")
      } else {
        // otherwise, consume the char itself
        this.consumedParts.push(c)
      }

      if (this.inString && c !== '"') {
        // ordinary (non-escape) string content; escape sequences are decoded
        // atomically in the branch above
        this.stringValue += c

        // if partial strings allowed, every location in a string is a potential truncate spot
        // EXCEPT in key strings - the following cannot be completed: { "ab
        if (!inKey && partialStrings) {
          this.commitCheckpoint("string")
        }

        // skip over the special char handling
        continue
      }

      // consuming a matching closing " - pop it from the stack
      if (c === this.charsNeededToClose[0] && c === '"') {
        this.charsNeededToClose = this.charsNeededToClose.slice(1)

        // good place to truncate, unless we're in a key
        if (!inKey) {
          this.commitCheckpoint("string")
        }
      }

      if (this.inNumber && partialNumbers) {
        // symbols found in numbers
        if (c === "e" || c === "." || c === "E") {
          // unparsable as suffixes, trim them if partials allowed
          this.commitCheckpoint("number")
        }
      }

      if (c === '"') {
        // toggle string mode
        this.inString = !this.inString

        // if we aren't prohibiting partial strings and we are starting a new string,
        // note how to close this string
        if (partialStrings && this.inString) {
          this.charsNeededToClose = '"' + this.charsNeededToClose
          this.stringValue = ""
          if (!inKey) {
            this.commitCheckpoint("string")
          }
        } else if (!this.inString) {
          // closing quote of a string
          this.completeString(inKey)
        }
      }

      if (c === ",") {
        // truncate right before the `,`
        this.commitCheckpoint("none")

        // when parsing object, comma switches from val context to key
        if (this.context[0] === "val") {
          this.context[0] = "key"
        }
      }

      // colon switches from key context to val
      if (c === ":") {
        if (this.context[0] === "key") {
          this.context[0] = "val"
        }
      }

      // in array: strings can always be truncated
      if (c === "[") {
        this.context.unshift("arr")
        this.charsNeededToClose = "]" + this.charsNeededToClose
        this.commitCheckpoint("none")
      }

      // in object: strings can be truncated in values, but not keys!
      if (c === "{") {
        this.context.unshift("key")
        this.charsNeededToClose = "}" + this.charsNeededToClose
        this.commitCheckpoint("none")
      }

      // exiting our context, pop!
      if (c === "}" || c === "]") {
        this.context.shift()
      }
    }
  }

  // --- incremental builder helpers ----------------------------------------

  private pushBuilderFrame(kind: "object" | "array") {
    if (kind === "object") {
      this.frames.push({ kind: "object", keys: [], values: {}, currentKey: undefined })
    } else {
      this.frames.push({ kind: "array", items: [] })
    }
  }

  /**
   * Finish the bare scalar token accumulated so far and attach its value to
   * the current container position.
   */
  private finishScalar() {
    const raw = this.scalarRaw
    this.scalarRaw = ""
    if (raw === "") return
    this.attachCurrentValue(parseScalarRaw(raw))
  }

  /**
   * Handle a closing quote: key strings name a property, value strings are
   * attached as the current value.
   */
  private completeString(isKey: boolean) {
    const value = this.stringValue
    this.stringValue = ""
    if (isKey) {
      const top = this.frames[this.frames.length - 1]
      if (top && top.kind === "object") {
        top.currentKey = value
        if (!top.keys.includes(value)) top.keys.push(value)
      }
      return
    }
    this.attachCurrentValue(value)
  }

  private attachCurrentValue(value: unknown) {
    const top = this.frames[this.frames.length - 1]
    if (!top) {
      this.rootValue = value
      return
    }
    if (top.kind === "object") {
      const key = top.currentKey ?? ""
      top.values[key] = value
      if (!top.keys.includes(key)) top.keys.push(key)
    } else {
      top.items.push(value)
    }
  }

  /**
   * Close the top builder frame: materialize it as a completed container
   * carrying the {@link ItemDoneStreaming} marker and attach it to its parent.
   */
  private closeBuilderFrame() {
    const frame = this.frames.pop()
    if (!frame) return
    this.attachCurrentValue(this.materializeCompletedFrame(frame))
  }

  private cloneObjectFrame(frame: Extract<BuilderFrame, { kind: "object" }>): Record<string, unknown> {
    const clone: Record<string, unknown> = {}
    // indexed loop on purpose: a `for...of` over the keys array would allocate
    // iterator-result objects on every snapshot clone
    for (let k = 0; k < frame.keys.length; k++) {
      const key = frame.keys[k]
      clone[key] = frame.values[key]
    }
    return clone
  }

  /** Materialize a frame that was closed in the input, with marker true. */
  private materializeCompletedFrame(frame: BuilderFrame): Incomplete<T> {
    if (frame.kind === "object") {
      const node = this.cloneObjectFrame(frame)
      node[ItemDoneStreaming] = true
      return node as Incomplete<T>
    }
    const node = frame.items.slice()
    ;(node as any)[ItemDoneStreaming] = true
    return node as unknown as Incomplete<T>
  }

  /**
   * Record a truncation spot. Only the latest mark of a chunk matters (the
   * snapshot is materialized once in {@link readValue}); recording keeps the
   * mark-time leaf reference and the top-frame collection boundary so the
   * lazy build is immune to non-marking events in the chunk tail.
   */
  private commitCheckpoint(kind: CheckpointKind) {
    this.hasCheckpoint = true
    this.checkpointDirty = true
    this.cpKind = kind
    this.cpDepth = this.frames.length
    const top = this.frames[this.frames.length - 1]
    this.cpTopCount = top ? (top.kind === "object" ? top.keys.length : top.items.length) : 0
    if (kind === "string") {
      this.cpString = this.stringValue
    } else if (kind === "number") {
      this.cpNumber = this.trimmedNumber()
    }
  }

  /**
   * Value of a number checkpoint whose trailing suffix char (`.`, `e`/`E`)
   * is excluded by the truncation index, e.g. `-1.` commits as `-1` and
   * `-1.3e` commits as `-1.3`.
   */
  private trimmedNumber(): number | undefined {
    const trimmed = this.scalarRaw.slice(0, -1)
    if (trimmed === "") return undefined
    const n = Number(trimmed)
    return Number.isNaN(n) ? undefined : n
  }

  /**
   * Materialize the snapshot for the recorded last mark. Open containers along
   * the path are cloned (finalized children are shared), so the returned root
   * is detached and never mutated by later chunks.
   */
  private buildCheckpoint(): Incomplete<T> {
    const kind = this.cpKind
    const activeValue = kind === "string" ? this.cpString : kind === "number" ? this.cpNumber : undefined
    const hasActive = kind !== "none"

    // root-level scalar, or a root container that was just closed
    if (this.cpDepth === 0) {
      if (hasActive) return activeValue as Incomplete<T>
      return this.rootValue as Incomplete<T>
    }

    // materialize the deepest (active) frame, truncated to its mark-time size
    let node = this.materializeTopFrame(this.frames[this.cpDepth - 1], hasActive, activeValue, this.cpTopCount)

    for (let i = this.cpDepth - 2; i >= 0; i--) {
      const parent = this.frames[i]
      if (parent.kind === "object") {
        const clone = this.cloneObjectFrame(parent)
        clone[parent.currentKey ?? ""] = node
        clone[ItemDoneStreaming] = false
        node = clone as Incomplete<T>
      } else {
        const clone = parent.items.slice()
        // the open child frame is the pending last element
        clone.push(node)
        ;(clone as any)[ItemDoneStreaming] = false
        node = clone as unknown as Incomplete<T>
      }
    }

    return node
  }

  /**
   * Materialize the top frame of a checkpoint, ignoring collection entries
   * added by non-marking tail events after the recorded mark.
   */
  private materializeTopFrame(
    frame: BuilderFrame,
    hasActive: boolean,
    activeValue: unknown,
    topCount: number,
  ): Incomplete<T> {
    if (frame.kind === "object") {
      const node: Record<string, unknown> = {}
      for (let k = 0; k < topCount && k < frame.keys.length; k++) {
        const key = frame.keys[k]
        node[key] = frame.values[key]
      }
      if (hasActive) {
        node[frame.currentKey ?? ""] = activeValue
      }
      node[ItemDoneStreaming] = false
      return node as Incomplete<T>
    }

    const node = frame.items.slice(0, topCount)
    if (hasActive) node.push(activeValue)
    ;(node as any)[ItemDoneStreaming] = false
    return node as unknown as Incomplete<T>
  }

  /**
   * Mark the stream complete.
   *
   * The final value is obtained from the same sentinel-wrapped candidate the
   * original implementation parsed, guaranteeing identical results (including
   * truncated-prefix `parse` semantics and the `ItemDoneStreaming` markers) for
   * every chunking. This runs once per parser.
   */
  done() {
    if (this.isDone) return
    this.isDone = true

    const rawData = this.consumedParts.join("") + this.charsNeededToClose
    try {
      this.finalResult = this.cachedJSONParse(rawData)
    } catch {
      // pass: this JSON parse is expected to fail in some cases,
      // for instance when IncompleteJson.parse is called without a complete stream.
      // the existing checkpoint result will still be good
    }
  }

  /**
   * Attempt to parse the consumed chunks into as much data as is available
   *
   * This operation runs in time linear to the length of the stream
   *
   * While modern JSON parsers are significantly faster than modern LLM's, care
   * should be taken on very large inputs to not call readValue more then needed
   */
  readValue(): Incomplete<T> {
    if (this.isDone) {
      // NB: a successful final value can legitimately be `null` or `""`, so
      // test for undefined rather than using nullish coalescing. When the
      // force-complete parse fails (e.g. a trailing `.` in `-1.`), the last
      // checkpoint snapshot is the correct fallback, exactly as in the
      // reference implementation.
      if (this.finalResult !== undefined) return this.finalResult
      return this.readCheckpoint()
    }

    return this.readCheckpoint()
  }

  /** Materialize the latest recorded checkpoint once per chunk. */
  private readCheckpoint(): Incomplete<T> {
    if (!this.hasCheckpoint) {
      return undefined
    }
    if (this.checkpointDirty || this.checkpointResult === undefined) {
      this.checkpointResult = this.buildCheckpoint()
      this.checkpointDirty = false
    }
    return this.checkpointResult
  }

  private rawParseCache = { key: "", value: undefined as Incomplete<T> }
  private cachedJSONParse(str: string): Incomplete<T> {
    if (str !== this.rawParseCache.key) {
      this.rawParseCache = {
        key: str,
        value: JSON.parse(str, (k, v) => {
          if (
            typeof v === "object" &&
            v &&
            this.internalObjectStreamComplete in v
          ) {
            const raw = v[this.internalObjectRawLiteral]
            raw[ItemDoneStreaming] = v[this.internalObjectStreamComplete]

            return raw
          }
          return v
        }),
      }
    }
    return this.rawParseCache.value
  }
}

const PollyfillTextDecoderStream = () => {
  try {
    return new TextDecoderStream()
  } catch {
    const decoder = new TextDecoder()
    return new TransformStream<Uint8Array, string>({
      transform(chunk, controller) {
        const text = decoder.decode(chunk, { stream: true })
        if (text.length !== 0) {
          controller.enqueue(text)
        }
      },
      flush(controller) {
        const text = decoder.decode()
        if (text.length !== 0) {
          controller.enqueue(text)
        }
      },
    })
  }
}

/**
 * Given an OpenAi streaming style `Response`, convert it to either an error object
 * if request was unsuccessful, or a `ReadableStream<string>` of
 * `*.choices[0].delta.content` values for each line received
 */
export const ReadableFromOpenAIResponse = (
  response: Response,
):
  | (ReadableStream<string> & { error?: never })
  | {
      error: Promise<{ error: { message: string; type: string; code: string } }>
    } => {
  if (response.status !== 200) {
    return { error: response.json() }
  }
  if (!response.body) {
    throw Error("Response is non-erroneous but has no body.")
  }

  let partial = ""

  return response.body.pipeThrough(PollyfillTextDecoderStream()).pipeThrough(
    new TransformStream<string, string>({
      transform(value, controller) {
        const chunk = partial + value
        partial = ""

        const lines = chunk
          .split("\n\n")
          .map((x) => x.trim())
          .filter((x) => x && x.startsWith("data: "))
          .map((x) => x.slice("data: ".length))

        for (const line of lines) {
          if (line === "[DONE]") {
            break
          }
          try {
            const json = JSON.parse(line)
            const content = json.choices[0].delta.content

            if (content !== undefined) {
              controller.enqueue(content)
            }
          } catch {
            // data line incomplete?
            partial += "data: " + line
          }
        }
      },
    }),
  )
}

/**
 * Convert an `ReadableStream` to a `AsyncIterable` for use in `for await (... of ... ) { ... }` loops
 *
 * By the spec, a `ReadableStream` is already `AsyncIterable`, but most browsers to not support this (server-side support is better).
 *
 * See https://github.com/microsoft/TypeScript/issues/29867, https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Statements/for-await...of
 */
export async function* AsAsyncIterable<T>(
  readable: ReadableStream<T>,
): AsyncIterable<T> {
  const reader = readable.getReader()
  try {
    while (true) {
      const { done, value } = await reader.read()
      if (done) return
      yield value
    }
  } finally {
    reader.releaseLock()
  }
}

/**
 * Symbolic sentinel added to objects/arrays when the stream has completed defining the value.
 *
 * This will be present as a symbolic key with value `true` on all objects/arrays that
 * have finished streaming, and will be missing otherwise.
 *
 * Ex:
 * ```ts
 * const values = IncompleteJson.parse<{ value: string }[]>(
 *   '[{"value": "a"}, {"value": "ab',
 * )
 *
 * values?.[ItemDoneStreaming]      // false
 * values?.[0]?.[ItemDoneStreaming] // true
 * values?.[1]?.[ItemDoneStreaming] // false
 * ```
 */
export const ItemDoneStreaming = Symbol("gjp-4-gpt.ItemDoneStreaming")

/**
 * Deep partial of `T`
 *
 * When `S` is defined, reading `[S]: true` from an object anywhere in the tree
 * coerces it and all its children back into a non-partial (`Complete<>`) mode.
 */
export type Incomplete<T> =
  | (T extends (infer V)[]
      ?
          | Complete<V[]>
          | ({ [ItemDoneStreaming]?: never } & Exclude<
              Incomplete<V>,
              undefined
            >[])
      : T extends object
      ?
          | Complete<T>
          | ({ [ItemDoneStreaming]?: never } & {
              [P in keyof T]?: Incomplete<T[P]>
            })
      : T)
  | undefined

/**
 * Deeply adds the entry `[S]: true` to every object in `T`
 */
export type Complete<T> = T extends (infer V)[]
  ? { [ItemDoneStreaming]: true } & Complete<V>[]
  : T extends object
  ? { [ItemDoneStreaming]: true } & {
      [P in keyof T]: Complete<T[P]>
    }
  : T
