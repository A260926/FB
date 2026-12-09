import { TransformOptions } from 'stream'
import {
  Mode,
  bindComplete,
  parseComplete,
  closeComplete,
  noData,
  portalSuspended,
  copyDone,
  replicationStart,
  emptyQuery,
  ReadyForQueryMessage,
  CommandCompleteMessage,
  CopyDataMessage,
  CopyResponse,
  NotificationResponseMessage,
  RowDescriptionMessage,
  ParameterDescriptionMessage,
  Field,
  DataRowMessage,
  ParameterStatusMessage,
  BackendKeyDataMessage,
  DatabaseError,
  BackendMessage,
  MessageName,
  AuthenticationMD5Password,
  NoticeMessage,
} from './messages'
import { BufferReader } from './buffer-reader'

// every message is prefixed with a single byte
const CODE_LENGTH = 1
// every message has an int32 length which includes itself but does
// NOT include the code in the length
const LEN_LENGTH = 4

const HEADER_LENGTH = CODE_LENGTH + LEN_LENGTH

// A placeholder for a `BackendMessage`’s length value that will be set after construction.
const LATEINIT_LENGTH = -1

// Once the parser has drained a parse() call, the only bytes it still needs to
// keep are the prefix of the next incomplete message. The queue's retained
// Buffer capacity is `queueOffset + pendingLength` (the consumed prefix of the
// front segment plus the pending tail). When that exceeds this bound and the
// tail itself is not a huge in-flight message, copy just the tail into one
// exact-size parser-owned buffer and release the old segments, so the parser's
// own retained memory stays bounded after a very large message followed by
// ordinary small rows.
const MAX_RETAINED_BYTES = 256 * 1024

export type Packet = {
  code: number
  packet: Buffer
}

const emptyBuffer = Buffer.allocUnsafe(0)

type StreamOptions = TransformOptions & {
  mode: Mode
}

const enum MessageCodes {
  DataRow = 0x44, // D
  ParseComplete = 0x31, // 1
  BindComplete = 0x32, // 2
  CloseComplete = 0x33, // 3
  CommandComplete = 0x43, // C
  ReadyForQuery = 0x5a, // Z
  NoData = 0x6e, // n
  NotificationResponse = 0x41, // A
  AuthenticationResponse = 0x52, // R
  ParameterStatus = 0x53, // S
  BackendKeyData = 0x4b, // K
  ErrorMessage = 0x45, // E
  NoticeMessage = 0x4e, // N
  RowDescriptionMessage = 0x54, // T
  ParameterDescriptionMessage = 0x74, // t
  PortalSuspended = 0x73, // s
  ReplicationStart = 0x57, // W
  EmptyQuery = 0x49, // I
  CopyIn = 0x47, // G
  CopyOut = 0x48, // H
  CopyDone = 0x63, // c
  CopyData = 0x64, // d
}

export type MessageCallback = (msg: BackendMessage) => void

export class Parser {
  // Network segments containing unconsumed bytes, in arrival order. Every
  // segment is a Buffer handed to parse() by the caller (a socket read chunk,
  // for example). The parser only reads from these buffers and never mutates
  // them, so Buffer slices handed out to callbacks (e.g. CopyData chunks)
  // stay valid and unchanged no matter how the queue is later advanced.
  private queue: Buffer[] = []
  // Index of the first unconsumed byte inside `queue[0]`.
  private queueOffset: number = 0
  // Total number of unconsumed bytes across the queue.
  private pendingLength: number = 0

  private reader = new BufferReader()
  private mode: Mode

  constructor(opts?: StreamOptions) {
    if (opts?.mode === 'binary') {
      throw new Error('Binary mode not supported yet')
    }
    this.mode = opts?.mode || 'text'
  }

