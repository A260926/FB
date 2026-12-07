"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.mfro = exports.tfra = exports.mfra = exports.trun = exports.tfdt = exports.tfhd = exports.traf = exports.mfhd = exports.moof = exports.trex = exports.mvex = exports.ctts = exports.stco = exports.stsz = exports.stsc = exports.stss = exports.stts = exports.dOps = exports.esds = exports.soundSampleDescription = exports.av1C = exports.vpcC = exports.hvcC = exports.avcC = exports.colr = exports.videoSampleDescription = exports.stsd = exports.stbl = exports.url = exports.dref = exports.dinf = exports.smhd = exports.vmhd = exports.minf = exports.hdlr = exports.mdhd = exports.mdia = exports.tkhd = exports.elst = exports.edts = exports.trak = exports.mvhd = exports.moov = exports.free = exports.mdat = exports.ftyp = exports.fullBox = exports.box = void 0;
const muxer_1 = require("./muxer");
const misc_1 = require("./misc");
const box = (type, contents, children) => ({
    type,
    contents: contents && new Uint8Array(contents.flat(10)),
    children
});
exports.box = box;
/** A FullBox always starts with a version byte, followed by three flag bytes. */
const fullBox = (type, version, flags, contents, children) => (0, exports.box)(type, [(0, misc_1.u8)(version), (0, misc_1.u24)(flags), contents ?? []], children);
exports.fullBox = fullBox;
/**
 * File Type Compatibility Box: Allows the reader to determine whether this is a type of file that the
 * reader understands.
 */
const ftyp = (details) => {
    // You can find the full logic for this at
    // https://github.com/FFmpeg/FFmpeg/blob/de2fb43e785773738c660cdafb9309b1ef1bc80d/libavformat/movenc.c#L5518
    // Obviously, this lib only needs a small subset of that logic.
    let minorVersion = 0x200;
    if (details.fragmented)
        return (0, exports.box)('ftyp', [
            (0, misc_1.ascii)('iso5'), // Major brand
            (0, misc_1.u32)(minorVersion), // Minor version
            // Compatible brands
            (0, misc_1.ascii)('iso5'),
            (0, misc_1.ascii)('iso6'),
            (0, misc_1.ascii)('mp41')
        ]);
    return (0, exports.box)('ftyp', [
        (0, misc_1.ascii)('isom'), // Major brand
        (0, misc_1.u32)(minorVersion), // Minor version
        // Compatible brands
        (0, misc_1.ascii)('isom'),
        details.holdsAvc ? (0, misc_1.ascii)('avc1') : [],
        (0, misc_1.ascii)('mp41')
    ]);
};
exports.ftyp = ftyp;
/** Movie Sample Data Box. Contains the actual frames/samples of the media. */
const mdat = (reserveLargeSize) => ({ type: 'mdat', largeSize: reserveLargeSize });
exports.mdat = mdat;
/** Free Space Box: A box that designates unused space in the movie data file. */
const free = (size) => ({ type: 'free', size });
exports.free = free;
/**
 * Movie Box: Used to specify the information that defines a movie - that is, the information that allows
 * an application to interpret the sample data that is stored elsewhere.
 */
const moov = (tracks, creationTime, fragmented = false) => (0, exports.box)('moov', null, [
    (0, exports.mvhd)(creationTime, tracks),
    ...tracks.map(x => (0, exports.trak)(x, creationTime)),
    fragmented ? (0, exports.mvex)(tracks) : null
]);
exports.moov = moov;
/** Movie Header Box: Used to specify the characteristics of the entire movie, such as timescale and duration. */
const mvhd = (creationTime, tracks) => {
    let duration;
    if (tracks.some(track => track.editList)) {
        // With edit lists, the movie duration is the longest track's movie duration.
        duration = Math.max(0, ...tracks.filter(x => x.samples.length > 0).map(editListDuration));
    }
    else {
        duration = (0, misc_1.intoTimescale)(Math.max(0, ...tracks.
            filter(x => x.samples.length > 0).
            map(x => {
            const lastSample = (0, misc_1.lastPresentedSample)(x.samples);
            return lastSample.presentationTimestamp + lastSample.duration;
        })), muxer_1.GLOBAL_TIMESCALE);
    }
    let nextTrackId = Math.max(...tracks.map(x => x.id)) + 1;
    // Conditionally use u64 if u32 isn't enough
    if (!Number.isSafeInteger(duration) || duration < 0) {
        throw new TypeError(`The movie duration ${duration} (movie ticks) is outside the safe integer range.`);
    }
    let needsU64 = !(0, misc_1.isU32)(creationTime) || !(0, misc_1.isU32)(duration);
    let u32OrU64 = needsU64 ? misc_1.u64 : misc_1.u32;
    return (0, exports.fullBox)('mvhd', +needsU64, 0, [
        u32OrU64(creationTime), // Creation time
        u32OrU64(creationTime), // Modification time
        (0, misc_1.u32)(muxer_1.GLOBAL_TIMESCALE), // Timescale
        u32OrU64(duration), // Duration
        (0, misc_1.fixed_16_16)(1), // Preferred rate
        (0, misc_1.fixed_8_8)(1), // Preferred volume
        Array(10).fill(0), // Reserved
        (0, misc_1.matrixToBytes)(misc_1.IDENTITY_MATRIX), // Matrix
        Array(24).fill(0), // Pre-defined
        (0, misc_1.u32)(nextTrackId) // Next track ID
    ]);
};
exports.mvhd = mvhd;
/**
 * Track Box: Defines a single track of a movie. A movie may consist of one or more tracks. Each track is
 * independent of the other tracks in the movie and carries its own temporal and spatial information. Each Track Box
 * contains its associated Media Box.
 */
