use super::*;
use crate::codec::buffer::ReadBuffer;

const MAX_READ_CHUNK_SIZE: usize = 64 * 1024;

fn codec_after_header() -> ZmqCodec {
    let mut codec = ZmqCodec::new();
    codec.state = DecoderState::FrameHeader;
    codec.waiting_for = 1;
    codec
}

#[test]
fn large_frame_is_detached_and_backing_storage_is_released() {
    for frame_len in [2 * MAX_READ_CHUNK_SIZE + 1, 338_729] {
        let mut codec = codec_after_header();
        let mut input = ReadBuffer::new(128, MAX_READ_CHUNK_SIZE);
        input.extend_from_slice(&[2]);
        input.extend_from_slice(&(frame_len as u64).to_be_bytes());
        input.extend_from_slice(&vec![7; frame_len]);

        let retained = codec.decode_next(&mut input).unwrap().unwrap();
        let Message::Message(message) = retained else {
            panic!("expected a message");
        };
        let frame = message.get(0).unwrap();
        assert_eq!(frame.len(), frame_len);
        assert!(frame.as_ref().iter().all(|&byte| byte == 7));

        // The whole frame was consumed and detached: nothing stays buffered and
        // the backing allocation is returned rather than held at max size.
        assert!(input.is_empty());
        assert_eq!(input.capacity(), 0);
    }
}

#[test]
fn small_frame_is_copied_while_the_backing_buffer_keeps_its_tail() {
    let mut codec = codec_after_header();
    let mut input = ReadBuffer::new(128, MAX_READ_CHUNK_SIZE);
    input.extend_from_slice(&[0, 5]);
    input.extend_from_slice(b"hello");
    input.extend_from_slice(&[0, 1, b'z']);

    let first = codec.decode_next(&mut input).unwrap().unwrap();
    let Message::Message(first) = first else {
        panic!("expected a message");
    };
    assert_eq!(first.get(0).unwrap().as_ref(), b"hello");
    // A tail remains, so the backing allocation stays alive for reuse.
    assert!(!input.is_empty());
    assert!(input.capacity() > 0);

    let second = codec.decode_next(&mut input).unwrap().unwrap();
    let Message::Message(second) = second else {
        panic!("expected a message");
    };
    assert_eq!(second.get(0).unwrap().as_ref(), b"z");
    // Fully drained: the allocation is released.
    assert!(input.is_empty());
    assert_eq!(input.capacity(), 0);
}

#[test]
fn announced_length_does_not_grow_the_buffer_ahead_of_real_bytes() {
    let mut codec = codec_after_header();
    let mut input = ReadBuffer::new(128, MAX_READ_CHUNK_SIZE);
    // A representable but enormous frame; only the header actually arrives.
    input.extend_from_slice(&[2]);
    input.extend_from_slice(&(16_u64 << 30).to_be_bytes());

    assert!(codec.decode_next(&mut input).unwrap().is_none());
    // The nine header bytes were parsed but no frame body was reserved: the
    // buffer holds nothing and stays far below one maximum read chunk.
    assert_eq!(input.len(), 0);
    assert!(input.capacity() < MAX_READ_CHUNK_SIZE);
}

#[test]
fn read_buffer_recovery_rejects_lengths_exceeding_configured_capacity() {
    for max_size in [3000, MAX_READ_CHUNK_SIZE] {
        for frame_len in [u64::MAX, isize::MAX as u64 - max_size as u64 + 1] {
            let mut options = SocketOptions::default();
            options.read_buffer(128, max_size, 2);
            let mut codec = ZmqCodec::with_options(&options);
            codec.state = DecoderState::FrameHeader;
            codec.waiting_for = 1;
            let mut input = BytesMut::from(&[2][..]);
            input.extend_from_slice(&frame_len.to_be_bytes());
            assert!(matches!(
                codec.decode(&mut input),
                Err(CodecError::Decode(
                    "Frame length exceeds read buffer capacity"
                ))
            ));
        }
    }
}
