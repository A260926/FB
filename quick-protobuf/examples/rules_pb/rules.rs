// Automatically generated rust module for 'rules.proto' file

#![allow(non_snake_case)]
#![allow(non_upper_case_globals)]
#![allow(non_camel_case_types)]
#![allow(unused_imports)]
#![allow(unknown_lints)]
#![allow(clippy::all)]
#![cfg_attr(rustfmt, rustfmt_skip)]


use std::borrow::Cow;
use quick_protobuf::{MessageInfo, MessageRead, MessageWrite, BytesReader, Writer, WriterBackend, Result, PackedFixed, PackedFixedIntoIter, PackedFixedRefIter};
use quick_protobuf::sizeofs::*;
use super::*;

#[allow(clippy::derive_partial_eq_without_eq)]
#[derive(Default, Debug, PartialEq, Clone)]
pub struct Span<'a> {
    pub line: Option<u32>,
    pub col: Option<u32>,
    pub file: Option<Cow<'a, str>>,
}

impl<'a> MessageRead<'a> for Span<'a> {
    fn from_reader(r: &mut BytesReader, bytes: &'a [u8]) -> Result<Self> {
        let mut msg = Self::default();
        while !r.is_eof() {
            match r.next_tag(bytes) {
                Ok(8) => msg.line = Some(r.read_uint32(bytes)?),
                Ok(16) => msg.col = Some(r.read_uint32(bytes)?),
                Ok(26) => msg.file = Some(r.read_string(bytes).map(Cow::Borrowed)?),
                Ok(t) => { r.read_unknown(bytes, t)?; }
                Err(e) => return Err(e),
            }
        }
        Ok(msg)
    }
}

impl<'a> MessageWrite for Span<'a> {
    fn get_size(&self) -> usize {
        0
        + self.line.as_ref().map_or(0, |&m| 1 + sizeof_varint(*(&m) as u64))
        + self.col.as_ref().map_or(0, |&m| 1 + sizeof_varint(*(&m) as u64))
        + self.file.as_ref().map_or(0, |m| 1 + sizeof_len((&m).len()))
    }

    fn write_message<W: WriterBackend>(&self, w: &mut Writer<W>) -> Result<()> {
        self.line.as_ref().map_or(Ok(()), |&m| w.write_with_tag(8, |w| w.write_uint32(*&m)))?;
        self.col.as_ref().map_or(Ok(()), |&m| w.write_with_tag(16, |w| w.write_uint32(*&m)))?;
        self.file.as_ref().map_or(Ok(()), |m| w.write_with_tag(26, |w| w.write_string(&m)))?;
        Ok(())
    }
}

#[allow(clippy::derive_partial_eq_without_eq)]
#[derive(Default, Debug, PartialEq, Clone)]
pub struct Expr<'a> {
    pub op: Option<Cow<'a, str>>,
    pub ival: Option<i64>,
    pub literal: Option<Cow<'a, [u8]>>,
    pub args: Vec<Expr<'a>>,
    pub guard: Option<Box<Expr<'a>>>,
    pub refs: Vec<i32>,
    pub weights: PackedFixed<'a, f64>,
    pub span: Option<Span<'a>>,
}

impl<'a> MessageRead<'a> for Expr<'a> {
    fn from_reader(r: &mut BytesReader, bytes: &'a [u8]) -> Result<Self> {
        let mut msg = Self::default();
        while !r.is_eof() {
            match r.next_tag(bytes) {
                Ok(10) => msg.op = Some(r.read_string(bytes).map(Cow::Borrowed)?),
                Ok(16) => msg.ival = Some(r.read_sint64(bytes)?),
                Ok(26) => msg.literal = Some(r.read_bytes(bytes).map(Cow::Borrowed)?),
                Ok(34) => msg.args.push(r.read_message::<Expr>(bytes)?),
                Ok(42) => msg.guard = Some(Box::new(r.read_message::<Expr>(bytes)?)),
                Ok(50) => msg.refs = r.read_packed(bytes, |r, bytes| Ok(r.read_int32(bytes)?))?,
                Ok(58) => msg.weights = r.read_packed_fixed(bytes)?,
                Ok(66) => msg.span = Some(r.read_message::<Span>(bytes)?),
                Ok(t) => { r.read_unknown(bytes, t)?; }
                Err(e) => return Err(e),
            }
        }
        Ok(msg)
    }
}