const trak = (track, creationTime) => (0, exports.box)('trak', null, [
    (0, exports.tkhd)(track, creationTime),
    (0, exports.mdia)(track, creationTime),
    track.editList ? (0, exports.edts)(track) : null
]);
exports.trak = trak;
/** Movie duration of an edited track (sum of its edit segment durations, in the 1000 Hz movie timescale). */
const editListDuration = (track) => {
    if (!track.editList) {
        const lastSample = (0, misc_1.lastPresentedSample)(track.samples);
        return (0, misc_1.intoTimescale)(lastSample ? lastSample.presentationTimestamp + lastSample.duration : 0, muxer_1.GLOBAL_TIMESCALE);
    }
    if (track.editList.length === 0) {
        throw new TypeError(`The edit list for the ${track.info.type} track must not be empty; each configured track needs at least one `
            + `edit segment.`);
    }
    let totalUs = 0;
    for (let edit of track.editList)
        totalUs += edit.durationUs;
    const units = totalUs / 1000; // Movie timescale is 1000 Hz and durations are multiples of 1000us.
    if (!Number.isSafeInteger(units)) {
        throw new TypeError(`The ${track.info.type} edit list duration is outside the safe integer range.`);
    }
    return units;
};
/**
 * Edit Box: Signals the presence of an edit list, which re-maps the media timeline into movie time without touching
 * the samples in mdat.
 */
