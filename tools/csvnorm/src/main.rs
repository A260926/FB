//! Re-emits a CSV stream read from stdin in canonical form on stdout.
//!
//! ```text
//! csvnorm [--stream] [--chunks SEED] [-d DELIM] < input.csv > output.csv
//! ```
//!
//! `--chunks SEED` makes stdin hand out pieces of 1 to 64 bytes, using SEED to
//! pick the sizes, which is handy to reproduce what happens behind a socket.

use std::io::{self, Read};
use std::process::ExitCode;

struct Args {
    stream: bool,
    chunks: Option<u64>,
    delimiter: u8,
}

fn parse_args() -> Result<Args, String> {
    let mut args = Args {
        stream: false,
        chunks: None,
        delimiter: b',',
    };

    let mut it = std::env::args().skip(1);

    while let Some(arg) = it.next() {
        match arg.as_str() {
            "--stream" => args.stream = true,
            "--chunks" => {
                let v = it.next().ok_or("--chunks needs a value")?;
                args.chunks = Some(v.parse().map_err(|_| format!("bad seed: {}", v))?);
            }
            "-d" | "--delimiter" => {
                let v = it.next().ok_or("-d needs a value")?;
                if v.len() != 1 {
                    return Err(format!("delimiter must be a single byte: {:?}", v));
                }
                args.delimiter = v.as_bytes()[0];
            }
            "-h" | "--help" => {
                return Err("usage: csvnorm [--stream] [--chunks SEED] [-d DELIM] < in.csv".into())
            }
            other => return Err(format!("unknown argument: {}", other)),
        }
    }

    Ok(args)
}

/// Reader handing out small pieces of the inner reader, sizes driven by a
/// xorshift generator.
struct Pieces<R> {
    inner: R,
    state: u64,
}

impl<R: Read> Read for Pieces<R> {
    fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
        self.state ^= self.state << 13;
        self.state ^= self.state >> 7;
        self.state ^= self.state << 17;

        let want = 1 + (self.state % 64) as usize;
        let n = want.min(buf.len());

        self.inner.read(&mut buf[..n])
    }
}

fn input(args: &Args) -> Box<dyn Read> {
    let stdin = io::stdin().lock();

    match args.chunks {
        Some(seed) => Box::new(Pieces {
            inner: stdin,
            state: seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1,
        }),
        None => Box::new(stdin),
    }
}

fn run(args: Args) -> simd_csv::Result<()> {
    let stdout = io::stdout().lock();
    let mut writer = simd_csv::WriterBuilder::new()
        .delimiter(args.delimiter)
        .from_writer(stdout);

    let mut record = simd_csv::ByteRecord::new();

    if args.stream {
        let mut reader = simd_csv::ReaderBuilder::new()
            .delimiter(args.delimiter)
            .has_headers(false)
            .from_reader(input(&args));

        while reader.read_byte_record(&mut record)? {
            writer.write_byte_record(&record)?;
        }
    } else {
        let mut bytes = Vec::new();
        input(&args).read_to_end(&mut bytes)?;

        let mut reader = simd_csv::TotalReaderBuilder::new()
            .delimiter(args.delimiter)
            .has_headers(false)
            .from_bytes(&bytes);

        while reader.read_byte_record(&mut record) {
            writer.write_byte_record(&record)?;
        }
    }

    writer.flush()?;

    Ok(())
}

fn main() -> ExitCode {
    let args = match parse_args() {
        Ok(args) => args,
        Err(msg) => {
            eprintln!("{}", msg);
            return ExitCode::from(2);
        }
    };

    match run(args) {
        Ok(()) => ExitCode::SUCCESS,
        Err(err) => {
            eprintln!("csvnorm: {}", err);
            ExitCode::FAILURE
        }
    }
}
