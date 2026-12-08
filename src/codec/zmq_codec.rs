use super::command::ZmqCommand;
use super::error::CodecError;
use super::greeting::ZmqGreeting;
use super::Message;
use crate::{SocketOptions, ZmqMessage};

use asynchronous_codec::{Decoder, Encoder};
use bytes::{Buf, Bytes, BytesMut};

use std::convert::TryFrom;

#[derive(Debug, Clone, Copy)]
struct Frame {
    command: bool,
    long: bool,
    more: bool,
}

#[derive(Debug)]
enum DecoderState {
    Greeting,
    FrameHeader,
    FrameLen(Frame),
    Frame(Frame),
}

/// Outcome of one [`ZmqCodec::decode_progress`] call.
#[derive(Debug)]
pub(crate) enum DecodeProgress {
    /// A complete greeting, command, or message was parsed.
    Item(Message),
    /// `needed` more bytes are required before another item can complete.
    NeedMore { needed: usize },
}

/// Incremental ZMTP decoder.
///
/// The codec only parses bytes that are already present in the caller's
/// buffer: it never reserves, grows, or allocates storage for an announced
/// frame. A frame length read off the wire therefore only sets parse state and
/// cannot trigger a multi-gigabyte allocation; there is deliberately no
/// message-size limit. Frames too large for one read chunk are accumulated by
/// the framed reader and handed back through [`ZmqCodec::complete_frame`].
#[derive(Debug)]
pub struct ZmqCodec {
    state: DecoderState,
    waiting_for: usize, // Number of bytes needed to decode frame
    // Needed to store incoming multipart message
    // This allows to encapsulate its processing inside codec and not expose
    // internal details to higher levels
    buffered_message: Option<ZmqMessage>,
    // A frame at least this large may share the scratch allocation when it is
    // already fully present; smaller frames are copied into a right-sized
    // allocation so a retained frame cannot pin a much larger scratch buffer.
    compact_limit: usize,
}

impl ZmqCodec {
    pub fn new() -> Self {
        Self::with_options(&SocketOptions::default())
    }

    pub(crate) fn with_options(options: &SocketOptions) -> Self {
        Self {
            state: DecoderState::Greeting,
            waiting_for: 64, // len of the greeting frame
            buffered_message: None,
            compact_limit: options.read_buffer_max_size,
        }
    }

    /// Returns the minimum additional bytes needed before decode can progress.
    /// The framed reader caps its own read chunk, so a hostile frame length
    /// cannot inflate a read request through this value.
    pub(crate) fn bytes_needed(&self, buffered_len: usize) -> usize {
        self.waiting_for.saturating_sub(buffered_len)
    }

    /// True while the codec is positioned at the start of a frame body, i.e.
    /// the next bytes consumed belong to the frame whose length was parsed.
    pub(crate) fn is_frame_body(&self) -> bool {
        matches!(self.state, DecoderState::Frame(_))
    }

    /// Length of the frame body currently being collected.
    pub(crate) fn frame_len(&self) -> usize {
        debug_assert!(self.is_frame_body());
        self.waiting_for
    }
}

impl Default for ZmqCodec {
    fn default() -> Self {
        Self::new()
    }
}