const edts = (track) => (0, exports.box)('edts', null, [
    (0, exports.elst)(track)
]);
exports.edts = edts;
/** Edit List Box: Ordered segments mapping movie time onto the media. Rate is fixed at 1 for every segment. */
const elst = (track) => {
    const edits = track.editList;
    if (!edits || edits.length === 0) {
        throw new TypeError(`The edit list for the ${track.info.type} track must not be empty; each configured track needs at least `
            + `one edit segment.`);
    }
    const d0 = track.firstDecodeTimestampUs;
    if (d0 === undefined) {
        throw new TypeError(`No samples were added to the ${track.info.type} track, so its edit list cannot be mapped onto media time.`);
    }
    // media_time is encoded on the track's media timescale after zeroing out the track's own first DTS. The first
    // pass determines the version, the second builds the contents with the same values.
    const entries = edits.map(edit => {
        if (edit.mediaTimeUs === null) {
            return { duration: edit.durationUs / 1000, mediaTime: -1 };
        }
        const mediaTimeUnits = edit.mediaTimeUnits - d0 * track.timescale / 1e6;
        if (!Number.isSafeInteger(mediaTimeUnits) || mediaTimeUnits < 0) {
            throw new TypeError(`The ${track.info.type} edit media time maps to ${mediaTimeUnits} media ticks after zeroing the `
                + `timeline, which must be a non-negative safe integer.`);
        }
        const duration = edit.durationUs / 1000;
        if (!Number.isSafeInteger(duration)) {
            throw new TypeError(`The ${track.info.type} edit duration is outside the safe integer range.`);
        }
        return { duration, mediaTime: mediaTimeUnits };
    });
    // Version 1 is needed when either field does not fit in the 32-bit signed version 0 representation.
    const needsVersion1 = entries.some(entry => !(0, misc_1.isU32)(entry.duration)
        || entry.mediaTime < -(2 ** 31)
        || entry.mediaTime >= 2 ** 31);
    return (0, exports.fullBox)('elst', +needsVersion1, 0, [
        (0, misc_1.u32)(entries.length), // Entry count
        entries.map(entry => [
            needsVersion1 ? (0, misc_1.u64)(entry.duration) : (0, misc_1.u32)(entry.duration), // Segment duration (movie timescale)
            needsVersion1 ? (0, misc_1.i64)(entry.mediaTime) : (entry.mediaTime === -1 ? (0, misc_1.i32)(-1) : (0, misc_1.u32)(entry.mediaTime)), // Media time
            (0, misc_1.i16)(1), // Media rate integer
            (0, misc_1.i16)(0) // Media rate fraction
        ])
    ]);
};
exports.elst = elst;
/** Track Header Box: Specifies the characteristics of a single track within a movie. */
const tkhd = (track, creationTime) => {
    let durationInGlobalTimescale;
    if (track.editList) {
        durationInGlobalTimescale = editListDuration(track);
    }
    else {
        let lastSample = (0, misc_1.lastPresentedSample)(track.samples);
        durationInGlobalTimescale = (0, misc_1.intoTimescale)(lastSample ? lastSample.presentationTimestamp + lastSample.duration : 0, muxer_1.GLOBAL_TIMESCALE);
    }
    let needsU64 = !(0, misc_1.isU32)(creationTime) || !(0, misc_1.isU32)(durationInGlobalTimescale);
    if (!Number.isSafeInteger(durationInGlobalTimescale) || durationInGlobalTimescale < 0) {
        throw new TypeError(`The ${track.info.type} track duration ${durationInGlobalTimescale} (movie ticks) is outside the safe `
            + `integer range.`);
    }
    let u32OrU64 = needsU64 ? misc_1.u64 : misc_1.u32;
    let matrix;
    if (track.info.type === 'video') {
        matrix = typeof track.info.rotation === 'number' ? (0, misc_1.rotationMatrix)(track.info.rotation) : track.info.rotation;
    }
    else {
        matrix = misc_1.IDENTITY_MATRIX;
    }
    return (0, exports.fullBox)('tkhd', +needsU64, 3, [
        u32OrU64(creationTime), // Creation time
        u32OrU64(creationTime), // Modification time
        (0, misc_1.u32)(track.id), // Track ID
        (0, misc_1.u32)(0), // Reserved
        u32OrU64(durationInGlobalTimescale), // Duration
        Array(8).fill(0), // Reserved
        (0, misc_1.u16)(0), // Layer
        (0, misc_1.u16)(0), // Alternate group
        (0, misc_1.fixed_8_8)(track.info.type === 'audio' ? 1 : 0), // Volume
        (0, misc_1.u16)(0), // Reserved
        (0, misc_1.matrixToBytes)(matrix), // Matrix
        (0, misc_1.fixed_16_16)(track.info.type === 'video' ? track.info.width : 0), // Track width
        (0, misc_1.fixed_16_16)(track.info.type === 'video' ? track.info.height : 0) // Track height
    ]);
};
exports.tkhd = tkhd;
/** Media Box: Describes and define a track's media type and sample data. */
const mdia = (track, creationTime) => (0, exports.box)('mdia', null, [
    (0, exports.mdhd)(track, creationTime),
    (0, exports.hdlr)(track.info.type === 'video' ? 'vide' : 'soun'),
    (0, exports.minf)(track)
]);
exports.mdia = mdia;
/** Media Header Box: Specifies the characteristics of a media, including timescale and duration. */
const mdhd = (track, creationTime) => {
    let localDuration;
    if (track.editList) {
        // Zero-aligned decode end and every display end, whichever is larger (in the track's media timescale).
        const decodeEnd = (0, misc_1.last)(track.samples).decodeTimestamp * track.timescale
            + (0, misc_1.last)(track.samples).timescaleUnitsToNextSample;
        const tableDuration = track.timeToSampleTable.reduce((acc, entry) => acc + entry.sampleCount * entry.sampleDelta, 0);
        localDuration = Math.max(decodeEnd, track.maxPresentationTick ?? 0, tableDuration);
    }
    else {
        let lastSample = (0, misc_1.lastPresentedSample)(track.samples);
        localDuration = (0, misc_1.intoTimescale)(lastSample ? lastSample.presentationTimestamp + lastSample.duration : 0, track.timescale);
    }
    let needsU64 = !(0, misc_1.isU32)(creationTime) || !(0, misc_1.isU32)(localDuration);
    if (!Number.isSafeInteger(localDuration) || localDuration < 0) {
        throw new TypeError(`The ${track.info.type} media duration ${localDuration} (media ticks) is outside the safe integer range.`);
    }
    let u32OrU64 = needsU64 ? misc_1.u64 : misc_1.u32;
    return (0, exports.fullBox)('mdhd', +needsU64, 0, [
        u32OrU64(creationTime), // Creation time
        u32OrU64(creationTime), // Modification time
        (0, misc_1.u32)(track.timescale), // Timescale
        u32OrU64(localDuration), // Duration
        (0, misc_1.u16)(0b01010101_11000100), // Language ("und", undetermined)
        (0, misc_1.u16)(0) // Quality
    ]);
};
exports.mdhd = mdhd;
/** Handler Reference Box: Specifies the media handler component that is to be used to interpret the media's data. */
const hdlr = (componentSubtype) => (0, exports.fullBox)('hdlr', 0, 0, [
    (0, misc_1.ascii)('mhlr'), // Component type
    (0, misc_1.ascii)(componentSubtype), // Component subtype
    (0, misc_1.u32)(0), // Component manufacturer
    (0, misc_1.u32)(0), // Component flags
    (0, misc_1.u32)(0), // Component flags mask
    (0, misc_1.ascii)('mp4-muxer-hdlr', true) // Component name
]);
exports.hdlr = hdlr;
/**
 * Media Information Box: Stores handler-specific information for a track's media data. The media handler uses this
 * information to map from media time to media data and to process the media data.
 */
const minf = (track) => (0, exports.box)('minf', null, [
    track.info.type === 'video' ? (0, exports.vmhd)() : (0, exports.smhd)(),
    (0, exports.dinf)(),
    (0, exports.stbl)(track)
]);
exports.minf = minf;
/** Video Media Information Header Box: Defines specific color and graphics mode information. */
const vmhd = () => (0, exports.fullBox)('vmhd', 0, 1, [
    (0, misc_1.u16)(0), // Graphics mode
    (0, misc_1.u16)(0), // Opcolor R
    (0, misc_1.u16)(0), // Opcolor G
    (0, misc_1.u16)(0) // Opcolor B
]);
exports.vmhd = vmhd;
/** Sound Media Information Header Box: Stores the sound media's control information, such as balance. */
const smhd = () => (0, exports.fullBox)('smhd', 0, 0, [
    (0, misc_1.u16)(0), // Balance
    (0, misc_1.u16)(0) // Reserved
]);
exports.smhd = smhd;
/**
 * Data Information Box: Contains information specifying the data handler component that provides access to the
 * media data. The data handler component uses the Data Information Box to interpret the media's data.
 */
