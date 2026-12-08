//! Provides support for the niche use case of reading MIDI events from a non-delimited stream.
//!
//! Low level drivers or embedded devices might have access to raw MIDI streams, which are just a
//! stream of bytes that might arrive at any rate.
//!
//! For this use case, the `MidiStream` type is provided, which can receive streaming bytes and
//! produces MIDI messages.
//!
//! Handles all of the quirks specific to MIDI streams, including System Realtime messages embedded
//! in the middle of another message.

use crate::{
    event::MidiMessage,
    live::{LiveEvent, SystemRealtime},
    prelude::*,
};

/// A streaming raw MIDI parser.
/// This parser takes raw MIDI, *not* `.midi` files!
///
/// Channel messages are delivered as soon as their last data byte arrives, and their status is
/// kept as running status for the data bytes that follow.
/// System Common messages with a fixed length (MTC quarter frame, song position, song select and
/// tune request) are also delivered as soon as they are complete, and cancel running status:
/// data bytes following them are ignored until the next status byte.
/// SysEx and undefined System Common messages last until the next non-realtime status byte (or
/// until `flush`), and cancel running status as well.
/// System Realtime bytes are delivered immediately, wherever they appear, without affecting any
/// other message.
///
/// Read the module documentation for more info.
#[derive(Clone, Debug, Default)]
pub struct MidiStream<B = DefaultBuffer> {
    status: Option<u8>,
    data: B,
    pending: Vec<u8>,
}
impl MidiStream {
    /// Create a new clean midi stream with the default buffer size.
    #[inline]
    pub fn new() -> MidiStream {
        MidiStream::default()
    }
}
impl<B: Buffer> MidiStream<B> {
    /// Create a new clean midi stream using the given data buffer.
    #[inline]
    pub fn with_buffer(mut buf: B) -> MidiStream<B> {
        buf.clear();
        MidiStream {
            status: None,
            data: buf,
            pending: Vec::new(),
        }
    }

    #[inline]
    fn event(&mut self, status: u8, mut handle_ev: impl FnMut(LiveEvent)) {
        if let Ok(ev) = LiveEvent::read(status, self.data.as_slice()) {
            handle_ev(ev);
        }
    }

