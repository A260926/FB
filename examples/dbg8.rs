use xml::reader::EventReader;
fn main() {
    let data = std::fs::read("examples/testdata/feed.xml").unwrap();
    let mut r = EventReader::new(data.as_slice());
    let mut n = 0;
    loop {
        match r.next() {
            Ok(e) => {
                n += 1;
                if matches!(e, xml::reader::XmlEvent::EndDocument) {
                    println!("EndDocument after {n}");
                    break;
                }
            }
            Err(e) => {
                println!("error after {n}: {e}");
                println!("debug: {e:?}");
                break;
            }
        }
    }
}