const dinf = () => (0, exports.box)('dinf', null, [
    (0, exports.dref)()
]);
exports.dinf = dinf;
/**
 * Data Reference Box: Contains tabular data that instructs the data handler component how to access the media's data.
 */
const dref = () => (0, exports.fullBox)('dref', 0, 0, [
    (0, misc_1.u32)(1) // Entry count
], [
    (0, exports.url)()
]);
exports.dref = dref;
const url = () => (0, exports.fullBox)('url ', 0, 1); // Self-reference flag enabled
exports.url = url;
/**
 * Sample Table Box: Contains information for converting from media time to sample number to sample location. This box
 * also indicates how to interpret the sample (for example, whether to decompress the video data and, if so, how).
 */
const stbl = (track) => {
    const needsCtts = track.compositionTimeOffsetTable.length > 1 ||
        track.compositionTimeOffsetTable.some((x) => x.sampleCompositionTimeOffset !== 0);
    return (0, exports.box)('stbl', null, [
        (0, exports.stsd)(track),
        (0, exports.stts)(track),
        (0, exports.stss)(track),
        (0, exports.stsc)(track),
        (0, exports.stsz)(track),
        (0, exports.stco)(track),
        needsCtts ? (0, exports.ctts)(track) : null
    ]);
};
exports.stbl = stbl;
/**
 * Sample Description Box: Stores information that allows you to decode samples in the media. The data stored in the
 * sample description varies, depending on the media type.
 */
