use deunicode::deunicode_with_tofu_cow;
fn main() {
    let row = deunicode_with_tofu_cow("北\u{0301} 港", "?");
    println!("catalog label: {:?}", row);
    let row = deunicode_with_tofu_cow("东\u{10fffd}1", " [缺]");
    println!("label with placeholder: {:?}", row);
}