    /// Decode as many complete messages as possible from `buf`.
    ///
    /// Returns the offset of the first byte that belongs to a message that is not complete yet.
    /// Everything before that offset has been fully processed.
    /// When a message is left unfinished, its status is left in `self.status` and the data bytes
    /// seen so far are left in `self.data`.
    fn scan(&mut self, buf: &[u8], handle_ev: &mut impl FnMut(LiveEvent)) -> usize {
        let mut running = self.status;
        let mut i = 0;
        while i < buf.len() {
            let start = i;
            let byte = buf[i];
            if byte >= 0xF8 {
                //System Realtime, never affects the running status
                handle_ev(LiveEvent::Realtime(SystemRealtime::new(byte)));
                i += 1;
                continue;
            }
            let status = if byte >= 0x80 {
                i += 1;
                byte
            } else {
                match running {
                    Some(status) => status,
                    None => {
                        //Data byte without a status, nothing to attach it to
                        i += 1;
                        continue;
                    }
                }
            };
            running = Some(status);
            self.data.clear();
            if status < 0xF0 {
                //Channel message, fixed length
                let len = MidiMessage::msg_length(status);
                if let Some(raw) = buf.get(i..i + len) {
                    if raw.iter().all(|&b| b < 0x80) {
                        //Fast path: the whole message is contiguous in the input
                        if let Ok(ev) = LiveEvent::read(status, u7::slice_from_int(raw)) {
                            handle_ev(ev);
                        }
                        self.status = Some(status);
                        i += len;
                        continue;
                    }
                }
                loop {
                    let byte = match buf.get(i) {
                        Some(&b) => b,
                        None => {
                            self.status = Some(status);
                            return start;
                        }
                    };
                    if byte >= 0xF8 {
                        handle_ev(LiveEvent::Realtime(SystemRealtime::new(byte)));
                        i += 1;
                    } else if byte >= 0x80 {
                        //Truncated by another status, the partial message is dropped
                        break;
                    } else {
                        let _ = self.data.push(&[u7::new(byte)]);
                        i += 1;
                        if self.data.as_slice().len() == len {
                            self.event(status, &mut *handle_ev);
                            self.data.clear();
                            self.status = Some(status);
                            break;
                        }
                    }
                }
            } else if let 0xF1 | 0xF2 | 0xF3 | 0xF6 = status {
                //System Common with a fixed length.
                //Delivered as soon as its data is complete, and cancels running status
                let len = match status {
                    0xF2 => 2,
                    0xF6 => 0,
                    _ => 1,
                };
                loop {
                    if self.data.as_slice().len() == len {
                        self.event(status, &mut *handle_ev);
                        self.data.clear();
                        running = None;
                        break;
                    }
                    let byte = match buf.get(i) {
                        Some(&b) => b,
                        None => {
                            self.status = Some(status);
                            return start;
                        }
                    };
                    if byte >= 0xF8 {
                        handle_ev(LiveEvent::Realtime(SystemRealtime::new(byte)));
                        i += 1;
                    } else if byte >= 0x80 {
                        //Truncated by another status, the partial message is dropped
                        self.data.clear();
                        break;
                    } else {
                        let _ = self.data.push(&[u7::new(byte)]);
                        i += 1;
                    }
                }
            } else {
                //SysEx and undefined System Common: the message runs until the next non-realtime
                //status byte
                loop {
                    let run = buf[i..]
                        .iter()
                        .position(|&b| b >= 0x80)
                        .map(|off| i + off)
                        .unwrap_or(buf.len());
                    if running.is_some() && self.data.push(u7::slice_from_int(&buf[i..run])).is_err() {
                        //Data for this message is too long, drop it
                        running = None;
                        self.data.clear();
                    }
                    i = run;
                    match buf.get(i) {
                        Some(&b) if b >= 0xF8 => {
                            handle_ev(LiveEvent::Realtime(SystemRealtime::new(b)));
                            i += 1;
                        }
                        Some(_) => {
                            if running.is_some() {
                                self.event(status, &mut *handle_ev);
                            }
                            self.data.clear();
                            break;
                        }
                        None => {
                            if running.is_none() {
                                return i;
                            }
                            if status == 0xF7 && self.data.as_slice().is_empty() {
                                //A lone end-of-exclusive never produces an event, so there is no
                                //need to hold it back
                                return i;
                            }
                            self.status = Some(status);
                            return start;
                        }
                    }
                }
            }
        }
        buf.len()
    }

    /// Feeds a slice of bytes to the stream, calling the `handle_ev` closure whenever a complete
    /// event is read.
    ///
    /// Calling `feed` with many small slices is equivalent to calling `feed` with one large
    /// concatenation of them all.
    ///
    /// Note that some calls to `feed` might produce no events, and others may produce as many as
    /// the amount of bytes fed in.
    pub fn feed(&mut self, bytes: &[u8], mut handle_ev: impl FnMut(LiveEvent)) {
        if self.pending.is_empty() {
            let used = self.scan(bytes, &mut handle_ev);
            self.pending.extend_from_slice(&bytes[used..]);
        } else {
            //Glue the unfinished message to the new bytes so that it can be decoded from one
            //contiguous slice
            let mut buf = mem::take(&mut self.pending);
            buf.extend_from_slice(bytes);
            let used = self.scan(&buf, &mut handle_ev);
            buf.drain(..used);
            self.pending = buf;
        }
    }

    /// Indicates to the stream that this is an event boundary, such as for example when the stream
    /// is closed.
    /// Not calling this function might drop some pending events.
    pub fn flush(&mut self, handle_ev: impl FnMut(LiveEvent)) {
        //The unfinished message was already decoded up to the end of the input by the last
        //`feed`, so its status and data are ready to be finished off
        self.pending.clear();
        if let Some(status) = self.status.take() {
            //Only SysEx and undefined System Common messages are open-ended, anything else that
            //is still pending is incomplete
            if let 0xF0 | 0xF4 | 0xF5 = status {
                self.event(status, handle_ev);
            }
            self.data.clear();
        }
    }
}