const stsd = (track) => (0, exports.fullBox)('stsd', 0, 0, [
    (0, misc_1.u32)(1) // Entry count
], [
    track.info.type === 'video'
        ? (0, exports.videoSampleDescription)(VIDEO_CODEC_TO_BOX_NAME[track.info.codec], track)
        : (0, exports.soundSampleDescription)(AUDIO_CODEC_TO_BOX_NAME[track.info.codec], track)
]);
exports.stsd = stsd;
/** Video Sample Description Box: Contains information that defines how to interpret video media data. */
const videoSampleDescription = (compressionType, track) => (0, exports.box)(compressionType, [
    Array(6).fill(0), // Reserved
    (0, misc_1.u16)(1), // Data reference index
    (0, misc_1.u16)(0), // Pre-defined
    (0, misc_1.u16)(0), // Reserved
    Array(12).fill(0), // Pre-defined
    (0, misc_1.u16)(track.info.width), // Width
    (0, misc_1.u16)(track.info.height), // Height
    (0, misc_1.u32)(0x00480000), // Horizontal resolution
    (0, misc_1.u32)(0x00480000), // Vertical resolution
    (0, misc_1.u32)(0), // Reserved
    (0, misc_1.u16)(1), // Frame count
    Array(32).fill(0), // Compressor name
    (0, misc_1.u16)(0x0018), // Depth
    (0, misc_1.i16)(0xffff) // Pre-defined
], [
    VIDEO_CODEC_TO_CONFIGURATION_BOX[track.info.codec](track),
    track.info.decoderConfig.colorSpace ? (0, exports.colr)(track) : null
]);
exports.videoSampleDescription = videoSampleDescription;
// These maps are taken from https://www.matroska.org/technical/elements.html,
// which references the tables in ITU-T H.273 - they should apply here.
const COLOR_PRIMARIES_MAP = {
    'bt709': 1, // ITU-R BT.709
    'bt470bg': 5, // ITU-R BT.470BG
    'smpte170m': 6 // ITU-R BT.601 525 - SMPTE 170M
};
const TRANSFER_CHARACTERISTICS_MAP = {
    'bt709': 1, // ITU-R BT.709
    'smpte170m': 6, // SMPTE 170M
    'iec61966-2-1': 13 // IEC 61966-2-1
};
const MATRIX_COEFFICIENTS_MAP = {
    'rgb': 0, // Identity
    'bt709': 1, // ITU-R BT.709
    'bt470bg': 5, // ITU-R BT.470BG
    'smpte170m': 6 // SMPTE 170M
};
/** Colour Information Box: Specifies the colour space of the video. */
const colr = (track) => (0, exports.box)('colr', [
    (0, misc_1.ascii)('nclx'), // Colour type
    (0, misc_1.u16)(COLOR_PRIMARIES_MAP[track.info.decoderConfig.colorSpace.primaries]), // Colour primaries
    (0, misc_1.u16)(TRANSFER_CHARACTERISTICS_MAP[track.info.decoderConfig.colorSpace.transfer]), // Transfer characteristics
    (0, misc_1.u16)(MATRIX_COEFFICIENTS_MAP[track.info.decoderConfig.colorSpace.matrix]), // Matrix coefficients
    (0, misc_1.u8)((track.info.decoderConfig.colorSpace.fullRange ? 1 : 0) << 7) // Full range flag
]);
exports.colr = colr;
/** AVC Configuration Box: Provides additional information to the decoder. */
const avcC = (track) => track.info.decoderConfig && (0, exports.box)('avcC', [
    // For AVC, description is an AVCDecoderConfigurationRecord, so nothing else to do here
    ...new Uint8Array(track.info.decoderConfig.description)
]);
exports.avcC = avcC;
/** HEVC Configuration Box: Provides additional information to the decoder. */
const hvcC = (track) => track.info.decoderConfig && (0, exports.box)('hvcC', [
    // For HEVC, description is a HEVCDecoderConfigurationRecord, so nothing else to do here
    ...new Uint8Array(track.info.decoderConfig.description)
]);
exports.hvcC = hvcC;
/** VP9 Configuration Box: Provides additional information to the decoder. */
const vpcC = (track) => {
    // Reference: https://www.webmproject.org/vp9/mp4/
    if (!track.info.decoderConfig) {
        return null;
    }
    let decoderConfig = track.info.decoderConfig;
    if (!decoderConfig.colorSpace) {
        throw new Error(`'colorSpace' is required in the decoder config for VP9.`);
    }
    let parts = decoderConfig.codec.split('.');
    let profile = Number(parts[1]);
    let level = Number(parts[2]);
    let bitDepth = Number(parts[3]);
    let chromaSubsampling = 0;
    let thirdByte = (bitDepth << 4) + (chromaSubsampling << 1) + Number(decoderConfig.colorSpace.fullRange);
    // Set all to undetermined. We could determine them using the codec color space info, but there's no need.
    let colourPrimaries = 2;
    let transferCharacteristics = 2;
    let matrixCoefficients = 2;
    return (0, exports.fullBox)('vpcC', 1, 0, [
        (0, misc_1.u8)(profile), // Profile
        (0, misc_1.u8)(level), // Level
        (0, misc_1.u8)(thirdByte), // Bit depth, chroma subsampling, full range
        (0, misc_1.u8)(colourPrimaries), // Colour primaries
        (0, misc_1.u8)(transferCharacteristics), // Transfer characteristics
        (0, misc_1.u8)(matrixCoefficients), // Matrix coefficients
        (0, misc_1.u16)(0) // Codec initialization data size
    ]);
};
exports.vpcC = vpcC;
/** AV1 Configuration Box: Provides additional information to the decoder. */
const av1C = () => {
    // Reference: https://aomediacodec.github.io/av1-isobmff/
    let marker = 1;
    let version = 1;
    let firstByte = (marker << 7) + version;
    // The box contents are not correct like this, but its length is. Getting the values for the last three bytes
    // requires peeking into the bitstream of the coded chunks. Might come back later.
    return (0, exports.box)('av1C', [
        firstByte,
        0,
        0,
        0
    ]);
};
exports.av1C = av1C;
/** Sound Sample Description Box: Contains information that defines how to interpret sound media data. */
const soundSampleDescription = (compressionType, track) => (0, exports.box)(compressionType, [
    Array(6).fill(0), // Reserved
    (0, misc_1.u16)(1), // Data reference index
    (0, misc_1.u16)(0), // Version
    (0, misc_1.u16)(0), // Revision level
    (0, misc_1.u32)(0), // Vendor
    (0, misc_1.u16)(track.info.numberOfChannels), // Number of channels
    (0, misc_1.u16)(16), // Sample size (bits)
    (0, misc_1.u16)(0), // Compression ID
    (0, misc_1.u16)(0), // Packet size
    (0, misc_1.fixed_16_16)(track.info.sampleRate) // Sample rate
], [
    AUDIO_CODEC_TO_CONFIGURATION_BOX[track.info.codec](track)
]);
exports.soundSampleDescription = soundSampleDescription;
/** MPEG-4 Elementary Stream Descriptor Box. */
const esds = (track) => {
    let description = new Uint8Array(track.info.decoderConfig.description);
    return (0, exports.fullBox)('esds', 0, 0, [
        // https://stackoverflow.com/a/54803118
        (0, misc_1.u32)(0x03808080), // TAG(3) = Object Descriptor ([2])
        (0, misc_1.u8)(0x20 + description.byteLength), // length of this OD (which includes the next 2 tags)
        (0, misc_1.u16)(1), // ES_ID = 1
        (0, misc_1.u8)(0x00), // flags etc = 0
        (0, misc_1.u32)(0x04808080), // TAG(4) = ES Descriptor ([2]) embedded in above OD
        (0, misc_1.u8)(0x12 + description.byteLength), // length of this ESD
        (0, misc_1.u8)(0x40), // MPEG-4 Audio
        (0, misc_1.u8)(0x15), // stream type(6bits)=5 audio, flags(2bits)=1
        (0, misc_1.u24)(0), // 24bit buffer size
        (0, misc_1.u32)(0x0001FC17), // max bitrate
        (0, misc_1.u32)(0x0001FC17), // avg bitrate
        (0, misc_1.u32)(0x05808080), // TAG(5) = ASC ([2],[3]) embedded in above OD
        (0, misc_1.u8)(description.byteLength), // length
        ...description,
        (0, misc_1.u32)(0x06808080), // TAG(6)
        (0, misc_1.u8)(0x01), // length
        (0, misc_1.u8)(0x02) // data
    ]);
};
exports.esds = esds;
/** Opus Specific Box. */
const dOps = (track) => {
    // Default PreSkip, should be at least 80 milliseconds worth of playback, measured in 48000 Hz samples
    let preskip = 3840;
    let gain = 0;
    // Read preskip and from codec private data from the encoder
    // https://www.rfc-editor.org/rfc/rfc7845#section-5
    const description = track.info.decoderConfig?.description;
    if (description) {
        if (description.byteLength < 18) {
            throw new TypeError('Invalid decoder description provided for Opus; must be at least 18 bytes long.');
        }
        const view = ArrayBuffer.isView(description)
            ? new DataView(description.buffer, description.byteOffset, description.byteLength)
            : new DataView(description);
        preskip = view.getUint16(10, true);
        gain = view.getInt16(14, true);
    }
    return (0, exports.box)('dOps', [
        (0, misc_1.u8)(0), // Version
        (0, misc_1.u8)(track.info.numberOfChannels), // OutputChannelCount
        (0, misc_1.u16)(preskip),
        (0, misc_1.u32)(track.info.sampleRate), // InputSampleRate
        (0, misc_1.fixed_8_8)(gain), // OutputGain
        (0, misc_1.u8)(0) // ChannelMappingFamily
    ]);
};
exports.dOps = dOps;
/**
 * Time-To-Sample Box: Stores duration information for a media's samples, providing a mapping from a time in a media
 * to the corresponding data sample. The table is compact, meaning that consecutive samples with the same time delta
 * will be grouped.
 */
