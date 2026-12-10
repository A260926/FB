// Regression tests for parsing data that arrives in small pieces (pipes,
// sockets, slow decompressors): every record and every error must be identical
// to parsing the same bytes from one buffer, and a record must still be handed
// out as soon as it is complete rather than after a fixed amount of input.

use std::io::{self, Read};

use needletail::errors::ParseError;
use needletail::parser::{FastaReader, FastqReader, LineEnding, SequenceRecord};
use needletail::FastxReader;

/// A `Read` that hands out at most `chunk` bytes per call.
struct Pieces<'a> {
    data: &'a [u8],
    chunk: usize,
}

impl Read for Pieces<'_> {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        if self.data.is_empty() {
            return Ok(0);
        }
        let n = self.chunk.min(out.len()).min(self.data.len());
        out[..n].copy_from_slice(&self.data[..n]);
        self.data = &self.data[n..];
        Ok(n)
    }
}

#[derive(Debug, PartialEq, Eq, Clone)]
struct Record {
    id: Vec<u8>,
    seq: Vec<u8>,
    qual: Option<Vec<u8>>,
    all: Vec<u8>,
    num_bases: usize,
    line: u64,
    byte: u64,
    ending: LineEnding,
}

#[derive(Debug, PartialEq, Eq, Clone)]
enum Item {
    Record(Record),
    Error {
        kind: String,
        line: u64,
        id: Option<String>,
        msg: String,
    },
}

fn item(rec: Result<SequenceRecord, ParseError>) -> Item {
    match rec {
        Ok(rec) => Item::Record(Record {
            id: rec.id().to_vec(),
            seq: rec.seq().into_owned(),
            qual: rec.qual().map(|q| q.to_vec()),
            all: rec.all().to_vec(),
            num_bases: rec.num_bases(),
            line: rec.start_line_number(),
            byte: rec.position().byte(),
            ending: rec.line_ending(),
        }),
        Err(e) => Item::Error {
            kind: format!("{:?}", e.kind),
            line: e.position.line,
            id: e.position.id.clone(),
            msg: e.msg.clone(),
        },
    }
}

fn parse_fastq<R: Read + Send>(reader: R) -> Vec<Item> {
    let mut out = Vec::new();
    let mut reader = FastqReader::new(reader);
    while let Some(rec) = reader.next() {
        out.push(item(rec));
    }
    out
}

fn parse_fastq_with_capacity<R: Read + Send>(reader: R, capacity: usize) -> Vec<Item> {
    let mut out = Vec::new();
    let mut reader = FastqReader::with_capacity(reader, capacity);
    while let Some(rec) = reader.next() {
        out.push(item(rec));
    }
    out
}

fn parse_fasta<R: Read + Send>(reader: R) -> Vec<Item> {
    let mut out = Vec::new();
    let mut reader = FastaReader::new(reader);
    while let Some(rec) = reader.next() {
        out.push(item(rec));
    }
    out
}

fn parse_fasta_with_capacity<R: Read + Send>(reader: R, capacity: usize) -> Vec<Item> {
    let mut out = Vec::new();
    let mut reader = FastaReader::with_capacity(reader, capacity);
    while let Some(rec) = reader.next() {
        out.push(item(rec));
    }
    out
}

/// A single FASTQ record that is several times larger than the default buffer.
fn long_record() -> Vec<u8> {
    let mut data = Vec::new();
    data.extend_from_slice(b"@long\n");
    data.extend(std::iter::repeat(b'A').take(200_000));
    data.extend_from_slice(b"\n+\n");
    data.extend(std::iter::repeat(b'I').take(200_000));
    data.extend_from_slice(b"\n@short\nACGT\n+\nIIII\n");
    data
}

fn long_fasta() -> Vec<u8> {
    let mut data = Vec::new();
    data.extend_from_slice(b">contig0\n");
    for _ in 0..10_000 {
        data.extend_from_slice(b"ACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGTACGT\n");
    }
    data.extend_from_slice(b">contig1\nTTTT\n");
    data
}

fn assert_same_chunkings<'a>(data: &'a [u8], parse: fn(Pieces<'a>) -> Vec<Item>) {
    let expected = parse(Pieces {
        data,
        chunk: data.len().max(1),
    });
    for chunk in [1, 2, 3, 5, 17, 1024] {
        assert_eq!(
            expected,
            parse(Pieces { data, chunk }),
            "chunk size {chunk} for input {:?}",
            String::from_utf8_lossy(&data[..data.len().min(60)])
        );
    }
}