impl ZmqCodec {
    /// Parses as many complete protocol steps and in-buffer frames as `src`
    /// holds. On [`DecodeProgress::NeedMore`], `src` is left positioned at the
    /// start of the next parse step. A frame body that does not fully fit is
    /// left untouched in `src` for the reader to stream in bounded chunks.
    pub(crate) fn decode_progress(
        &mut self,
        src: &mut BytesMut,
    ) -> Result<DecodeProgress, CodecError> {
        // A single read can contain thousands of frames; keep stack use independent of that count.
        loop {
            if src.len() < self.waiting_for {
                // Never reserve for the bytes we are waiting on. The reader
                // decides the read size; an announced frame length therefore
                // cannot trigger an allocation here.
                return Ok(DecodeProgress::NeedMore {
                    needed: self.waiting_for - src.len(),
                });
            }
            match self.state {
                DecoderState::Greeting => {
                    if src[0] != 0xff {
                        return Err(CodecError::Decode("Bad first byte of greeting"));
                    }
                    self.state = DecoderState::FrameHeader;
                    self.waiting_for = 1;
                    return Ok(DecodeProgress::Item(Message::Greeting(
                        ZmqGreeting::try_from(src.split_to(64).freeze())?,
                    )));
                }
                DecoderState::FrameHeader => {
                    let flags = src.get_u8();

                    let frame = Frame {
                        command: (flags & 0b0000_0100) != 0,
                        long: (flags & 0b0000_0010) != 0,
                        more: (flags & 0b0000_0001) != 0,
                    };
                    self.state = DecoderState::FrameLen(frame);
                    self.waiting_for = if frame.long { 8 } else { 1 };
                }
                DecoderState::FrameLen(frame) => {
                    // Parse the announced length but never act on its size:
                    // no reserve, no capacity check, no allocation. Frames of
                    // any addressable length are accepted; a peer that
                    // disconnects midway leaves the buffered kilobytes, not a
                    // reservation for the announced length.
                    let frame_len = if frame.long {
                        usize::try_from(src.get_u64()).map_err(|_error| {
                            CodecError::Decode("Frame length exceeds addressable memory")
                        })?
                    } else {
                        usize::from(src.get_u8())
                    };
                    self.state = DecoderState::Frame(frame);
                    self.waiting_for = frame_len;
                }
                DecoderState::Frame(frame) => {
                    let len = self.waiting_for;
                    // Sharing the scratch allocation is only worthwhile when
                    // the frame occupies a good share of it. A small frame is
                    // copied out so retaining it cannot keep scratch storage,
                    // sized for a burst, alive for the connection's lifetime.
                    let data = if len >= self.compact_limit {
                        src.split_to(len).freeze()
                    } else {
                        let data = Bytes::copy_from_slice(&src[..len]);
                        src.advance(len);
                        data
                    };
                    self.state = DecoderState::FrameHeader;
                    self.waiting_for = 1;
                    if let Some(item) = self.finish_frame(frame, data)? {
                        return Ok(DecodeProgress::Item(item));
                    }
                    // A `more` part: state is back at FrameHeader, so loop.
                }
            }
        }
    }

    /// Completes a frame whose body the reader streamed into its own
    /// right-sized allocation. Returns `None` for a `more` part, in which case
    /// the codec is already positioned for the next frame.
    pub(crate) fn complete_frame(
        &mut self,
        data: Bytes,
    ) -> Result<Option<Message>, CodecError> {
        let frame = match self.state {
            DecoderState::Frame(frame) => frame,
            _ => panic!("complete_frame called outside of a frame body"),
        };
        debug_assert_eq!(data.len(), self.waiting_for);
        self.state = DecoderState::FrameHeader;
        self.waiting_for = 1;
        self.finish_frame(frame, data)
    }

    fn finish_frame(
        &mut self,
        frame: Frame,
        data: Bytes,
    ) -> Result<Option<Message>, CodecError> {
        if frame.command {
            return Ok(Some(Message::Command(ZmqCommand::try_from(data)?)));
        }

        // process incoming message frame
        match &mut self.buffered_message {
            Some(v) => v.push_back(data),
            None => self.buffered_message = Some(ZmqMessage::from(data)),
        }

        if frame.more {
            Ok(None)
        } else {
            // Quoth the Raven “Nevermore.”
            Ok(Some(Message::Message(
                self.buffered_message
                    .take()
                    .expect("Corrupted decoder state"),
            )))
        }
    }
}

impl Decoder for ZmqCodec {
    type Error = CodecError;
    type Item = Message;

    fn decode(&mut self, src: &mut BytesMut) -> Result<Option<Self::Item>, Self::Error> {
        // Adapter for asynchronous_codec::FramedRead (used by benchmarks).
        // The production framed reader drives `decode_progress` directly so it
        // can cap its own read sizes; this adapter never reserves storage and
        // simply asks for another poll when more bytes are needed.
        match self.decode_progress(src)? {
            DecodeProgress::Item(item) => Ok(Some(item)),
            DecodeProgress::NeedMore { .. } => Ok(None),
        }
    }
}

fn encode_frame(frame: &Bytes, dst: &mut BytesMut, more: bool) {
    let mut flags: u8 = 0;
    if more {
        flags |= 0b0000_0001;
    }
    let len = frame.len();
    if len > 255 {
        flags |= 0b0000_0010;
        dst.reserve(len + 9);
        let mut header = [0u8; 9];
        header[0] = flags;
        header[1..].copy_from_slice(&(len as u64).to_be_bytes());
        dst.extend_from_slice(&header);
    } else {
        dst.reserve(len + 2);
        dst.extend_from_slice(&[flags, len as u8]);
    }
    dst.extend_from_slice(frame.as_ref());
}

