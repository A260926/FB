use super::*;

const MAX_READ_CHUNK_SIZE: usize = 64 * 1024;

#[test]
fn announced_length_never_reserves_storage() {
    for frame_len in [
        (2 * MAX_READ_CHUNK_SIZE + 1) as u64,
        16_u64 << 30,
        1_u64 << 40,
        1_u64 << 62,
    ] {
        let mut codec = ZmqCodec::new();
        codec.state = DecoderState::FrameHeader;
        codec.waiting_for = 1;
        let mut input = BytesMut::new();
        input.extend_from_slice(&[2]);
        input.extend_from_slice(&frame_len.to_be_bytes());

        // The header is parseable but no body storage may be reserved for it.
        match codec.decode_progress(&mut input).unwrap() {
            DecodeProgress::NeedMore { needed } => assert_eq!(needed, frame_len as usize),
            other => panic!("expected NeedMore, got {other:?}"),
        }
        assert!(input.capacity() < 64);

        // A few body bytes arriving before the peer stalls only allocate for
        // the bytes actually present, never for the announced length.
        let partial = 4096usize;
        input.resize(partial, 7);
        match codec.decode_progress(&mut input).unwrap() {
            DecodeProgress::NeedMore { needed } => {
                assert_eq!(needed, frame_len as usize - partial)
            }
            other => panic!("expected NeedMore, got {other:?}"),
        }
        assert!(input.capacity() < 1 << 20);
    }
}

#[test]
fn frames_beyond_chunk_size_decode_without_a_size_limit() {
    for frame_len in [2 * MAX_READ_CHUNK_SIZE + 1, 338_729] {
        let mut codec = ZmqCodec::new();
        codec.state = DecoderState::FrameHeader;
        codec.waiting_for = 1;
        let mut input = BytesMut::from(&[2][..]);
        input.extend_from_slice(&(frame_len as u64).to_be_bytes());
        assert!(matches!(
            codec.decode_progress(&mut input).unwrap(),
            DecodeProgress::NeedMore { .. }
        ));
        input.resize(frame_len, 7);

        let item = codec.decode_progress(&mut input).unwrap();
        let DecodeProgress::Item(Message::Message(message)) = item else {
            panic!("expected a decoded message, got {item:?}");
        };
        assert_eq!(message.get(0).unwrap().len(), frame_len);
        assert!(input.is_empty());
    }
}

#[test]
fn even_unaddressable_lengths_do_not_allocate_storage() {
    // The largest possible announcement is accepted as a parse state; only a
    // length wider than the platform's usize (32-bit targets) is an error.
    // In both cases the codec reserves nothing for the missing body.
    let mut codec = ZmqCodec::new();
    codec.state = DecoderState::FrameHeader;
    codec.waiting_for = 1;
    let mut input = BytesMut::from(&[2][..]);
    input.extend_from_slice(&u64::MAX.to_be_bytes());
    let result = codec.decode_progress(&mut input);
    if usize::BITS < 64 {
        assert!(matches!(
            result,
            Err(CodecError::Decode(
                "Frame length exceeds addressable memory"
            ))
        ));
    } else {
        // The nine header bytes are already buffered, so the remaining demand
        // is the announced length minus those bytes. No storage is reserved.
        assert!(matches!(
            result,
            Ok(DecodeProgress::NeedMore { needed }) if needed == usize::MAX - 9
        ));
    }
    assert!(input.capacity() < 64);
}
