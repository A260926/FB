//! An EOCD whose comment-length field runs past the end of the file must still open: the comment
//! is the bytes physically present, and entries/contents match what other readers report. These
//! cases used to fail with "EOCD comment exceeds file boundary" / "Invalid EOCD comment length".

#![cfg(not(miri))] // I/O and allocation accounting are host-only.

use std::alloc::{GlobalAlloc, Layout, System};
use std::cell::Cell;
use std::io::{Cursor, Read, Seek, SeekFrom, Write};

use zip::read::Config;
use zip::unstable::format::magic::Magic;
use zip::unstable::read::ZipIterable;
use zip::write::SimpleFileOptions;
use zip::{CompressionMethod, ZipArchive, ZipWriter};

const EOCD_SIG: [u8; 4] = [0x50, 0x4b, 0x05, 0x06];

/// A stored archive with two entries and the given archive comment.
fn reference_archive(comment: &[u8]) -> Vec<u8> {
    let mut writer = ZipWriter::new(Cursor::new(Vec::new()));
    writer.set_raw_comment(comment.to_vec().into_boxed_slice()).unwrap();
    let options = SimpleFileOptions::default().compression_method(CompressionMethod::Stored);
    writer.start_file("a.txt", options).unwrap();
    writer.write_all(b"alpha contents").unwrap();
    writer.start_file("dir/b.txt", options).unwrap();
    writer.write_all(b"beta contents").unwrap();
    writer.finish().unwrap().into_inner()
}

fn eocd_offset(data: &[u8]) -> usize {
    data.windows(4)
        .rposition(|w| w == EOCD_SIG)
        .expect("archive has an EOCD")
}

/// Patch the EOCD comment-length field and optionally truncate the file afterwards.
fn patch_comment_length(data: &mut Vec<u8>, new_length: u16) {
    let eocd = eocd_offset(data);
    data[eocd + 20..eocd + 22].copy_from_slice(&new_length.to_le_bytes());
}

fn entry_names(archive: &ZipArchive<Cursor<&Vec<u8>>>) -> Vec<String> {
    archive
        .file_names()
        .map(|name| name.unwrap().into_owned())
        .collect()
}

fn read_all(archive: &mut ZipArchive<Cursor<&Vec<u8>>>) -> Vec<(String, Vec<u8>)> {
    let mut out = Vec::new();
    for index in 0..archive.len() {
        let mut file = archive.by_index(index).unwrap();
        let name = file.name().unwrap().to_owned();
        let mut bytes = Vec::new();
        file.read_to_end(&mut bytes).unwrap();
        out.push((name, bytes));
    }
    out
}

/// A reader that counts every byte handed to callers, like the storage backend would see.
struct CountingCursor<'a> {
    inner: Cursor<&'a [u8]>,
    bytes_read: u64,
}

impl Read for CountingCursor<'_> {
    fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
        let n = self.inner.read(buf)?;
        self.bytes_read += n as u64;
        Ok(n)
    }
}

impl Seek for CountingCursor<'_> {
    fn seek(&mut self, pos: SeekFrom) -> std::io::Result<u64> {
        self.inner.seek(pos)
    }
}

thread_local! {
    static ALLOCATED: Cell<u64> = const { Cell::new(0) };
}

struct CountingAlloc;

unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let _ = ALLOCATED.try_with(|a| a.set(a.get() + layout.size() as u64));
        unsafe { System.alloc(layout) }
    }

    unsafe fn alloc_zeroed(&self, layout: Layout) -> *mut u8 {
        let _ = ALLOCATED.try_with(|a| a.set(a.get() + layout.size() as u64));
        unsafe { System.alloc_zeroed(layout) }
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        unsafe { System.dealloc(ptr, layout) }
    }

    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        let _ = ALLOCATED.try_with(|a| a.set(a.get() + new_size as u64));
        unsafe { System.realloc(ptr, layout, new_size) }
    }
}

#[global_allocator]
static GLOBAL: CountingAlloc = CountingAlloc;

fn allocated_during<R>(f: impl FnOnce() -> R) -> (R, u64) {
    let before = ALLOCATED.with(Cell::get);
    let result = f();
    let after = ALLOCATED.with(Cell::get);
    (result, after - before)
}