  public parse(buffer: Buffer, callback: MessageCallback): void {
    if (buffer.length === 0) {
      return
    }

    this.queue.push(buffer)
    this.pendingLength += buffer.length

    // Emit every message whose full byte range is available. A message is
    // delivered in the same parse() call in which its final byte arrived.
    while (this.pendingLength >= HEADER_LENGTH) {
      // code is 1 byte long - it identifies the message type
      const code = this.readQueueByte(0)
      // length is 1 Uint32BE - it is the length of the message EXCLUDING the code
      const length = this.readQueueUInt32BE(CODE_LENGTH)
      const fullMessageLength = CODE_LENGTH + length
      if (fullMessageLength > this.pendingLength) {
        // The message is incomplete; wait for the next segment.
        break
      }

      const message = this.handlePacket(code, length)
      callback(message)
      this.consume(fullMessageLength)
    }

    this.compactRetainedTail()
  }

  // Read the byte at `logicalOffset` from the start of the unconsumed stream,
  // crossing segment boundaries as needed.
  private readQueueByte(logicalOffset: number): number {
    let segmentIndex = 0
    let offset = this.queueOffset + logicalOffset
    while (offset >= this.queue[segmentIndex].length) {
      offset -= this.queue[segmentIndex].length
      segmentIndex += 1
    }
    return this.queue[segmentIndex][offset]
  }

  private readQueueUInt32BE(logicalOffset: number): number {
    return (
      ((this.readQueueByte(logicalOffset) << 24) |
        (this.readQueueByte(logicalOffset + 1) << 16) |
        (this.readQueueByte(logicalOffset + 2) << 8) |
        this.readQueueByte(logicalOffset + 3)) >>>
      0
    )
  }

  // Advance past `bytes` consumed message bytes, dropping fully consumed
  // segments from the front of the queue.
  private consume(bytes: number): void {
    let remaining = bytes
    while (remaining > 0) {
      const segment = this.queue[0]
      const available = segment.length - this.queueOffset
      if (remaining < available) {
        this.queueOffset += remaining
        remaining = 0
      } else {
        remaining -= available
        this.queue.shift()
        this.queueOffset = 0
      }
    }
    this.pendingLength -= bytes
  }

  // Keep the parser's own retained memory bounded after large messages: if the
  // queued segments' capacity (consumed prefix plus pending tail) exceeds the
  // bound and the pending tail is itself bounded, coalesce the tail into one
  // exact-size parser-owned buffer and release the old segments.
  private compactRetainedTail(): void {
    if (this.pendingLength === 0) {
      this.queue = []
      this.queueOffset = 0
      return
    }

    const retainedCapacity = this.queueOffset + this.pendingLength
    if (retainedCapacity <= MAX_RETAINED_BYTES || this.pendingLength > MAX_RETAINED_BYTES) {
      return
    }

    const tail = Buffer.allocUnsafe(this.pendingLength)
    let written = 0
    let segmentIndex = 0
    let offset = this.queueOffset
    while (written < this.pendingLength) {
      const segment = this.queue[segmentIndex]
      const available = segment.length - offset
      const chunkLength = Math.min(available, this.pendingLength - written)
      segment.copy(tail, written, offset, offset + chunkLength)
      written += chunkLength
      offset += chunkLength
      if (offset === segment.length) {
        segmentIndex += 1
        offset = 0
      }
    }

    this.queue = [tail]
    this.queueOffset = 0
  }