const stts = (track) => {
    for (let entry of track.timeToSampleTable) {
        if (!(0, misc_1.isU32)(entry.sampleCount) || !(0, misc_1.isU32)(entry.sampleDelta)) {
            throw new TypeError(`A time-to-sample entry (${entry.sampleCount}x${entry.sampleDelta}) does not fit in its 32-bit MP4 field.`);
        }
    }
    return (0, exports.fullBox)('stts', 0, 0, [
        (0, misc_1.u32)(track.timeToSampleTable.length), // Number of entries
        track.timeToSampleTable.map(x => [
            (0, misc_1.u32)(x.sampleCount), // Sample count
            (0, misc_1.u32)(x.sampleDelta) // Sample duration
        ])
    ]);
};
exports.stts = stts;
/** Sync Sample Box: Identifies the key frames in the media, marking the random access points within a stream. */
const stss = (track) => {
    if (track.samples.every(x => x.type === 'key'))
        return null; // No stss box -> every frame is a key frame
    let keySamples = [...track.samples.entries()].filter(([, sample]) => sample.type === 'key');
    return (0, exports.fullBox)('stss', 0, 0, [
        (0, misc_1.u32)(keySamples.length), // Number of entries
        keySamples.map(([index]) => (0, misc_1.u32)(index + 1)) // Sync sample table
    ]);
};
exports.stss = stss;
/**
 * Sample-To-Chunk Box: As samples are added to a media, they are collected into chunks that allow optimized data
 * access. A chunk contains one or more samples. Chunks in a media may have different sizes, and the samples within a
 * chunk may have different sizes. The Sample-To-Chunk Box stores chunk information for the samples in a media, stored
 * in a compactly-coded fashion.
 */
const stsc = (track) => {
    return (0, exports.fullBox)('stsc', 0, 0, [
        (0, misc_1.u32)(track.compactlyCodedChunkTable.length), // Number of entries
        track.compactlyCodedChunkTable.map(x => [
            (0, misc_1.u32)(x.firstChunk), // First chunk
            (0, misc_1.u32)(x.samplesPerChunk), // Samples per chunk
            (0, misc_1.u32)(1) // Sample description index
        ])
    ]);
};
exports.stsc = stsc;
/** Sample Size Box: Specifies the byte size of each sample in the media. */
const stsz = (track) => (0, exports.fullBox)('stsz', 0, 0, [
    (0, misc_1.u32)(0), // Sample size (0 means non-constant size)
    (0, misc_1.u32)(track.samples.length), // Number of entries
    track.samples.map(x => (0, misc_1.u32)(x.size)) // Sample size table
]);
exports.stsz = stsz;
/** Chunk Offset Box: Identifies the location of each chunk of data in the media's data stream, relative to the file. */
const stco = (track) => {
    if (track.finalizedChunks.length > 0 && (0, misc_1.last)(track.finalizedChunks).offset >= 2 ** 32) {
        // If the file is large, use the co64 box
        return (0, exports.fullBox)('co64', 0, 0, [
            (0, misc_1.u32)(track.finalizedChunks.length), // Number of entries
            track.finalizedChunks.map(x => (0, misc_1.u64)(x.offset)) // Chunk offset table
        ]);
    }
    return (0, exports.fullBox)('stco', 0, 0, [
        (0, misc_1.u32)(track.finalizedChunks.length), // Number of entries
        track.finalizedChunks.map(x => (0, misc_1.u32)(x.offset)) // Chunk offset table
    ]);
};
exports.stco = stco;
/** Composition Time to Sample Box: Stores composition time offset information (PTS-DTS) for a
 * media's samples. The table is compact, meaning that consecutive samples with the same time
 * composition time offset will be grouped. */
