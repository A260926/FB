use textwrap::{wrap_columns, Options, WordSeparator, WordSplitter, WrapAlgorithm};
fn main() {
    let config = Options::new(55).word_separator(WordSeparator::AsciiSpace)
        .word_splitter(WordSplitter::NoHyphenation).wrap_algorithm(WrapAlgorithm::FirstFit);
    for row in wrap_columns("清晨\n树林\n野兔\n湖边\n阳光\n河流\n雨水\n沙地\n群鸟\n山谷", 8, config, "[", "|", "]") {
        println!("{} | display width {}", row, textwrap::core::display_width(&row));
    }
}
