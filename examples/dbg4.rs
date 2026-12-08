fn main() {
    let data = std::fs::read("examples/testdata/feed.xml").unwrap();
    let s = String::from_utf8(data).unwrap();
    for (n, line) in s.lines().enumerate() {
        if (1534..=1536).contains(&(n + 1)) {
            println!("line {}: len={} {:?}", n + 1, line.len(), line);
        }
    }
}