  private handlePacket(code: number, length: number): BackendMessage {
    const { reader } = this

    // Position the reader at the message body (after the code and length) over
    // the pending segment queue. The reader walks segment boundaries itself,
    // so messages split across arbitrary network reads parse identically to a
    // message handed over in one contiguous buffer.
    reader.setSegments(this.queue, 0, this.queueOffset)
    reader.skip(HEADER_LENGTH)

    let message: BackendMessage

    switch (code) {
      case MessageCodes.BindComplete:
        message = bindComplete
        break
      case MessageCodes.ParseComplete:
        message = parseComplete
        break
      case MessageCodes.CloseComplete:
        message = closeComplete
        break
      case MessageCodes.NoData:
        message = noData
        break
      case MessageCodes.PortalSuspended:
        message = portalSuspended
        break
      case MessageCodes.CopyDone:
        message = copyDone
        break
      case MessageCodes.ReplicationStart:
        message = replicationStart
        break
      case MessageCodes.EmptyQuery:
        message = emptyQuery
        break
      case MessageCodes.DataRow:
        message = parseDataRowMessage(reader)
        break
      case MessageCodes.CommandComplete:
        message = parseCommandCompleteMessage(reader)
        break
      case MessageCodes.ReadyForQuery:
        message = parseReadyForQueryMessage(reader)
        break
      case MessageCodes.NotificationResponse:
        message = parseNotificationMessage(reader)
        break
      case MessageCodes.AuthenticationResponse:
        message = parseAuthenticationResponse(reader, length)
        break
      case MessageCodes.ParameterStatus:
        message = parseParameterStatusMessage(reader)
        break
      case MessageCodes.BackendKeyData:
        message = parseBackendKeyData(reader)
        break
      case MessageCodes.ErrorMessage:
        message = parseErrorMessage(reader, 'error')
        break
      case MessageCodes.NoticeMessage:
        message = parseErrorMessage(reader, 'notice')
        break
      case MessageCodes.RowDescriptionMessage:
        message = parseRowDescriptionMessage(reader)
        break
      case MessageCodes.ParameterDescriptionMessage:
        message = parseParameterDescriptionMessage(reader)
        break
      case MessageCodes.CopyIn:
        message = parseCopyInMessage(reader)
        break
      case MessageCodes.CopyOut:
        message = parseCopyOutMessage(reader)
        break
      case MessageCodes.CopyData:
        message = parseCopyData(reader, length)
        break
      default:
        return new DatabaseError('received invalid response: ' + code.toString(16), length, 'error')
    }

    reader.setBuffer(0, emptyBuffer)

    message.length = length
    return message
  }
}

const parseReadyForQueryMessage = (reader: BufferReader) => {
  const status = reader.string(1)
  return new ReadyForQueryMessage(LATEINIT_LENGTH, status)
}

const parseCommandCompleteMessage = (reader: BufferReader) => {
  const text = reader.cstring()
  return new CommandCompleteMessage(LATEINIT_LENGTH, text)
}

const parseCopyData = (reader: BufferReader, length: number) => {
  const chunk = reader.bytes(length - 4)
  return new CopyDataMessage(LATEINIT_LENGTH, chunk)
}

const parseCopyInMessage = (reader: BufferReader) => parseCopyMessage(reader, 'copyInResponse')

const parseCopyOutMessage = (reader: BufferReader) => parseCopyMessage(reader, 'copyOutResponse')

const parseCopyMessage = (reader: BufferReader, messageName: MessageName) => {
  const isBinary = reader.byte() !== 0
  const columnCount = reader.int16()
  const message = new CopyResponse(LATEINIT_LENGTH, messageName, isBinary, columnCount)
  for (let i = 0; i < columnCount; i++) {
    message.columnTypes[i] = reader.int16()
  }
  return message
}

const parseNotificationMessage = (reader: BufferReader) => {
  const processId = reader.int32()
  const channel = reader.cstring()
  const payload = reader.cstring()
  return new NotificationResponseMessage(LATEINIT_LENGTH, processId, channel, payload)
}

const parseRowDescriptionMessage = (reader: BufferReader) => {
  const fieldCount = reader.int16()
  const message = new RowDescriptionMessage(LATEINIT_LENGTH, fieldCount)
  for (let i = 0; i < fieldCount; i++) {
    message.fields[i] = parseField(reader)
  }
  return message
}

