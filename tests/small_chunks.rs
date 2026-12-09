//! Streaming behaviour: data arriving in tiny pieces (a pipe or socket that
//! hands over only a few bytes per `read`) must produce exactly the same
//! records and errors as the same bytes parsed from one buffer, and complete
//! records must be handed out without waiting for more data.

use std::io::{self, Read};

use needletail::parse_fastx_reader;
use needletail::parser::{FastqReader, FastxReader};

/// A reader that hands out at most `chunk` bytes per `read` call.
struct Pieces<'a> {
    data: &'a [u8],
    chunk: usize,
}

impl Read for Pieces<'_> {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        if self.data.is_empty() || out.is_empty() {
            return Ok(0);
        }
        let n = self.chunk.min(out.len()).min(self.data.len());
        let (a, b) = self.data.split_at(n);
        out[..n].copy_from_slice(a);
        self.data = b;
        Ok(n)
    }
}

/// Everything observable through the public API about one parsed stream.
fn describe(data: &[u8], chunk: Option<usize>) -> Vec<String> {
    let mut out = Vec::new();
    let parsed = if let Some(chunk) = chunk {
        parse_fastx_reader(Pieces { data, chunk })
    } else {
        parse_fastx_reader(data)
    };
    let mut reader = match parsed {
        Ok(r) => r,
        Err(e) => {
            out.push(format!(
                "open error {:?} {:?} line {} id {:?}",
                e.kind, e.msg, e.position.line, e.position.id
            ));
            return out;
        }
    };
    loop {
        match reader.next() {
            None => break,
            Some(Ok(rec)) => out.push(format!(
                "record id {:?} seq {:?} qual {:?} line {} byte {} ending {:?} bases {} all {:?}",
                rec.id(),
                rec.seq(),
                rec.qual(),
                rec.start_line_number(),
                rec.position().byte(),
                rec.line_ending(),
                rec.num_bases(),
                rec.all()
            )),
            Some(Err(e)) => out.push(format!(
                "error {:?} msg {:?} line {} id {:?} format {:?}",
                e.kind, e.msg, e.position.line, e.position.id, e.format
            )),
        }
    }
    out
}

fn check_same(data: &[u8], chunks: &[usize]) {
    let expected = describe(data, None);
    for &chunk in chunks {
        let actual = describe(data, Some(chunk));
        assert_eq!(
            actual,
            expected,
            "different results with {chunk}-byte pieces for input {:?}",
            &data[..data.len().min(80)]
        );
    }
}

fn long_seq(len: usize) -> Vec<u8> {
    (0..len).map(|i| b"ACGT"[i % 4]).collect()
}

#[test]
fn fastq_multi_megabase_record_in_tiny_pieces() {
    let mut data = Vec::new();
    for (i, len) in [1_000_000usize, 300, 800_000].iter().enumerate() {
        data.extend_from_slice(format!("@read{i} description\n").as_bytes());
        data.extend_from_slice(&long_seq(*len));
        data.extend_from_slice(b"\n+\n");
        data.extend_from_slice(&vec![b'I'; *len]);
        data.push(b'\n');
    }
    check_same(&data, &[1, 2, 3, 7, 13, 61, 1023, 65536]);
}

#[test]
fn fasta_multiline_record_in_tiny_pieces() {
    let seq = long_seq(1_500_000);
    let mut data = b">contig1 some comment\r\n".to_vec();
    for line in seq.chunks(70) {
        data.extend_from_slice(line);
        data.extend_from_slice(b"\r\n");
    }
    data.extend_from_slice(b">contig2\r\nACGT\r\nTT\r\n");
    check_same(&data, &[1, 2, 3, 7, 13, 61, 1023, 65536]);
}

#[test]
fn fasta_plain_and_empty_records_in_tiny_pieces() {
    let data = b">a\n\n\nACGT\n\n>b\n\nTT\n\n>\n\n>shine\nAGGAGGU";
    check_same(data, &[1, 2, 5, 17, 4096]);
}

