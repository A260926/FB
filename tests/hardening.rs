//! Regression tests for the hardened ProfileBundle reader.
//!
//! These exercise the public `yasna` API only and mirror the ingest-service
//! schema from `examples/berscan.rs`.

use std::sync::mpsc;
use std::time::Duration;

use yasna::models::TaggedDerValue;
use yasna::{ASN1ErrorKind, ASN1Result, BERMode, BERReader, Tag};

#[derive(Debug)]
#[allow(dead_code)]
struct ProfileNode {
    name: Vec<u8>,
    children: Vec<ProfileNode>,
    value: Option<Vec<u8>>,
    ext: Option<TaggedDerValue>,
}

#[derive(Debug)]
#[allow(dead_code)]
struct ProfileBundle {
    version: i64,
    root: ProfileNode,
    attachments: Vec<Vec<u8>>,
}

fn read_node(reader: BERReader) -> ASN1Result<ProfileNode> {
    reader.read_set(|set| {
        let name = set
            .next(&[Tag::context(0)])?
            .read_tagged_implicit(Tag::context(0), |r| r.read_bytes())?;
        let children = set
            .read_optional(&[Tag::context(1)], |r| {
                r.read_tagged_implicit(Tag::context(1), |r| r.collect_sequence_of(read_node))
            })?
            .unwrap_or_default();
        let value = set.read_optional(&[Tag::context(2)], |r| {
            r.read_tagged_implicit(Tag::context(2), |r| r.read_bytes())
        })?;
        let ext = set.read_optional(&[Tag::context(3)], |r| r.read_tagged_der())?;
        Ok(ProfileNode { name, children, value, ext })
    })
}

fn read_bundle(data: &[u8], mode: BERMode) -> ASN1Result<ProfileBundle> {
    yasna::parse_ber_general(data, mode, |reader| {
        reader.read_sequence(|seq| {
            let version = seq.next().read_i64()?;
            let root = read_node(seq.next())?;
            let attachments = seq.next().collect_sequence_of(|r| r.read_der())?;
            Ok(ProfileBundle { version, root, attachments })
        })
    })
}

fn count_nodes(n: &ProfileNode) -> usize {
    1 + n.children.iter().map(count_nodes).sum::<usize>()
}

fn max_depth(n: &ProfileNode, d: usize) -> usize {
    n.children.iter().map(|c| max_depth(c, d + 1)).max().unwrap_or(d)
}

/// Runs `f` on a worker thread with an explicit 1 MiB stack, mirroring the
/// ingest worker described in the incident report.
fn run_on_small_stack<T: Send + 'static>(
    f: impl FnOnce() -> T + Send + 'static,
) -> T {
    let (tx, rx) = mpsc::channel();
    std::thread::Builder::new()
        .name("hardening-test-worker".into())
        .stack_size(1 << 20)
        .spawn(move || {
            let _ = tx.send(f());
        })
        .unwrap();
    rx.recv_timeout(Duration::from_secs(60)).expect("worker did not finish")
}

fn hex_decode(s: &str) -> Vec<u8> {
    (0..s.len() / 2)
        .map(|i| u8::from_str_radix(&s[i * 2..i * 2 + 2], 16).unwrap())
        .collect()
}

#[test]
fn truncated_prefixes_of_indefinite_set_are_eof() {
    // A valid indefinite-length BER SET with one [0] member and EOC.
    let full = hex_decode("31808001780000");
    assert_eq!(full.len(), 7);
    // Every strict prefix must be Eof (or the full record Ok), never Invalid.
    for n in 0..full.len() {
        let err = yasna::parse_ber(&full[..n], |r| {
            r.read_set(|set| {
                let name = set
                    .next(&[Tag::context(0)])?
                    .read_tagged_implicit(Tag::context(0), |r| r.read_bytes())?;
                assert_eq!(name, b"x");
                Ok(())
            })
        })
        .unwrap_err();
        assert_eq!(
            err.kind(),
            ASN1ErrorKind::Eof,
            "prefix n={} of {:?} gave {:?}",
            n,
            &full[..n],
            err.kind()
        );
    }
    let parsed = yasna::parse_ber(&full, |r| {
        r.read_set(|set| {
            set.next(&[Tag::context(0)])?
                .read_tagged_implicit(Tag::context(0), |r| r.read_bytes())
        })
    })
    .unwrap();
    assert_eq!(parsed, b"x");
}

