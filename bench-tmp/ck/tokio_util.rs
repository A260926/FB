//! Minimal stub of the `tokio-util` codec traits, for offline type checking only.
pub mod codec {
    pub trait Decoder {
        type Item;
        type Error;
        fn decode(&mut self, src: &mut bytes::BytesMut) -> Result<Option<Self::Item>, Self::Error>;
    }

    pub trait Encoder<T> {
        type Error;
        fn encode(&mut self, item: T, dst: &mut bytes::BytesMut) -> Result<(), Self::Error>;
    }
}
