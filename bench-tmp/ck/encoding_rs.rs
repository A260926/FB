//! Minimal stub of the `encoding_rs` pieces this crate uses, for offline type checking only.
use std::borrow::Cow;

#[derive(Clone, Copy)]
pub struct Encoding;

pub enum EncoderResult {
    InputEmpty,
    OutputFull,
    Unmappable(char),
}

impl Encoding {
    pub fn for_label_no_replacement(_label: &[u8]) -> Option<&'static Encoding> {
        Some(&Encoding)
    }
    pub fn decode_without_bom_handling<'a>(&self, _bytes: &'a [u8]) -> (Cow<'a, str>, bool) {
        (Cow::Borrowed(""), false)
    }
    pub fn name(&self) -> &'static str {
        "utf-8"
    }
    pub fn new_encoder(&self) -> Encoder {
        Encoder
    }
}

pub struct Encoder;

impl Encoder {
    pub fn max_buffer_length_from_utf8_without_replacement(&self, _len: usize) -> Option<usize> {
        Some(0)
    }
    pub fn encode_from_utf8_to_vec_without_replacement(
        &mut self,
        _src: &str,
        _dst: &mut Vec<u8>,
        _last: bool,
    ) -> (EncoderResult, usize) {
        (EncoderResult::InputEmpty, 0)
    }
}