#[test]
fn all_prefixes_of_valid_profile_bundles_are_eof() {
    // Build a valid BER ProfileBundle with an indefinite outer SEQUENCE and
    // an indefinite node chain (well within the nesting limit), then sweep
    // every prefix through the service schema.
    let levels = 12usize;
    let mut chain = Vec::new();
    for _ in 0..levels {
        chain.extend_from_slice(&[0x31, 0x80]); // node SET, indefinite
        chain.extend_from_slice(&[0x80, 0x01, b'y']); // name [0] = "y"
        chain.extend_from_slice(&[0xA1, 0x80]); // children [1], indefinite
    }
    for _ in 0..levels * 2 {
        chain.extend_from_slice(&[0x00, 0x00]); // close A1 and SET EOCs
    }
    let mut seq_content = Vec::new();
    seq_content.extend_from_slice(&[0x02, 0x01, 0x07]); // version
    seq_content.extend_from_slice(&chain);
    seq_content.extend_from_slice(&[0x30, 0x00]); // empty attachments SEQUENCE
    let mut data = vec![0x30, 0x80]; // outer Bundle SEQUENCE, indefinite
    data.extend_from_slice(&seq_content);
    data.extend_from_slice(&[0x00, 0x00]); // outer EOC

    let bundle = read_bundle(&data, BERMode::Ber).unwrap();
    assert_eq!(count_nodes(&bundle.root), levels);
    assert_eq!(max_depth(&bundle.root, 1), levels);

    for n in 0..data.len() - 1 {
        let err = read_bundle(&data[..n], BERMode::Ber).unwrap_err();
        assert_eq!(
            err.kind(),
            ASN1ErrorKind::Eof,
            "prefix n={} gave {:?}",
            n,
            err.kind()
        );
    }
}

#[test]
fn length_field_beyond_representable_range_is_integer_overflow() {
    // upload-7731 shape: indefinite SET scanning an OCTET STRING whose
    // long-form length encodes 0xFFFFFFFFFFFFFFF4; unchecked arithmetic used
    // to wrap and send the scanner into an infinite loop.
    let data = hex_decode("31800488fffffffffffffff4");
    let err = yasna::parse_ber(&data, |r| r.read_set(|_set| Ok(()))).unwrap_err();
    assert_eq!(err.kind(), ASN1ErrorKind::IntegerOverflow);

    // Nine length octets overflow usize accumulation on every pointer width.
    let data = hex_decode("3089ffffffffffffffff01");
    let err = yasna::parse_ber(&data, |r| r.read_sequence(|_seq| Ok(()))).unwrap_err();
    assert_eq!(err.kind(), ASN1ErrorKind::IntegerOverflow);
}

#[test]
fn giant_length_span_within_buffer_coordinates_is_overflow() {
    // The exact incident sample must be rejected immediately, classified as
    // IntegerOverflow, and must not spin.
    let path = format!("{}/examples/samples/upload-7731.ber", env!("CARGO_MANIFEST_DIR"));
    let data = std::fs::read(&path).expect("sample present");
    let err = read_bundle(&data, BERMode::Ber).unwrap_err();
    assert_eq!(err.kind(), ASN1ErrorKind::IntegerOverflow);
}

#[test]
fn deeply_nested_profile_chain_reports_stack_overflow_without_crashing() {
    let levels = 40_000usize;
    let data = run_on_small_stack(move || {
        // Mirror examples/samples/upload-8120.ber: 40k indefinite node levels.
        let mut body = Vec::new();
        for _ in 0..levels {
            body.extend_from_slice(&[0x31, 0x80]);
            body.extend_from_slice(&[0x80, 0x01, 0x78]);
            body.extend_from_slice(&[0xA1, 0x80]);
        }
        for _ in 0..levels * 2 {
            body.extend_from_slice(&[0x00, 0x00]);
        }
        let mut seq_content = Vec::new();
        seq_content.extend_from_slice(&[0x02, 0x01, 0x08]);
        seq_content.extend_from_slice(&body);
        seq_content.extend_from_slice(&[0x30, 0x00]);
        let mut out = vec![0x30];
        let mut len = seq_content.len();
        let mut tmp = Vec::new();
        while len > 0 {
            tmp.push((len & 0xff) as u8);
            len >>= 8;
        }
        tmp.reverse();
        out.push(0x80 | tmp.len() as u8);
        out.extend_from_slice(&tmp);
        out.extend_from_slice(&seq_content);
        out
    });
    let kind = run_on_small_stack(move || {
        read_bundle(&data, BERMode::Ber).map(|_| ()).map_err(|e| e.kind())
    });
    assert_eq!(kind, Err(ASN1ErrorKind::StackOverflow));
}

#[test]
fn deeply_nested_definite_sequences_report_stack_overflow() {
    let kind = run_on_small_stack(|| {
        let levels = 5_000usize;
        let mut inner = vec![0x02u8, 0x01, 0x01];
        for _ in 0..levels {
            let mut s = vec![0x30];
            let len = inner.len();
            if len < 128 {
                s.push(len as u8);
            } else {
                let mut tmp = Vec::new();
                let mut l = len;
                while l > 0 {
                    tmp.push((l & 0xff) as u8);
                    l >>= 8;
                }
                tmp.reverse();
                s.push(0x80 | tmp.len() as u8);
                s.extend_from_slice(&tmp);
            }
            s.extend_from_slice(&inner);
            inner = s;
        }
        let data = inner;
        yasna::parse_der(&data, |reader| {
            fn rec(reader: BERReader) -> ASN1Result<()> {
                reader.read_sequence(|seq| {
                    let r = seq.next();
                    if r.lookahead_tag()? == yasna::tags::TAG_SEQUENCE {
                        r.read_sequence(|s| rec(s.next()))
                    } else {
                        r.read_i64()?;
                        Ok(())
                    }
                })
            }
            rec(reader)
        })
        .map_err(|e| e.kind())
    });
    assert_eq!(kind, Err(ASN1ErrorKind::StackOverflow));
}