/// The resource targets treat any file under 64 KiB as 64 KiB.
fn accounting_size(file_len: usize) -> u64 {
    file_len.max(1 << 16) as u64
}

#[test]
fn truncated_eocd_comment_opens_with_on_disk_comment() {
    let original = reference_archive(b"a perfectly normal comment");
    let mut data = original.clone();

    // Declare far more comment bytes than the file actually has, without changing any other byte.
    let remaining = data.len() - eocd_offset(&data) - 22;
    patch_comment_length(&mut data, (remaining + 500) as u16);

    let archive = ZipArchive::new(Cursor::new(&data)).expect("truncated comment must open");
    assert_eq!(entry_names(&archive), ["a.txt", "dir/b.txt"]);
    let mut archive = ZipArchive::new(Cursor::new(&data)).unwrap();
    assert_eq!(
        read_all(&mut archive),
        [
            ("a.txt".to_string(), b"alpha contents".to_vec()),
            ("dir/b.txt".to_string(), b"beta contents".to_vec()),
        ]
    );
    // The comment is exactly the bytes physically present after the fixed EOCD record.
    let eocd = eocd_offset(&data);
    assert_eq!(archive.comment(), &data[eocd + 22..]);
    assert_eq!(archive.comment().len(), remaining);
}

#[test]
fn truncated_comment_with_partial_tail_keeps_existing_bytes() {
    let mut data = reference_archive(b"short comment");
    let eocd = eocd_offset(&data);
    // Keep only three of the declared comment bytes.
    data.truncate(eocd + 22 + 3);
    patch_comment_length(&mut data, 4000);

    let archive = ZipArchive::new(Cursor::new(&data)).expect("truncated tail must open");
    assert_eq!(entry_names(&archive), ["a.txt", "dir/b.txt"]);
    assert_eq!(archive.comment(), b"sho");
}

#[test]
fn truncated_comment_on_prefixed_archive_opens() {
    let prefix = b"#!/bin/sh\necho self-extract\n";
    let mut data = prefix.to_vec();
    data.extend_from_slice(&reference_archive(b"archive comment"));
    let eocd = eocd_offset(&data);
    let remaining = data.len() - eocd - 22;
    patch_comment_length(&mut data, (remaining + 10_000) as u16);

    let mut archive = ZipArchive::new(Cursor::new(&data)).expect("prefixed archive must open");
    assert_eq!(archive.offset(), prefix.len() as u64);
    assert_eq!(entry_names(&archive), ["a.txt", "dir/b.txt"]);
    assert_eq!(
        read_all(&mut archive),
        [
            ("a.txt".to_string(), b"alpha contents".to_vec()),
            ("dir/b.txt".to_string(), b"beta contents".to_vec()),
        ]
    );
    assert_eq!(archive.comment(), &data[eocd + 22..]);
}

#[test]
fn truncated_comment_is_seen_by_zip_iterable_too() {
    let mut data = reference_archive(b"iterable comment");
    let remaining = data.len() - eocd_offset(&data) - 22;
    patch_comment_length(&mut data, (remaining + 200) as u16);

    let mut iterable = ZipIterable::try_new(Cursor::new(&data), Config::default()).unwrap();
    let names: Vec<String> = iterable
        .files()
        .unwrap()
        .map(|entry| entry.unwrap().name().unwrap().to_owned())
        .collect();
    assert_eq!(names, ["a.txt", "dir/b.txt"]);
}

#[test]
fn truncated_comment_archive_stays_appendable() {
    let mut data = reference_archive(b"append me");
    let remaining = data.len() - eocd_offset(&data) - 22;
    patch_comment_length(&mut data, (remaining + 50) as u16);

    // Reopening for append must keep the on-disk comment rather than the inflated length.
    let mut writer = ZipWriter::new_append(Cursor::new(data)).expect("append must open");
    assert_eq!(writer.get_raw_comment(), b"append me");
    writer
        .start_file("c.txt", SimpleFileOptions::default())
        .unwrap();
    writer.write_all(b"third").unwrap();
    let out = writer.finish().unwrap().into_inner();

    let mut archive = ZipArchive::new(Cursor::new(&out)).unwrap();
    assert_eq!(entry_names(&archive), ["a.txt", "dir/b.txt", "c.txt"]);
    assert_eq!(archive.comment(), b"append me");
}