const ctts = (track) => {
    // Only the 'preserve' path can produce negative composition offsets, and only there do we switch to the signed
    // version 1. All non-negative tables stay on version 0, keeping existing output unchanged.
    const hasNegativeOffset = track.usesSignedCompositionOffsets
        && track.compositionTimeOffsetTable.some(entry => entry.sampleCompositionTimeOffset < 0);
    for (let entry of track.compositionTimeOffsetTable) {
        const value = entry.sampleCompositionTimeOffset;
        const fits = hasNegativeOffset ? (value >= -(2 ** 31) && value < 2 ** 31) : (0, misc_1.isU32)(value);
        if (!(0, misc_1.isU32)(entry.sampleCount) || !fits) {
            throw new TypeError(`A composition time offset entry (${entry.sampleCount}x${value}) does not fit in its MP4 field.`);
        }
    }
    return (0, exports.fullBox)('ctts', hasNegativeOffset ? 1 : 0, 0, [
        (0, misc_1.u32)(track.compositionTimeOffsetTable.length), // Number of entries
        track.compositionTimeOffsetTable.map(x => [
            (0, misc_1.u32)(x.sampleCount), // Sample count
            hasNegativeOffset ? (0, misc_1.i32)(x.sampleCompositionTimeOffset) : (0, misc_1.u32)(x.sampleCompositionTimeOffset) // Sample offset
        ])
    ]);
};
exports.ctts = ctts;
/**
 * Movie Extends Box: This box signals to readers that the file is fragmented. Contains a single Track Extends Box
 * for each track in the movie.
 */
const mvex = (tracks) => {
    return (0, exports.box)('mvex', null, tracks.map(exports.trex));
};
exports.mvex = mvex;
/** Track Extends Box: Contains the default values used by the movie fragments. */
const trex = (track) => {
    return (0, exports.fullBox)('trex', 0, 0, [
        (0, misc_1.u32)(track.id), // Track ID
        (0, misc_1.u32)(1), // Default sample description index
        (0, misc_1.u32)(0), // Default sample duration
        (0, misc_1.u32)(0), // Default sample size
        (0, misc_1.u32)(0) // Default sample flags
    ]);
};
exports.trex = trex;
/**
 * Movie Fragment Box: The movie fragments extend the presentation in time. They provide the information that would
 * previously have been	in the Movie Box.
 */
const moof = (sequenceNumber, tracks) => {
    return (0, exports.box)('moof', null, [
        (0, exports.mfhd)(sequenceNumber),
        ...tracks.map(exports.traf)
    ]);
};
exports.moof = moof;
/** Movie Fragment Header Box: Contains a sequence number as a safety check. */
const mfhd = (sequenceNumber) => {
    return (0, exports.fullBox)('mfhd', 0, 0, [
        (0, misc_1.u32)(sequenceNumber) // Sequence number
    ]);
};
exports.mfhd = mfhd;
const fragmentSampleFlags = (sample) => {
    let byte1 = 0;
    let byte2 = 0;
    let byte3 = 0;
    let byte4 = 0;
    let sampleIsDifferenceSample = sample.type === 'delta';
    byte2 |= +sampleIsDifferenceSample;
    if (sampleIsDifferenceSample) {
        byte1 |= 1; // There is redundant coding in this sample
    }
    else {
        byte1 |= 2; // There is no redundant coding in this sample
    }
    // Note that there are a lot of other flags to potentially set here, but most are irrelevant / non-necessary
    return byte1 << 24 | byte2 << 16 | byte3 << 8 | byte4;
};
/** Track Fragment Box */
const traf = (track) => {
    return (0, exports.box)('traf', null, [
        (0, exports.tfhd)(track),
        (0, exports.tfdt)(track),
        (0, exports.trun)(track)
    ]);
};
exports.traf = traf;
/** Track Fragment Header Box: Provides a reference to the extended track, and flags. */
const tfhd = (track) => {
    let tfFlags = 0;
    tfFlags |= 0x00008; // Default sample duration present
    tfFlags |= 0x00010; // Default sample size present
    tfFlags |= 0x00020; // Default sample flags present
    tfFlags |= 0x20000; // Default base is moof
    // Prefer the second sample over the first one, as the first one is a sync sample and therefore the "odd one out"
    let referenceSample = track.currentChunk.samples[1] ?? track.currentChunk.samples[0];
    let referenceSampleInfo = {
        duration: referenceSample.timescaleUnitsToNextSample,
        size: referenceSample.size,
        flags: fragmentSampleFlags(referenceSample)
    };
    return (0, exports.fullBox)('tfhd', 0, tfFlags, [
        (0, misc_1.u32)(track.id), // Track ID
        (0, misc_1.u32)(referenceSampleInfo.duration), // Default sample duration
        (0, misc_1.u32)(referenceSampleInfo.size), // Default sample size
        (0, misc_1.u32)(referenceSampleInfo.flags) // Default sample flags
    ]);
};
exports.tfhd = tfhd;
/**
 * Track Fragment Decode Time Box: Provides the absolute decode time of the first sample of the fragment. This is
 * useful for performing random access on the media file.
 */