#[test]
fn many_duplicate_set_tags_are_rejected_as_invalid_quickly() {
    // 20k identical [0] members in a DER SET: the pre-fix ordering check was
    // quadratic over growing prefix slices; now the adjacent equal encodings
    // are rejected in linear time.
    let n = 20_000usize;
    let mut content = Vec::with_capacity(n * 3);
    for _ in 0..n {
        content.extend_from_slice(&[0x80, 0x01, 0x78]);
    }
    let mut data = vec![0x31];
    data.push(0x82);
    data.extend_from_slice(&(content.len() as u16).to_be_bytes());
    data.extend_from_slice(&content);

    let started = std::time::Instant::now();
    let err = yasna::parse_der(&data, |r| r.read_set(|_set| Ok(()))).unwrap_err();
    assert_eq!(err.kind(), ASN1ErrorKind::Invalid);
    assert!(started.elapsed() < Duration::from_secs(5));
}

#[test]
fn shipped_sample_corpus_has_expected_outcomes() {
    let dir = format!("{}/examples/samples", env!("CARGO_MANIFEST_DIR"));
    let check = |file: &str, mode: BERMode| {
        let data = std::fs::read(format!("{}/{}", dir, file)).unwrap();
        (file.to_string(), read_bundle(&data, mode).map(|b| (count_nodes(&b.root), max_depth(&b.root, 1), b.attachments.len())).map_err(|e| e.kind()))
    };

    assert_eq!(check("fleet-north.ber", BERMode::Ber),
        ("fleet-north.ber".into(), Ok((1501, 30, 3))));
    assert_eq!(check("site-17.ber", BERMode::Ber),
        ("site-17.ber".into(), Ok((41, 21, 4))));
    assert_eq!(check("fleet-south.der", BERMode::Der),
        ("fleet-south.der".into(), Ok((801, 30, 4))));
    assert_eq!(check("upload-7731.ber", BERMode::Ber),
        ("upload-7731.ber".into(), Err(ASN1ErrorKind::IntegerOverflow)));
    assert_eq!(check("upload-8120.ber", BERMode::Ber),
        ("upload-8120.ber".into(), Err(ASN1ErrorKind::StackOverflow)));
}

#[test]
fn valid_nested_records_within_limit_still_parse_field_for_field() {
    // Regression for the SET materialization depth propagation: a ProfileNode
    // chain of 40 levels (within the reader's 100-frame budget) must parse and
    // preserve every name.
    let levels = 40usize;

    // Build recursively from the deepest node.
    fn build_node(i: usize, total: usize) -> Vec<u8> {
        let name = format!("n{:04}", i);
        let nb = name.as_bytes();
        let mut content = Vec::new();
        content.push(0x80);
        content.push(nb.len() as u8);
        content.extend_from_slice(nb);
        if i + 1 < total {
            let child = build_node(i + 1, total);
            content.push(0xA1);
            encode_len(&mut content, child.len());
            content.extend_from_slice(&child);
        } else {
            content.extend_from_slice(&[0xA1, 0x00]);
        }
        let mut out = vec![0x31];
        encode_len(&mut out, content.len());
        out.extend_from_slice(&content);
        out
    }
    fn encode_len(out: &mut Vec<u8>, len: usize) {
        if len < 128 {
            out.push(len as u8);
        } else {
            let mut tmp = Vec::new();
            let mut l = len;
            while l > 0 {
                tmp.push((l & 0xff) as u8);
                l >>= 8;
            }
            tmp.reverse();
            out.push(0x80 | tmp.len() as u8);
            out.extend_from_slice(&tmp);
        }
    }
    let root = build_node(0, levels);
    let mut seq_content = vec![0x02, 0x01, 1u8];
    seq_content.extend_from_slice(&root);
    seq_content.extend_from_slice(&[0x30, 0x00]);
    let mut data = vec![0x30];
    encode_len(&mut data, seq_content.len());
    data.extend_from_slice(&seq_content);

    let bundle = read_bundle(&data, BERMode::Der).unwrap();
    assert_eq!(count_nodes(&bundle.root), levels);
    assert_eq!(max_depth(&bundle.root, 1), levels);
    // Walk the parsed tree and check names in order.
    fn names(n: &ProfileNode, out: &mut Vec<Vec<u8>>) {
        out.push(n.name.clone());
        for c in &n.children {
            names(c, out);
        }
    }
    let mut got = Vec::new();
    names(&bundle.root, &mut got);
    let want: Vec<Vec<u8>> = (0..levels).map(|i| format!("n{:04}", i).into_bytes()).collect();
    assert_eq!(got, want);
}