#[test]
fn opening_a_truncated_comment_archive_reads_bounded_bytes() {
    // A long real comment containing many stray EOCD signatures, then an inflated length field:
    // rejected candidates used to re-read their comment each, amplifying storage traffic.
    let mut comment = Vec::new();
    while comment.len() < 60_000 {
        comment.extend_from_slice(EOCD_SIG);
        comment.extend_from_slice(b"garbage padding to vary the offsets........");
    }
    let mut data = reference_archive(&comment);
    let eocd = eocd_offset(&data);
    let remaining = data.len() - eocd - 22;
    patch_comment_length(&mut data, u16::MAX);
    assert!(remaining < usize::from(u16::MAX));

    let mut reader = CountingCursor {
        inner: Cursor::new(&data[..]),
        bytes_read: 0,
    };
    let mut archive = ZipArchive::new(&mut reader).expect("archive opens");
    for index in 0..archive.len() {
        std::io::copy(&mut archive.by_index(index).unwrap(), &mut std::io::sink()).unwrap();
    }
    let limit = 6 * accounting_size(data.len());
    assert!(
        reader.bytes_read <= limit,
        "read {} bytes from a {}-byte file (limit {limit})",
        reader.bytes_read,
        data.len()
    );
    assert_eq!(archive.comment().len(), remaining);
}

#[test]
fn truncated_comment_archive_allocates_bounded_memory() {
    let mut comment = Vec::new();
    while comment.len() < 60_000 {
        comment.extend_from_slice(EOCD_SIG);
        comment.extend_from_slice(b"more random-looking comment bytes to fill the region....");
    }
    let mut data = reference_archive(&comment);
    let eocd = eocd_offset(&data);
    let remaining = data.len() - eocd - 22;
    patch_comment_length(&mut data, u16::MAX);

    let (result, allocated) = allocated_during(|| {
        let mut archive = ZipArchive::new(Cursor::new(&data))?;
        for index in 0..archive.len() {
            let mut file = archive.by_index(index)?;
            std::io::copy(&mut file, &mut std::io::sink())?;
        }
        Ok::<_, zip::result::ZipError>(archive.comment().len())
    });
    let comment_len = result.unwrap();
    assert_eq!(comment_len, remaining);
    let limit = 12 * accounting_size(data.len());
    assert!(
        allocated <= limit,
        "allocated {allocated} bytes opening a {}-byte file (limit {limit})",
        data.len()
    );
}

/// Build the self-extractor-style hostile footer: a prepended stub, an EOCD whose entry count and
/// directory size are inflated past the file, and a comment region full of stray EOCD signatures.
fn hostile_prefixed_archive(comment_len: usize) -> Vec<u8> {
    let mut data = b"MZ stub of a self-extracting executable\n".to_vec();
    data.extend_from_slice(&reference_archive(b""));
    let eocd = eocd_offset(&data);

    // Inflate the entry counts and directory size without touching the (single) real CDFH.
    data[eocd + 8..eocd + 10].copy_from_slice(&0xffffu16.to_le_bytes());
    data[eocd + 10..eocd + 12].copy_from_slice(&0xffffu16.to_le_bytes());
    data[eocd + 12..eocd + 16].copy_from_slice(&0xffff_ffffu32.to_le_bytes());
    data[eocd + 20..eocd + 22].copy_from_slice(&(comment_len as u16).to_le_bytes());
    data.extend(std::iter::repeat_n(0xAB, comment_len));
    // Sprinkle EOCD signatures through the comment so it produces many fallback candidates.
    let mut pos = eocd + 22 + 7;
    while pos + 4 <= data.len() {
        data[pos..pos + 4].copy_from_slice(&EOCD_SIG);
        pos += 37;
    }
    data
}