const tfdt = (track) => {
    return (0, exports.fullBox)('tfdt', 1, 0, [
        (0, misc_1.u64)((0, misc_1.intoTimescale)(track.currentChunk.startTimestamp, track.timescale)) // Base Media Decode Time
    ]);
};
exports.tfdt = tfdt;
/** Track Run Box: Specifies a run of contiguous samples for a given track. */
const trun = (track) => {
    let allSampleDurations = track.currentChunk.samples.map(x => x.timescaleUnitsToNextSample);
    let allSampleSizes = track.currentChunk.samples.map(x => x.size);
    let allSampleFlags = track.currentChunk.samples.map(fragmentSampleFlags);
    let allSampleCompositionTimeOffsets = track.currentChunk.samples.
        map(x => (0, misc_1.intoTimescale)(x.presentationTimestamp - x.decodeTimestamp, track.timescale));
    let uniqueSampleDurations = new Set(allSampleDurations);
    let uniqueSampleSizes = new Set(allSampleSizes);
    let uniqueSampleFlags = new Set(allSampleFlags);
    let uniqueSampleCompositionTimeOffsets = new Set(allSampleCompositionTimeOffsets);
    let firstSampleFlagsPresent = uniqueSampleFlags.size === 2 && allSampleFlags[0] !== allSampleFlags[1];
    let sampleDurationPresent = uniqueSampleDurations.size > 1;
    let sampleSizePresent = uniqueSampleSizes.size > 1;
    let sampleFlagsPresent = !firstSampleFlagsPresent && uniqueSampleFlags.size > 1;
    let sampleCompositionTimeOffsetsPresent = uniqueSampleCompositionTimeOffsets.size > 1 || [...uniqueSampleCompositionTimeOffsets].some(x => x !== 0);
    let flags = 0;
    flags |= 0x0001; // Data offset present
    flags |= 0x0004 * +firstSampleFlagsPresent; // First sample flags present
    flags |= 0x0100 * +sampleDurationPresent; // Sample duration present
    flags |= 0x0200 * +sampleSizePresent; // Sample size present
    flags |= 0x0400 * +sampleFlagsPresent; // Sample flags present
    flags |= 0x0800 * +sampleCompositionTimeOffsetsPresent; // Sample composition time offsets present
    return (0, exports.fullBox)('trun', 1, flags, [
        (0, misc_1.u32)(track.currentChunk.samples.length), // Sample count
        (0, misc_1.u32)(track.currentChunk.offset - track.currentChunk.moofOffset || 0), // Data offset
        firstSampleFlagsPresent ? (0, misc_1.u32)(allSampleFlags[0]) : [],
        track.currentChunk.samples.map((_, i) => [
            sampleDurationPresent ? (0, misc_1.u32)(allSampleDurations[i]) : [], // Sample duration
            sampleSizePresent ? (0, misc_1.u32)(allSampleSizes[i]) : [], // Sample size
            sampleFlagsPresent ? (0, misc_1.u32)(allSampleFlags[i]) : [], // Sample flags
            // Sample composition time offsets
            sampleCompositionTimeOffsetsPresent ? (0, misc_1.i32)(allSampleCompositionTimeOffsets[i]) : []
        ])
    ]);
};
exports.trun = trun;
/**
 * Movie Fragment Random Access Box: For each track, provides pointers to sync samples within the file
 * for random access.
 */
const mfra = (tracks) => {
    return (0, exports.box)('mfra', null, [
        ...tracks.map(exports.tfra),
        (0, exports.mfro)()
    ]);
};
exports.mfra = mfra;
/** Track Fragment Random Access Box: Provides pointers to sync samples within the file for random access. */
const tfra = (track, trackIndex) => {
    let version = 1; // Using this version allows us to use 64-bit time and offset values
    return (0, exports.fullBox)('tfra', version, 0, [
        (0, misc_1.u32)(track.id), // Track ID
        (0, misc_1.u32)(0b111111), // This specifies that traf number, trun number and sample number are 32-bit ints
        (0, misc_1.u32)(track.finalizedChunks.length), // Number of entries
        track.finalizedChunks.map(chunk => [
            (0, misc_1.u64)((0, misc_1.intoTimescale)(chunk.startTimestamp, track.timescale)), // Time
            (0, misc_1.u64)(chunk.moofOffset), // moof offset
            (0, misc_1.u32)(trackIndex + 1), // traf number
            (0, misc_1.u32)(1), // trun number
            (0, misc_1.u32)(1) // Sample number
        ])
    ]);
};
exports.tfra = tfra;
/**
 * Movie Fragment Random Access Offset Box: Provides the size of the enclosing mfra box. This box can be used by readers
 * to quickly locate the mfra box by searching from the end of the file.
 */
const mfro = () => {
    return (0, exports.fullBox)('mfro', 0, 0, [
        // This value needs to be overwritten manually from the outside, where the actual size of the enclosing mfra box
        // is known
        (0, misc_1.u32)(0) // Size
    ]);
};
exports.mfro = mfro;
const VIDEO_CODEC_TO_BOX_NAME = {
    'avc': 'avc1',
    'hevc': 'hvc1',
    'vp9': 'vp09',
    'av1': 'av01'
};
const VIDEO_CODEC_TO_CONFIGURATION_BOX = {
    'avc': exports.avcC,
    'hevc': exports.hvcC,
    'vp9': exports.vpcC,
    'av1': exports.av1C
};
const AUDIO_CODEC_TO_BOX_NAME = {
    'aac': 'mp4a',
    'opus': 'Opus'
};
const AUDIO_CODEC_TO_CONFIGURATION_BOX = {
    'aac': exports.esds,
    'opus': exports.dOps
};