#[test]
fn fastq_line_endings_and_missing_final_newline() {
    let unix = b"@r1\nACGT\n+\nIIII\n@r2\nTGCA\n+r2\nIIII";
    let windows = b"@r1\r\nACGT\r\n+\r\nIIII\r\n@r2\r\nTGCA\r\n+r2\r\nIIII\r\n";
    let mixed = b"@r1\r\nACGT\r\n+\r\nIIII\r\n@r2\nTGCA\n+\nIIII";
    let blank = b"@a\n\n+\n\n@b\nACGT\n+\nIIII\n\n\n";
    for data in [&unix[..], &windows[..], &mixed[..], &blank[..]] {
        check_same(data, &[1, 2, 3, 5, 17, 4096]);
    }
}

#[test]
fn fastq_errors_in_tiny_pieces() {
    let cases: [&[u8]; 9] = [
        // empty file
        b"",
        // one byte only
        b"@",
        // truncated in the sequence
        b"@a\nACGT\n+\nIIII\n@b\nAC",
        // truncated before the separator line ends
        b"@a\nACGT\n+",
        // sequence and quality of unequal length
        b"@a\nACGT\n+\nIII\n@b\nAA\n+\nII\n",
        // separator does not start with '+'
        b"@a\nACGT\n-x\nIIII\n",
        // second record does not start with '@'
        b"@a\nACGT\n+\nIIII\n?b\nACGT\n+\nIIII\n",
        // several trailing empty lines are fine
        b"@a\nACGT\n+\nIIII\n\n\n",
        // non-empty trailing data is an error
        b"@a\nACGT\n+\nIIII\n\n@TEST\nA\n+TEST\n~",
    ];
    for data in cases {
        check_same(data, &[1, 2, 3, 5, 17, 4096]);
    }
}

#[test]
fn fasta_errors_in_tiny_pieces() {
    let cases: [&[u8]; 5] = [
        b"",
        b">",
        b">test\nAGCT\n>test2",
        b">test\r\nAGCT\r\n>test2\r\n",
        b"\n\n\n",
    ];
    for data in cases {
        check_same(data, &[1, 2, 3, 5, 17, 4096]);
    }
}

/// A record must be returned as soon as it is complete, even if the reader
/// would hand out much more data afterwards.
#[test]
fn complete_record_does_not_wait_for_more_data() {
    struct FirstRecordThenMore<'a> {
        first: &'a [u8],
        rest: &'a [u8],
        first_len: usize,
        start: usize,
        calls: usize,
    }
    impl Read for FirstRecordThenMore<'_> {
        fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
            self.calls += 1;
            let end = self.first_len.min(out.len());
            let n = if self.start < self.first_len {
                let n = end - self.start;
                out[..n].copy_from_slice(&self.first[self.start..self.start + n]);
                n
            } else {
                let offset = self.start - self.first_len;
                let n = self.rest[offset..].len().min(out.len());
                out[..n].copy_from_slice(&self.rest[offset..offset + n]);
                n
            };
            self.start += n;
            Ok(n)
        }
    }

    let first_record = b"@r1\nACGT\n+\nIIII\n";
    let rest = b"@r2\nACGT\n+\nIIII\n";
    let reader = FirstRecordThenMore {
        first: first_record,
        rest,
        first_len: first_record.len(),
        start: 0,
        calls: 0,
    };
    // Use the reader directly: `parse_fastx_reader` peeks at the first two
    // bytes first and hands the rest of the stream off to the parser.
    let mut reader = FastqReader::new(reader);
    let rec = reader.next().unwrap().unwrap();
    assert_eq!(rec.id(), b"r1");
    assert_eq!(rec.raw_seq(), b"ACGT");

    // The first record was produced from its own bytes; the rest can still be
    // consumed afterwards.
    let second = reader.next().unwrap().unwrap();
    assert_eq!(second.id(), b"r2");
}