#[test]
fn hostile_prefixed_archive_fails_without_amplitudes() {
    let data = hostile_prefixed_archive(60_000);
    assert!(data.len() < 140_000);

    let (result, allocated) = allocated_during(|| ZipArchive::new(Cursor::new(&data)));
    // The inflated counts cannot describe a real directory: it must error, never panic or hang,
    // and the error is one of the two supported archive error variants.
    let err = result.expect_err("hostile archive must be rejected");
    assert!(
        matches!(
            err,
            zip::result::ZipError::InvalidArchive(_)
                | zip::result::ZipError::UnsupportedArchive(_)
        ),
        "unexpected error variant: {err:?}"
    );

    let limit = 12 * accounting_size(data.len());
    assert!(
        allocated <= limit,
        "allocated {allocated} bytes opening a {}-byte hostile file (limit {limit})",
        data.len()
    );

    let mut reader = CountingCursor {
        inner: Cursor::new(&data[..]),
        bytes_read: 0,
    };
    assert!(ZipArchive::new(&mut reader).is_err());
    let read_limit = 6 * accounting_size(data.len());
    assert!(
        reader.bytes_read <= read_limit,
        "read {} bytes from a {}-byte hostile file (limit {read_limit})",
        reader.bytes_read,
        data.len()
    );
}

#[test]
fn multidisk_record_is_rejected_before_any_comment_read() {
    // A prefix plus a multi-disk EOCD with an inflated comment length: the multi-disk rejection
    // must win, and no comment-sized allocation may occur along the way.
    let mut data = b"stub\n".to_vec();
    data.extend_from_slice(&reference_archive(b""));
    let eocd = eocd_offset(&data);
    data[eocd + 4..eocd + 6].copy_from_slice(&1u16.to_le_bytes()); // disk number
    data[eocd + 6..eocd + 8].copy_from_slice(&1u16.to_le_bytes()); // disk with central directory
    data[eocd + 8..eocd + 10].copy_from_slice(&1u16.to_le_bytes()); // files on this disk
    data[eocd + 20..eocd + 22].copy_from_slice(&u16::MAX.to_le_bytes()); // comment length

    let (result, allocated) = allocated_during(|| ZipArchive::new(Cursor::new(&data)));
    let err = result.expect_err("multi-disk archive must be rejected");
    assert!(matches!(
        err,
        zip::result::ZipError::InvalidArchive(_) | zip::result::ZipError::UnsupportedArchive(_)
    ));
    assert!(
        allocated <= 12 * accounting_size(data.len()),
        "allocated {allocated} for a {}-byte file",
        data.len()
    );
}

#[test]
fn empty_archive_with_truncated_comment_opens() {
    let mut data = Vec::new();
    let mut writer = ZipWriter::new(Cursor::new(&mut data));
    writer.set_raw_comment(b"empty archive comment".to_vec().into_boxed_slice()).unwrap();
    writer.finish().unwrap();
    let eocd = eocd_offset(&data);
    let remaining = data.len() - eocd - 22;
    patch_comment_length(&mut data, (remaining + 999) as u16);

    let archive = ZipArchive::new(Cursor::new(&data)).expect("empty archive opens");
    assert!(archive.is_empty());
    assert_eq!(archive.comment(), &data[eocd + 22..]);
}

#[test]
fn valid_archive_results_are_unchanged_with_normal_comment() {
    // Guard against regressions in the ordinary path.
    let data = reference_archive(b"ordinary comment");
    let archive = ZipArchive::new(Cursor::new(&data)).unwrap();
    assert_eq!(archive.comment(), b"ordinary comment");
    assert_eq!(entry_names(&archive), ["a.txt", "dir/b.txt"]);
    let mut archive = ZipArchive::new(Cursor::new(&data)).unwrap();
    assert_eq!(
        read_all(&mut archive),
        [
            ("a.txt".to_string(), b"alpha contents".to_vec()),
            ("dir/b.txt".to_string(), b"beta contents".to_vec()),
        ]
    );
}

#[test]
fn magic_constant_matches_record_layout() {
    // Sanity check the offsets patched by these tests.
    assert_eq!(
        Magic::CENTRAL_DIRECTORY_END_SIGNATURE.to_le_bytes(),
        EOCD_SIG
    );
}
