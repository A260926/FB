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
    dropped: bool,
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
            dropped: false,
        }
    }

    #[inline]
    fn event(&mut self, status: u8, mut handle_ev: impl FnMut(LiveEvent)) {
        if let Ok(ev) = LiveEvent::read(status, self.data.as_slice()) {
            handle_ev(ev);
        }
    }

    /// Processes a slice of bytes, updating the stream state and emitting events as they become
    /// complete.
    ///
    /// The scan is fully incremental: all the state needed to continue parsing (`status`, the
    /// partial message data and the running status) lives in `MidiStream` and every byte is
    /// examined exactly once. A message is never re-parsed or copied when the input is split, so
    /// the events produced do not depend on where the call boundaries fall.
    fn scan(&mut self, buf: &[u8], handle_ev: &mut impl FnMut(LiveEvent)) {
        //Running status: the status of the message currently accepting data bytes. This is either
        //a channel message (complete or partially accumulated), a fixed-length system common
        //message being accumulated, or an open-ended SysEx or undefined System Common message.
        //Realtime bytes never become running status. `self.status` holds the same value across
        //calls; `running` just mirrors it for the duration of this scan.
        let mut running = self.status;
        let mut i = 0;
        while i < buf.len() {
            let byte = buf[i];
            if byte >= 0xF8 {
                //System Realtime, delivered immediately and never affecting the running status
                handle_ev(LiveEvent::Realtime(SystemRealtime::new(byte)));
                i += 1;
                continue;
            }
            let status = if byte >= 0x80 {
                //A non-realtime status byte ends the previous message and starts a new one
                if let Some(prev) = running {
                    if prev >= 0xF0 && fixed_len(prev).is_none() && !self.dropped {
                        //Open-ended messages are delivered when terminated, even if they carry
                        //no data (a bare SysEx is still an event)
                        self.event(prev, &mut *handle_ev);
                    }
                    //A truncated message is simply dropped
                    self.data.clear();
                    self.dropped = false;
                }
                //A new status starts a fresh message, so any partially-buffered bytes are
                //already discarded and nothing has been dropped from the new buffer yet
                running = Some(byte);
                self.status = Some(byte);
                i += 1;
                if fixed_len(byte) == Some(0) {
                    //Tune Request carries no data, so it is complete right away
                    self.event(byte, &mut *handle_ev);
                    self.data.clear();
                    running = None;
                    self.status = None;
                }
                continue;
            } else {
                match running {
                    //A data byte without a status has nothing to attach it to
                    None => {
                        i += 1;
                        continue;
                    }
                    Some(status) => status,
                }
            };

            let len = fixed_len(status);
            if let Some(len) = len {
                //Fast path: when the whole message is contiguous in the input and not already
                //partially buffered, decode it directly without going through the buffer
                if self.data.as_slice().is_empty() && !self.dropped {
                    if let Some(raw) = buf.get(i..i + len) {
                        if raw.iter().all(|&b| b < 0x80) {
                            if let Ok(ev) = LiveEvent::read(status, u7::slice_from_int(raw)) {
                                handle_ev(ev);
                            }
                            i += len;
                            if status < 0xF0 {
                                //Channel messages keep the running status
                                self.status = Some(status);
                            } else {
                                //Fixed-length system common messages cancel it
                                running = None;
                                self.status = None;
                            }
                            continue;
                        }
                    }
                }
            }

            //Slow path: accumulate the message byte by byte, possibly across several calls.
            //A message that does not fit in the buffer is abandoned: its bytes are no longer
            //accumulated, and no event is produced for it when it ends.
            if self.dropped || self.data.push(&[u7::new(byte)]).is_err() {
                self.dropped = true;
            }
            i += 1;
            if let Some(len) = len {
                if !self.dropped && self.data.as_slice().len() == len {
                    self.event(status, &mut *handle_ev);
                    self.data.clear();
                    if status < 0xF0 {
                        //Channel messages keep the running status
                        self.status = Some(status);
                    } else {
                        //Fixed-length system common messages cancel it
                        running = None;
                        self.status = None;
                    }
                } else if self.dropped {
                    //The complete message could not be buffered: cancel the running status so
                    //that no partial data is ever delivered later
                    running = None;
                    self.status = None;
                    self.dropped = false;
                }
            }
            //Open-ended messages keep accumulating until a status byte or `flush`
        }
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
        //The scan is incremental: all the state needed to continue is kept in `self`, so the input
        //never has to be buffered or rescanned. This keeps the cost linear in the input size,
        //regardless of how the stream is split into calls.
        self.scan(bytes, &mut handle_ev);
    }

    /// Indicates to the stream that this is an event boundary, such as for example when the stream
    /// is closed.
    /// Not calling this function might drop some pending events.
    pub fn flush(&mut self, handle_ev: impl FnMut(LiveEvent)) {
        //The unfinished message was already decoded up to the end of the input by the last
        //`feed`, so its status and data are ready to be finished off
        if let Some(status) = self.status.take() {
            //Only SysEx and undefined System Common messages are open-ended, anything else that
            //is still pending is incomplete
            if let 0xF0 | 0xF4 | 0xF5 = status {
                if !self.dropped {
                    self.event(status, handle_ev);
                }
            }
            self.data.clear();
            self.dropped = false;
        }
    }
}

/// The number of data bytes a message with the given status takes once it is complete, or `None`
/// for messages that are open-ended (SysEx and undefined System Common, `0xF0` and `0xF4..=0xF5`).
/// Note that `0xF7` (end of exclusive) is open-ended as well: when it is not terminating a SysEx
/// message it is parsed as an undefined System Common message.
#[inline]
fn fixed_len(status: u8) -> Option<usize> {
    match status {
        0x80..=0xEF => Some(MidiMessage::msg_length(status)),
        0xF1 | 0xF3 => Some(1),
        0xF2 => Some(2),
        0xF6 => Some(0),
        _ => None,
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