const parseField = (reader: BufferReader) => {
  const name = reader.cstring()
  const tableID = reader.uint32()
  const columnID = reader.int16()
  const dataTypeID = reader.uint32()
  const dataTypeSize = reader.int16()
  const dataTypeModifier = reader.int32()
  const mode = reader.int16() === 0 ? 'text' : 'binary'
  return new Field(name, tableID, columnID, dataTypeID, dataTypeSize, dataTypeModifier, mode)
}

const parseParameterDescriptionMessage = (reader: BufferReader) => {
  const parameterCount = reader.int16()
  const message = new ParameterDescriptionMessage(LATEINIT_LENGTH, parameterCount)
  for (let i = 0; i < parameterCount; i++) {
    // OIDs are unsigned, same as dataTypeID in parseField above
    message.dataTypeIDs[i] = reader.uint32()
  }
  return message
}

const parseDataRowMessage = (reader: BufferReader) => {
  const fieldCount = reader.int16()
  const fields: any[] = new Array(fieldCount)
  for (let i = 0; i < fieldCount; i++) {
    const len = reader.int32()
    // a -1 for length means the value of the field is null
    fields[i] = len === -1 ? null : reader.string(len)
  }
  return new DataRowMessage(LATEINIT_LENGTH, fields)
}

const parseParameterStatusMessage = (reader: BufferReader) => {
  const name = reader.cstring()
  const value = reader.cstring()
  return new ParameterStatusMessage(LATEINIT_LENGTH, name, value)
}

const parseBackendKeyData = (reader: BufferReader) => {
  const processID = reader.int32()
  const secretKey = reader.int32()
  return new BackendKeyDataMessage(LATEINIT_LENGTH, processID, secretKey)
}

const parseAuthenticationResponse = (reader: BufferReader, length: number) => {
  const code = reader.int32()
  // TODO(bmc): maybe better types here
  const message: BackendMessage & any = {
    name: 'authenticationOk',
    length,
  }

  switch (code) {
    case 0: // AuthenticationOk
      break
    case 3: // AuthenticationCleartextPassword
      if (message.length === 8) {
        message.name = 'authenticationCleartextPassword'
      }
      break
    case 5: // AuthenticationMD5Password
      if (message.length === 12) {
        message.name = 'authenticationMD5Password'
        const salt = reader.bytes(4)
        return new AuthenticationMD5Password(LATEINIT_LENGTH, salt)
      }
      break
    case 10: // AuthenticationSASL
      {
        message.name = 'authenticationSASL'
        message.mechanisms = []
        let mechanism: string
        do {
          mechanism = reader.cstring()
          if (mechanism) {
            message.mechanisms.push(mechanism)
          }
        } while (mechanism)
      }
      break
    case 11: // AuthenticationSASLContinue
      message.name = 'authenticationSASLContinue'
      message.data = reader.string(length - 8)
      break
    case 12: // AuthenticationSASLFinal
      message.name = 'authenticationSASLFinal'
      message.data = reader.string(length - 8)
      break
    default:
      throw new Error('Unknown authenticationOk message type ' + code)
  }
  return message
}

const parseErrorMessage = (reader: BufferReader, name: MessageName) => {
  const fields: Record<string, string> = {}
  let fieldType = reader.string(1)
  while (fieldType !== '\0') {
    fields[fieldType] = reader.cstring()
    fieldType = reader.string(1)
  }

  const messageValue = fields.M

  const message =
    name === 'notice'
      ? new NoticeMessage(LATEINIT_LENGTH, messageValue)
      : new DatabaseError(messageValue, LATEINIT_LENGTH, name)

  message.severity = fields.S
  message.code = fields.C
  message.detail = fields.D
  message.hint = fields.H
  message.position = fields.P
  message.internalPosition = fields.p
  message.internalQuery = fields.q
  message.where = fields.W
  message.schema = fields.s
  message.table = fields.t
  message.column = fields.c
  message.dataType = fields.d
  message.constraint = fields.n
  message.file = fields.F
  message.line = fields.L
  message.routine = fields.R
  return message
}
