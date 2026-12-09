export declare class BufferReader {
    private segments;
    private segmentIndex;
    private offset;
    private buffer;
    private encoding;
    constructor(offset?: number);
    setBuffer(offset: number, buffer: Buffer): void;
    setSegments(segments: Buffer[], startSegment: number, startOffset: number): void;
    skip(bytes: number): void;
    int16(): number;
    byte(): number;
    int32(): number;
    uint32(): number;
    string(length: number): string;
    cstring(): string;
    bytes(length: number): Buffer;
    private advanceCursor;
    private advance;
    private readSpanningString;
}
