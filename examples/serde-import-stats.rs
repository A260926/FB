use std::{env, error::Error, fs, process, time::Instant};

use bstr::BString;
use serde::Deserialize;

#[derive(Debug, Deserialize)]
struct Order {
    order_id: u64,
    customer: String,
    city: String,
    address: String,
    remark: String,
    amount: f64,
    raw_label: BString,
}

fn run() -> Result<(), Box<dyn Error>> {
    let path = match env::args_os().nth(1) {
        None => return Err(From::from("usage: serde-import-stats <file.csv>")),
        Some(path) => path,
    };
    let data = fs::read(path)?;

    let mut ok = 0u64;
    let mut failed = 0u64;
    let mut rdr = csv::Reader::from_reader(&data[..]);
    for result in rdr.deserialize::<Order>() {
        match result {
            Ok(_) => ok += 1,
            Err(err) => {
                failed += 1;
                if failed <= 5 {
                    println!("error: {}", err);
                }
            }
        }
    }
    println!("records ok: {}, failed: {}", ok, failed);

    let passes = 2000;
    let start = Instant::now();
    let mut rows = 0u64;
    for _ in 0..passes {
        let mut rdr = csv::Reader::from_reader(&data[..]);
        for result in rdr.deserialize::<Order>() {
            if let Ok(order) = result {
                rows += order.order_id & 1;
            }
            rows += 1;
        }
    }
    let secs = start.elapsed().as_secs_f64();
    let mib = (data.len() * passes) as f64 / (1024.0 * 1024.0);
    println!(
        "{} passes, {:.1} MiB in {:.3}s, {:.1} MiB/s ({} rows)",
        passes,
        mib,
        secs,
        mib / secs,
        rows
    );
    Ok(())
}

fn main() {
    if let Err(err) = run() {
        println!("{}", err);
        process::exit(1);
    }
}
