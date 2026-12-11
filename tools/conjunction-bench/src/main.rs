//! Rare text term AND'ed with filter terms that match almost every document.
//!
//! Usage: cargo run --release -- [num_docs]
//!
//! Builds a single-segment index, then runs the same kind of conjunction
//! (one rare body term + common filters) for rare terms placed at different
//! positions of the segment, and prints the median latency for each.

use std::time::{Duration, Instant};

use tantivy::collector::{Count, TopDocs};
use tantivy::query::{BooleanQuery, Occur, Query, TermQuery};
use tantivy::schema::{IndexRecordOption, Schema, STRING, TEXT};
use tantivy::{doc, Index, IndexWriter, TantivyDocument, Term};

const WORDS: [&str; 8] = [
    "alpha", "bravo", "charlie", "delta", "echo", "foxtrot", "golf", "hotel",
];
const SHARES: [u32; 5] = [5, 25, 50, 75, 95];
const RARE_DOCS: u32 = 64;

fn main() -> tantivy::Result<()> {
    let num_docs: u32 = std::env::args()
        .nth(1)
        .map(|s| s.parse().expect("num_docs must be an integer"))
        .unwrap_or(2_000_000);

    let mut builder = Schema::builder();
    let status = builder.add_text_field("status", STRING);
    let kind = builder.add_text_field("kind", STRING);
    let body = builder.add_text_field("body", TEXT);
    let schema = builder.build();
    let index = Index::create_from_tempdir(schema)?;

    let started = Instant::now();
    {
        let mut writer: IndexWriter<TantivyDocument> =
            index.writer_with_num_threads(1, 1_500_000_000)?;
        let rare_starts: Vec<u32> = SHARES
            .iter()
            .map(|share| (num_docs as u64 * *share as u64 / 100) as u32)
            .collect();
        for doc_id in 0..num_docs {
            let mut text = String::new();
            text.push_str(WORDS[(doc_id % 8) as usize]);
            text.push(' ');
            text.push_str(WORDS[((doc_id / 8) % 8) as usize]);
            text.push_str(" alpha");
            for (share, start) in SHARES.iter().zip(&rare_starts) {
                if doc_id >= *start && doc_id < start + RARE_DOCS * 7 && (doc_id - start) % 7 == 0 {
                    text.push_str(&format!(" needle{share}"));
                }
            }
            writer.add_document(doc!(
                status => if doc_id % 97 == 0 { "archived" } else { "live" },
                kind => if doc_id % 10 == 3 { "b" } else { "a" },
                body => text,
            ))?;
        }
        writer.commit()?;
        let ids = index.searchable_segment_ids()?;
        if ids.len() > 1 {
            writer.merge(&ids).wait()?;
        }
        writer.wait_merging_threads()?;
    }
    let reader = index.reader()?;
    let searcher = reader.searcher();
    println!(
        "indexed {} docs in {} segment(s), {:.1}s",
        searcher.num_docs(),
        searcher.segment_readers().len(),
        started.elapsed().as_secs_f64()
    );

    let term_query = |field, text: &str, option| -> Box<dyn Query> {
        Box::new(TermQuery::new(Term::from_field_text(field, text), option))
    };

    println!("rare term at | hits | median latency");
    for share in SHARES {
        let query = BooleanQuery::new(vec![
            (
                Occur::Must,
                term_query(body, &format!("needle{share}"), IndexRecordOption::WithFreqs),
            ),
            (Occur::Must, term_query(status, "live", IndexRecordOption::Basic)),
            (Occur::Must, term_query(kind, "a", IndexRecordOption::Basic)),
            (Occur::Must, term_query(body, "alpha", IndexRecordOption::WithFreqs)),
        ]);
        let mut times: Vec<Duration> = Vec::new();
        let mut hits = 0;
        for _ in 0..41 {
            let t = Instant::now();
            let (count, top) =
                searcher.search(&query, &(Count, TopDocs::with_limit(10).order_by_score()))?;
            times.push(t.elapsed());
            hits = count;
            assert!(top.len() <= 10);
        }
        times.sort();
        println!(
            "{:>11}% | {:>4} | {:?}",
            share,
            hits,
            times[times.len() / 2]
        );
    }
    Ok(())
}