#[test]
fn fastq_chunked_matches_whole_buffer() {
    let long = long_record();
    let inputs: &[&[u8]] = &[
        // long single lines (the issue's main case) plus a few short records
        b"@read0\nAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n+\nIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII\n@read1\nACGT\n+\nIIII\n",
        // a line longer than the default 64 KiB buffer, so the record does not
        // fit until the buffer has grown at least a few times
        &long,
        // CRLF, comment on the separator line, empty records
        b"@a\r\nACGT\r\n+comment\r\nIIII\r\n@b\r\n\r\n+\r\n\r\n@c\r\nACGT\r\n+\r\nIIII\r\n",
        // trailing blank lines
        b"@a\nACGT\n+\nIIII\n\n\n",
        // missing final newline
        b"@a\nACGT\n+\nIIII",
        // truncated record
        b"@a\nACGT\n+\nIIII\n@b\nACGT\n+\nII",
        // bad separator
        b"@a\nACGT\n-\nIIII\n",
        // bad start byte after a complete record
        b"@a\nACGT\n+\nIIII\n?\nACGT\n+\nIIII\n",
        // unequal lengths
        b"@a\nACGT\n+\nIIIII\n",
        // empty file
        b"",
        // single byte: not even a full header
        b"@",
    ];
    for data in inputs {
        assert_same_chunkings(data, parse_fastq);
    }
}

#[test]
fn fasta_chunked_matches_whole_buffer() {
    let long = long_fasta();
    let inputs: &[&[u8]] = &[
        // multi-line sequence with a long line count
        b">contig0\nACGTACGTAC\nACGTACGTAC\nACGTACGTAC\nACGTACGTAC\n>contig1\nTTTT\n",
        // multi-line contig larger than the default buffer
        &long,
        // CRLF and blank line inside a record
        b">a\r\nACGT\r\nACGT\r\n\r\n>b\r\nCCCC\r\n",
        // empty id and empty sequence
        b">\n\n>shine\nAGGAGGU",
        // trailing blank lines
        b">a\nACGT\n\n\n",
        // missing final newline
        b">a\nACGT\nACGT",
        // an empty record at EOF
        b">a\nACGT\n>b",
        // empty file
        b"",
        // single byte: not even a full header
        b">",
    ];
    for data in inputs {
        assert_same_chunkings(data, parse_fasta);
    }
}

#[test]
fn tiny_capacity_chunked_matches_whole_buffer() {
    let fastq = b"@a\nACGT\n+\nIIII\n@b\nACGTA\n+comment\nIIIII\n";
    let fasta = b">a\nACGTACGT\nAC\n>b\nCCCC\n>c\n\n>d\nGG\nGG\nGG";
    for capacity in [3usize, 4, 5, 7, 16] {
        let expected = parse_fastq_with_capacity(&fastq[..], capacity);
        for chunk in [1usize, 2, 3, 5, 9] {
            assert_eq!(
                expected,
                parse_fastq_with_capacity(Pieces { data: fastq, chunk }, capacity),
                "fastq capacity {capacity}, chunk {chunk}"
            );
        }
        let expected = parse_fasta_with_capacity(&fasta[..], capacity);
        for chunk in [1usize, 2, 3, 5, 9] {
            assert_eq!(
                expected,
                parse_fasta_with_capacity(Pieces { data: fasta, chunk }, capacity),
                "fasta capacity {capacity}, chunk {chunk}"
            );
        }
    }
}

/// A parser must emit a record as soon as it is complete, even when the reader
/// is slow to deliver: hand over the first record only and fail the test if the
/// parser asks for more data before returning it.
#[test]
fn complete_record_is_returned_before_more_data_arrives() {
    struct Blocking<'a> {
        first: &'a [u8],
        delivered: bool,
    }

    impl Read for Blocking<'_> {
        fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
            if self.delivered {
                panic!("parser asked for more data although the record was complete");
            }
            self.delivered = true;
            let n = self.first.len().min(out.len());
            out[..n].copy_from_slice(&self.first[..n]);
            Ok(n)
        }
    }

    let complete = b">a\nACGT\n>b";
    let mut reader = FastaReader::new(Blocking {
        first: complete,
        delivered: false,
    });
    let rec = reader
        .next()
        .expect("a complete record")
        .expect("valid record");
    assert_eq!(rec.id(), b"a");
    assert_eq!(rec.raw_seq(), b"ACGT");

    let complete = b"@a\nACGT\n+\nIIII\n@b";
    let mut reader = FastqReader::new(Blocking {
        first: complete,
        delivered: false,
    });
    let rec = reader
        .next()
        .expect("a complete record")
        .expect("valid record");
    assert_eq!(rec.id(), b"a");
    assert_eq!(rec.raw_seq(), b"ACGT");
    assert_eq!(rec.qual(), Some(b"IIII".as_slice()));
}