impl Encoder for ZmqCodec {
    type Error = CodecError;
    type Item<'a> = Message;

    fn encode(&mut self, message: Self::Item<'_>, dst: &mut BytesMut) -> Result<(), Self::Error> {
        match message {
            Message::Greeting(payload) => dst.unsplit(payload.into()),
            Message::Command(command) => dst.unsplit(command.into()),
            Message::Message(message) => {
                let last_element = message.len() - 1;
                for (idx, part) in message.iter().enumerate() {
                    encode_frame(part, dst, idx != last_element);
                }
            }
        }
        Ok(())
    }
}

#[cfg(test)]
pub(crate) mod tests {
    mod multipart;
    mod read_buffer;

    use super::*;

    #[test]
    pub fn test_message_decode_1() {
        let data = "01093c4944537c4d53473e01403239386166316563653932306635373637656132393438376261363164643436613534636334313262653032303339316139653831636535633234383039653001cb7b226d73675f6964223a2236356336396230312d636634622d343563322d616165612d323263306365326531316533222c2273657373696f6e223a2230326462356631642d386535632d346464612d383064342d303337363835343465616138222c22757365726e616d65223a223c544f444f3e222c2264617465223a22323032312d31322d32395430343a35393a33392e3539333533372b30303a3030222c226d73675f74797065223a22657865637574655f7265706c79222c2276657273696f6e223a22352e33227d01c07b226d73675f6964223a223965303336313036373262393433393961343432316539373330333330326162222c2273657373696f6e223a226231323139393364663235613432643839376135653163383362306337616665222c22757365726e616d65223a22757365726e616d65222c2264617465223a22313937302d30312d30315430303a30303a30302b30303a3030222c226d73675f74797065223a22657865637574655f72657175657374222c2276657273696f6e223a22352e32227d01027b7d00467b22737461747573223a226f6b222c22657865637574696f6e5f636f756e74223a312c227061796c6f6164223a5b5d2c22757365725f65787072657373696f6e73223a7b7d7d";
        let hex_data = hex::decode(data).unwrap();
        let mut bytes = BytesMut::from(hex_data.as_slice());
        let mut codec = ZmqCodec::new();
        codec.waiting_for = 1;
        codec.state = DecoderState::FrameHeader;

        let message = codec
            .decode(&mut bytes)
            .expect("decode success")
            .expect("single message");

        eprintln!("{:?}", message);
        match message {
            Message::Message(m) => {
                assert_eq!(6, m.into_vecdeque().len());
            }
            _ => panic!("wrong message type"),
        }
        assert_eq!(bytes.len(), 0);
    }

    #[test]
    pub fn test_message_decode_2() {
        let data = "01093c4944537c4d53473e01406139346435366530343438353335303831316561623063663730623464356366373933653431653838616330666339646263346562326238616136643635306601cb7b226d73675f6964223a2263383466623933372d333162662d346335622d386430392d386535633230633434333636222c2273657373696f6e223a2230326462356631642d386535632d346464612d383064342d303337363835343465616138222c22757365726e616d65223a223c544f444f3e222c2264617465223a22323032312d31322d32395430343a35393a34332e3037343831332b30303a3030222c226d73675f74797065223a22657865637574655f7265706c79222c2276657273696f6e223a22352e33227d01c07b226d73675f6964223a223238646635316334303933313433643339393131346664333439643530396634222c2273657373696f6e223a226231323139393364663235613432643839376135653163383362306337616665222c22757365726e616d65223a22757365726e616d65222c2264617465223a22313937302d30312d30315430303a30303a30302b30303a3030222c226d73675f74797065223a22657865637574655f72657175657374222c2276657273696f6e223a22352e32227d01027b7d00467b22737461747573223a226f6b222c22657865637574696f6e5f636f756e74223a322c227061796c6f6164223a5b5d2c22757365725f65787072657373696f6e73223a7b7d7d";
        let hex_data = hex::decode(data).unwrap();
        let mut bytes = BytesMut::from(hex_data.as_slice());
        let mut codec = ZmqCodec::new();
        codec.waiting_for = 1;
        codec.state = DecoderState::FrameHeader;

        let message = codec
            .decode(&mut bytes)
            .expect("decode success")
            .expect("single message");
        eprintln!("{:?}", message);
        assert_eq!(bytes.len(), 0);
        match message {
            Message::Message(m) => {
                assert_eq!(6, m.into_vecdeque().len());
            }
            _ => panic!("wrong message type"),
        }
    }
}
