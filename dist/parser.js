"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.Parser = void 0;
const messages_1 = require("./messages");
const buffer_reader_1 = require("./buffer-reader");
// every message is prefixed with a single byte
const CODE_LENGTH = 1;
// every message has an int32 length which includes itself but does
// NOT include the code in the length
const LEN_LENGTH = 4;
const HEADER_LENGTH = CODE_LENGTH + LEN_LENGTH;
// A placeholder for a `BackendMessage`’s length value that will be set after construction.
const LATEINIT_LENGTH = -1;
// Once the parser has drained a parse() call, the only bytes it still needs to
// keep are the prefix of the next incomplete message. The queue's retained
// Buffer capacity is `queueOffset + pendingLength` (the consumed prefix of the
// front segment plus the pending tail). When that exceeds this bound and the
// tail itself is not a huge in-flight message, copy just the tail into one
// exact-size parser-owned buffer and release the old segments, so the parser's
// own retained memory stays bounded after a very large message followed by
// ordinary small rows.
const MAX_RETAINED_BYTES = 256 * 1024;
const emptyBuffer = Buffer.allocUnsafe(0);
class Parser {
    constructor(opts) {
        // Network segments containing unconsumed bytes, in arrival order. Every
        // segment is a Buffer handed to parse() by the caller (a socket read chunk,
        // for example). The parser only reads from these buffers and never mutates
        // them, so Buffer slices handed out to callbacks (e.g. CopyData chunks)
        // stay valid and unchanged no matter how the queue is later advanced.
        this.queue = [];
        // Index of the first unconsumed byte inside `queue[0]`.
        this.queueOffset = 0;
        // Total number of unconsumed bytes across the queue.
        this.pendingLength = 0;
        this.reader = new buffer_reader_1.BufferReader();
        if ((opts === null || opts === void 0 ? void 0 : opts.mode) === 'binary') {
            throw new Error('Binary mode not supported yet');
        }
        this.mode = (opts === null || opts === void 0 ? void 0 : opts.mode) || 'text';
    }
    parse(buffer, callback) {
        if (buffer.length === 0) {
            return;
        }
        this.queue.push(buffer);
        this.pendingLength += buffer.length;
        // Emit every message whose full byte range is available. A message is
        // delivered in the same parse() call in which its final byte arrived.
        while (this.pendingLength >= HEADER_LENGTH) {
            // code is 1 byte long - it identifies the message type
            const code = this.readQueueByte(0);
            // length is 1 Uint32BE - it is the length of the message EXCLUDING the code
            const length = this.readQueueUInt32BE(CODE_LENGTH);
            const fullMessageLength = CODE_LENGTH + length;
            if (fullMessageLength > this.pendingLength) {
                // The message is incomplete; wait for the next segment.
                break;
            }
            const message = this.handlePacket(code, length);
            callback(message);
            this.consume(fullMessageLength);
        }
        this.compactRetainedTail();
    }
    // Read the byte at `logicalOffset` from the start of the unconsumed stream,
    // crossing segment boundaries as needed.
    readQueueByte(logicalOffset) {
        let segmentIndex = 0;
        let offset = this.queueOffset + logicalOffset;
        while (offset >= this.queue[segmentIndex].length) {
            offset -= this.queue[segmentIndex].length;
            segmentIndex += 1;
        }
        return this.queue[segmentIndex][offset];
    }
    readQueueUInt32BE(logicalOffset) {
        return (((this.readQueueByte(logicalOffset) << 24) |
            (this.readQueueByte(logicalOffset + 1) << 16) |
            (this.readQueueByte(logicalOffset + 2) << 8) |
            this.readQueueByte(logicalOffset + 3)) >>>
            0);
    }
    // Advance past `bytes` consumed message bytes, dropping fully consumed
    // segments from the front of the queue.
    consume(bytes) {
        let remaining = bytes;
        while (remaining > 0) {
            const segment = this.queue[0];
            const available = segment.length - this.queueOffset;
            if (remaining < available) {
                this.queueOffset += remaining;
                remaining = 0;
            }
            else {
                remaining -= available;
                this.queue.shift();
                this.queueOffset = 0;
            }
        }
        this.pendingLength -= bytes;
    }
    // Keep the parser's own retained memory bounded after large messages: if the
    // queued segments' capacity (consumed prefix plus pending tail) exceeds the
    // bound and the pending tail is itself bounded, coalesce the tail into one
    // exact-size parser-owned buffer and release the old segments.
    compactRetainedTail() {
        if (this.pendingLength === 0) {
            this.queue = [];
            this.queueOffset = 0;
            return;
        }
        const retainedCapacity = this.queueOffset + this.pendingLength;
        if (retainedCapacity <= MAX_RETAINED_BYTES || this.pendingLength > MAX_RETAINED_BYTES) {
            return;
        }
        const tail = Buffer.allocUnsafe(this.pendingLength);
        let written = 0;
        let segmentIndex = 0;
        let offset = this.queueOffset;
        while (written < this.pendingLength) {
            const segment = this.queue[segmentIndex];
            const available = segment.length - offset;
            const chunkLength = Math.min(available, this.pendingLength - written);
            segment.copy(tail, written, offset, offset + chunkLength);
            written += chunkLength;
            offset += chunkLength;
            if (offset === segment.length) {
                segmentIndex += 1;
                offset = 0;
            }
        }
        this.queue = [tail];
        this.queueOffset = 0;
    }
    handlePacket(code, length) {
        const { reader } = this;
        // Position the reader at the message body (after the code and length) over
        // the pending segment queue. The reader walks segment boundaries itself,
        // so messages split across arbitrary network reads parse identically to a
        // message handed over in one contiguous buffer.
        reader.setSegments(this.queue, 0, this.queueOffset);
        reader.skip(HEADER_LENGTH);
        let message;
        switch (code) {
            case 50 /* MessageCodes.BindComplete */:
                message = messages_1.bindComplete;
                break;
            case 49 /* MessageCodes.ParseComplete */:
                message = messages_1.parseComplete;
                break;
            case 51 /* MessageCodes.CloseComplete */:
                message = messages_1.closeComplete;
                break;
            case 110 /* MessageCodes.NoData */:
                message = messages_1.noData;
                break;
            case 115 /* MessageCodes.PortalSuspended */:
                message = messages_1.portalSuspended;
                break;
            case 99 /* MessageCodes.CopyDone */:
                message = messages_1.copyDone;
                break;
            case 87 /* MessageCodes.ReplicationStart */:
                message = messages_1.replicationStart;
                break;
            case 73 /* MessageCodes.EmptyQuery */:
                message = messages_1.emptyQuery;
                break;
            case 68 /* MessageCodes.DataRow */:
                message = parseDataRowMessage(reader);
                break;
            case 67 /* MessageCodes.CommandComplete */:
                message = parseCommandCompleteMessage(reader);
                break;
            case 90 /* MessageCodes.ReadyForQuery */:
                message = parseReadyForQueryMessage(reader);
                break;
            case 65 /* MessageCodes.NotificationResponse */:
                message = parseNotificationMessage(reader);
                break;
            case 82 /* MessageCodes.AuthenticationResponse */:
                message = parseAuthenticationResponse(reader, length);
                break;
            case 83 /* MessageCodes.ParameterStatus */:
                message = parseParameterStatusMessage(reader);
                break;
            case 75 /* MessageCodes.BackendKeyData */:
                message = parseBackendKeyData(reader);
                break;
            case 69 /* MessageCodes.ErrorMessage */:
                message = parseErrorMessage(reader, 'error');
                break;
            case 78 /* MessageCodes.NoticeMessage */:
                message = parseErrorMessage(reader, 'notice');
                break;
            case 84 /* MessageCodes.RowDescriptionMessage */:
                message = parseRowDescriptionMessage(reader);
                break;
            case 116 /* MessageCodes.ParameterDescriptionMessage */:
                message = parseParameterDescriptionMessage(reader);
                break;
            case 71 /* MessageCodes.CopyIn */:
                message = parseCopyInMessage(reader);
                break;
            case 72 /* MessageCodes.CopyOut */:
                message = parseCopyOutMessage(reader);
                break;
            case 100 /* MessageCodes.CopyData */:
                message = parseCopyData(reader, length);
                break;
            default:
                return new messages_1.DatabaseError('received invalid response: ' + code.toString(16), length, 'error');
        }
        reader.setBuffer(0, emptyBuffer);
        message.length = length;
        return message;
    }
}
exports.Parser = Parser;
const parseReadyForQueryMessage = (reader) => {
    const status = reader.string(1);
    return new messages_1.ReadyForQueryMessage(LATEINIT_LENGTH, status);
};
const parseCommandCompleteMessage = (reader) => {
    const text = reader.cstring();
    return new messages_1.CommandCompleteMessage(LATEINIT_LENGTH, text);
};
const parseCopyData = (reader, length) => {
    const chunk = reader.bytes(length - 4);
    return new messages_1.CopyDataMessage(LATEINIT_LENGTH, chunk);
};
const parseCopyInMessage = (reader) => parseCopyMessage(reader, 'copyInResponse');
const parseCopyOutMessage = (reader) => parseCopyMessage(reader, 'copyOutResponse');
const parseCopyMessage = (reader, messageName) => {
    const isBinary = reader.byte() !== 0;
    const columnCount = reader.int16();
    const message = new messages_1.CopyResponse(LATEINIT_LENGTH, messageName, isBinary, columnCount);
    for (let i = 0; i < columnCount; i++) {
        message.columnTypes[i] = reader.int16();
    }
    return message;
};
const parseNotificationMessage = (reader) => {
    const processId = reader.int32();
    const channel = reader.cstring();
    const payload = reader.cstring();
    return new messages_1.NotificationResponseMessage(LATEINIT_LENGTH, processId, channel, payload);
};
const parseRowDescriptionMessage = (reader) => {
    const fieldCount = reader.int16();
    const message = new messages_1.RowDescriptionMessage(LATEINIT_LENGTH, fieldCount);
    for (let i = 0; i < fieldCount; i++) {
        message.fields[i] = parseField(reader);
    }
    return message;
};
const parseField = (reader) => {
    const name = reader.cstring();
    const tableID = reader.uint32();
    const columnID = reader.int16();
    const dataTypeID = reader.uint32();
    const dataTypeSize = reader.int16();
    const dataTypeModifier = reader.int32();
    const mode = reader.int16() === 0 ? 'text' : 'binary';
    return new messages_1.Field(name, tableID, columnID, dataTypeID, dataTypeSize, dataTypeModifier, mode);
};
const parseParameterDescriptionMessage = (reader) => {
    const parameterCount = reader.int16();
    const message = new messages_1.ParameterDescriptionMessage(LATEINIT_LENGTH, parameterCount);
    for (let i = 0; i < parameterCount; i++) {
        // OIDs are unsigned, same as dataTypeID in parseField above
        message.dataTypeIDs[i] = reader.uint32();
    }
    return message;
};
const parseDataRowMessage = (reader) => {
    const fieldCount = reader.int16();
    const fields = new Array(fieldCount);
    for (let i = 0; i < fieldCount; i++) {
        const len = reader.int32();
        // a -1 for length means the value of the field is null
        fields[i] = len === -1 ? null : reader.string(len);
    }
    return new messages_1.DataRowMessage(LATEINIT_LENGTH, fields);
};
const parseParameterStatusMessage = (reader) => {
    const name = reader.cstring();
    const value = reader.cstring();
    return new messages_1.ParameterStatusMessage(LATEINIT_LENGTH, name, value);
};
const parseBackendKeyData = (reader) => {
    const processID = reader.int32();
    const secretKey = reader.int32();
    return new messages_1.BackendKeyDataMessage(LATEINIT_LENGTH, processID, secretKey);
};
const parseAuthenticationResponse = (reader, length) => {
    const code = reader.int32();
    // TODO(bmc): maybe better types here
    const message = {
        name: 'authenticationOk',
        length,
    };
    switch (code) {
        case 0: // AuthenticationOk
            break;
        case 3: // AuthenticationCleartextPassword
            if (message.length === 8) {
                message.name = 'authenticationCleartextPassword';
            }
            break;
        case 5: // AuthenticationMD5Password
            if (message.length === 12) {
                message.name = 'authenticationMD5Password';
                const salt = reader.bytes(4);
                return new messages_1.AuthenticationMD5Password(LATEINIT_LENGTH, salt);
            }
            break;
        case 10: // AuthenticationSASL
            {
                message.name = 'authenticationSASL';
                message.mechanisms = [];
                let mechanism;
                do {
                    mechanism = reader.cstring();
                    if (mechanism) {
                        message.mechanisms.push(mechanism);
                    }
                } while (mechanism);
            }
            break;
        case 11: // AuthenticationSASLContinue
            message.name = 'authenticationSASLContinue';
            message.data = reader.string(length - 8);
            break;
        case 12: // AuthenticationSASLFinal
            message.name = 'authenticationSASLFinal';
            message.data = reader.string(length - 8);
            break;
        default:
            throw new Error('Unknown authenticationOk message type ' + code);
    }
    return message;
};
const parseErrorMessage = (reader, name) => {
    const fields = {};
    let fieldType = reader.string(1);
    while (fieldType !== '\0') {
        fields[fieldType] = reader.cstring();
        fieldType = reader.string(1);
    }
    const messageValue = fields.M;
    const message = name === 'notice'
        ? new messages_1.NoticeMessage(LATEINIT_LENGTH, messageValue)
        : new messages_1.DatabaseError(messageValue, LATEINIT_LENGTH, name);
    message.severity = fields.S;
    message.code = fields.C;
    message.detail = fields.D;
    message.hint = fields.H;
    message.position = fields.P;
    message.internalPosition = fields.p;
    message.internalQuery = fields.q;
    message.where = fields.W;
    message.schema = fields.s;
    message.table = fields.t;
    message.column = fields.c;
    message.dataType = fields.d;
    message.constraint = fields.n;
    message.file = fields.F;
    message.line = fields.L;
    message.routine = fields.R;
    return message;
};
//# sourceMappingURL=parser.js.map