/// Describes types that can be used as data buffers for the [`MidiStream`](struct.MidiStream.html)
/// type.
///
/// This trait is automatically implemented by the [`stack_buffer!`](../macro.stack_buffer.html)
/// macro, and very rarely should be implemented manually.
pub trait Buffer {
    /// Add a new slice of data to the tail of the buffer.
    fn push(&mut self, data: &[u7]) -> StdResult<(), ()>;
    /// Clear the entire buffer.
    fn clear(&mut self);
    /// Present the buffer contents as a slice of 7-bit units.
    fn as_slice(&self) -> &[u7];
}

/// A `Buffer` with virtually unlimited capacity.
#[cfg(feature = "alloc")]
impl Buffer for Vec<u7> {
    #[inline]
    fn push(&mut self, data: &[u7]) -> StdResult<(), ()> {
        self.extend_from_slice(data);
        Ok(())
    }
    #[inline]
    fn clear(&mut self) {
        Vec::clear(self)
    }
    #[inline]
    fn as_slice(&self) -> &[u7] {
        self
    }
}

/// Define a stack buffer type, suitable for use with [`MidiStream`](stream/struct.MidiStream.html).
///
/// # Usage
///
/// The `stack_buffer!` macro defines a buffer type, which can later be instatiated for use with
/// a `MidiStream`.
///
/// ```rust
/// midly::stack_buffer! {
///     struct MyBuffer([u8; 12345]);
/// }
///
/// use midly::stream::MidiStream;
/// let stream = MidiStream::with_buffer(MyBuffer::new());
/// ```
///
/// Buffers can have attributes, documentation, and be made `pub`lic.
///
/// ```rust
/// midly::stack_buffer! {
///     /// A very small buffer.
///     #[repr(C)]
///     pub struct MyBuffer([u8; 16]);
/// }
///
/// use midly::stream::MidiStream;
/// let stream = MidiStream::<MyBuffer>::default();
/// ```
#[macro_export]
macro_rules! stack_buffer {
    {
        @impl_def {$($attr:meta)*} {$($pub:ident)?} {$name:ident} {$size:expr}
    } => {
        $(#[$attr])*
        #[derive(Clone)]
        $($pub)? struct $name {
            buf: [$crate::num::u7; $size],
            len: usize,
        }
        impl core::hash::Hash for $name {
            #[inline]
            fn hash<H: core::hash::Hasher>(&self, h: &mut H) {
                h.write($crate::num::u7::slice_as_int(&self.buf[..self.len]));
                h.write(&[0xFF]);
            }
        }
        impl core::fmt::Debug for $name {
            fn fmt(&self, f: &mut core::fmt::Formatter) -> core::fmt::Result {
                write!(f, concat!(stringify!($name), "["))?;
                for databyte in self.buf.iter() {
                    write!(f, "{:02x}", databyte.as_int())?;
                }
                write!(f, "]")?;
                Ok(())
            }
        }
        impl $name {
            pub const MAX_CAP: usize = $size;
            #[inline]
            $($pub)? const fn new() -> $name {
                $name {
                    buf: [$crate::num::u7::new(0); $size],
                    len: 0,
                }
            }
        }
        impl core::default::Default for $name {
            #[inline]
            fn default() -> $name {
                Self::new()
            }
        }
        impl $crate::stream::Buffer for $name {
            #[inline]
            fn push(&mut self, data: &[$crate::num::u7]) -> core::result::Result<(), ()> {
                let new_len = self.len + data.len();
                if new_len > Self::MAX_CAP {
                    Err(())
                } else {
                    self.buf[self.len..new_len].copy_from_slice(data);
                    self.len = new_len;
                    Ok(())
                }
            }
            #[inline]
            fn clear(&mut self) {
                self.len = 0;
            }
            #[inline]
            fn as_slice(&self) -> &[$crate::num::u7] {
                &self.buf[..self.len]
            }
        }
    };
    {
        $(#[$attr:meta])*
        struct $name:ident([u8; $size:expr]);
    }=> {
        $crate::stack_buffer!(@impl_def {$($attr)*} {} {$name} {$size});
    };
    {
        $(#[$attr:meta])*
        pub struct $name:ident([u8; $size:expr]);
    }=> {
        $crate::stack_buffer!(@impl_def {$($attr)*} {pub} {$name} {$size});
    };
}

macro_rules! default_buffer_def {
    ($($item:item)*) => {
        /// The default buffer type used for [`MidiStream`](struct.MidiStream.html).
        /// By default it will have a reasonable maximum capacity, but the `Buffer` trait can be
        /// implemented for fine-grained control.
        ///
        /// # Implementation notes
        ///
        /// Currently, when the `alloc` feature is used a `Vec` is used for the backing allocation,
        /// limited to a maximum of 256KB.
        ///
        /// When the `alloc` feature is disabled a 16KB stack buffer is used instead.
        ///
        /// This implementation is subject to change at any time, including reductions in size.
        #[derive(Clone, Hash, Default)]
        $($item)*
    };
}
pub use self::default_buf_impl::DefaultBuffer;

#[cfg(feature = "alloc")]
mod default_buf_impl {
    use super::*;

    default_buffer_def! {
        pub struct DefaultBuffer {
            buf: Vec<u7>,
        }
    }

    impl fmt::Debug for DefaultBuffer {
        fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
            write!(f, "DefaultBuffer[")?;
            for databyte in self.buf.iter() {
                write!(f, "{:02x}", databyte.as_int())?;
            }
            write!(f, "]")?;
            Ok(())
        }
    }
    impl DefaultBuffer {
        const MAX_CAP: usize = 256 * 1024;
        /// Get the maximum capacity of this buffer.
        #[inline]
        pub const fn max_cap(&self) -> usize {
            Self::MAX_CAP
        }
        /// Create a new empty buffer.
        #[inline]
        pub const fn new() -> DefaultBuffer {
            DefaultBuffer { buf: Vec::new() }
        }
    }
    impl Buffer for DefaultBuffer {
        #[inline]
        fn push(&mut self, data: &[u7]) -> StdResult<(), ()> {
            if self.buf.len() + data.len() > Self::MAX_CAP {
                Err(())
            } else {
                self.buf.extend_from_slice(data);
                Ok(())
            }
        }
        #[inline]
        fn clear(&mut self) {
            self.buf.clear()
        }
        #[inline]
        fn as_slice(&self) -> &[u7] {
            &self.buf[..]
        }
    }
}

#[cfg(not(feature = "alloc"))]
mod default_buf_impl {
    use super::*;

    default_buffer_def! {
        pub struct DefaultBuffer {
            buf: InnerBuf,
        }
    }
    stack_buffer! {
        struct InnerBuf([u8; 16*1024]);
    }
    impl fmt::Debug for DefaultBuffer {
        fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
            fmt::Debug::fmt(&self.buf, f)
        }
    }
    impl DefaultBuffer {
        /// Get the maximum capacity of this buffer.
        #[inline]
        pub const fn max_cap(&self) -> usize {
            InnerBuf::MAX_CAP
        }
        /// Create a new empty buffer.
        #[inline]
        pub const fn new() -> DefaultBuffer {
            DefaultBuffer {
                buf: InnerBuf::new(),
            }
        }
    }
    impl Buffer for DefaultBuffer {
        #[inline]
        fn push(&mut self, data: &[u7]) -> StdResult<(), ()> {
            self.buf.push(data)
        }
        #[inline]
        fn clear(&mut self) {
            self.buf.clear()
        }
        #[inline]
        fn as_slice(&self) -> &[u7] {
            self.buf.as_slice()
        }
    }
}