impl<'a> MessageWrite for Expr<'a> {
    fn get_size(&self) -> usize {
        0
        + self.op.as_ref().map_or(0, |m| 1 + sizeof_len((&m).len()))
        + self.ival.as_ref().map_or(0, |&m| 1 + sizeof_sint64(*(&m)))
        + self.literal.as_ref().map_or(0, |m| 1 + sizeof_len((&m).len()))
        + self.args.iter().map(|s| 1 + sizeof_len((s).get_size())).sum::<usize>()
        + self.guard.as_ref().map_or(0, |m| 1 + sizeof_len((m).get_size()))
        + if self.refs.is_empty() { 0 } else { 1 + sizeof_len(self.refs.iter().map(|&s| sizeof_varint(*(&s) as u64)).sum::<usize>()) }
        + if self.weights.is_empty() { 0 } else { 1 + sizeof_len(self.weights.len() * 8) }
        + self.span.as_ref().map_or(0, |m| 1 + sizeof_len((m).get_size()))
    }

    fn write_message<W: WriterBackend>(&self, w: &mut Writer<W>) -> Result<()> {
        self.op.as_ref().map_or(Ok(()), |m| w.write_with_tag(10, |w| w.write_string(&m)))?;
        self.ival.as_ref().map_or(Ok(()), |&m| w.write_with_tag(16, |w| w.write_sint64(*&m)))?;
        self.literal.as_ref().map_or(Ok(()), |m| w.write_with_tag(26, |w| w.write_bytes(&m)))?;
        for s in &self.args { w.write_with_tag(34, |w| w.write_message(s))?; }
        self.guard.as_ref().map_or(Ok(()), |m| w.write_with_tag(42, |w| w.write_message(&*(*(m)))))?;
        w.write_packed_with_tag(50, &self.refs, |w, &m| w.write_int32(*&m), &|&m| sizeof_varint(*(&m) as u64))?;
        w.write_packed_fixed_with_tag(58, &self.weights)?;
        self.span.as_ref().map_or(Ok(()), |m| w.write_with_tag(66, |w| w.write_message(m)))?;
        Ok(())
    }
}

#[allow(clippy::derive_partial_eq_without_eq)]
#[derive(Default, Debug, PartialEq, Clone)]
pub struct RuleSet<'a> {
    pub tenant: Option<Cow<'a, str>>,
    pub version: Option<u64>,
    pub rules: Vec<Expr<'a>>,
    pub labels: Vec<Cow<'a, str>>,
}

impl<'a> MessageRead<'a> for RuleSet<'a> {
    fn from_reader(r: &mut BytesReader, bytes: &'a [u8]) -> Result<Self> {
        let mut msg = Self::default();
        while !r.is_eof() {
            match r.next_tag(bytes) {
                Ok(10) => msg.tenant = Some(r.read_string(bytes).map(Cow::Borrowed)?),
                Ok(17) => msg.version = Some(r.read_fixed64(bytes)?),
                Ok(26) => msg.rules.push(r.read_message::<Expr>(bytes)?),
                Ok(34) => msg.labels.push(r.read_string(bytes).map(Cow::Borrowed)?),
                Ok(t) => { r.read_unknown(bytes, t)?; }
                Err(e) => return Err(e),
            }
        }
        Ok(msg)
    }
}

impl<'a> MessageWrite for RuleSet<'a> {
    fn get_size(&self) -> usize {
        0
        + self.tenant.as_ref().map_or(0, |m| 1 + sizeof_len((&m).len()))
        + self.version.as_ref().map_or(0, |&m| 1 + 8)
        + self.rules.iter().map(|s| 1 + sizeof_len((s).get_size())).sum::<usize>()
        + self.labels.iter().map(|s| 1 + sizeof_len((&s).len())).sum::<usize>()
    }

    fn write_message<W: WriterBackend>(&self, w: &mut Writer<W>) -> Result<()> {
        self.tenant.as_ref().map_or(Ok(()), |m| w.write_with_tag(10, |w| w.write_string(&m)))?;
        self.version.as_ref().map_or(Ok(()), |&m| w.write_with_tag(17, |w| w.write_fixed64(*&m)))?;
        for s in &self.rules { w.write_with_tag(26, |w| w.write_message(s))?; }
        for s in &self.labels { w.write_with_tag(34, |w| w.write_string(s))?; }
        Ok(())
    }
}

