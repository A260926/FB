import { TransformOptions } from 'stream';
import { Mode, BackendMessage } from './messages';
export type Packet = {
    code: number;
    packet: Buffer;
};
type StreamOptions = TransformOptions & {
    mode: Mode;
};
export type MessageCallback = (msg: BackendMessage) => void;
export declare class Parser {
    private queue;
    private queueOffset;
    private pendingLength;
    private reader;
    private mode;
    constructor(opts?: StreamOptions);
    parse(buffer: Buffer, callback: MessageCallback): void;
    private readQueueByte;
    private readQueueUInt32BE;
    private consume;
    private compactRetainedTail;
    private handlePacket;
}
export {};
