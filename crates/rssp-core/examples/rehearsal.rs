use rssp_core::parse::extract_sections;
use rssp_core::stats::{minimize_chart_count_rows_notes, ChartNotesScratch};

fn main() -> std::io::Result<()> {
    let song = b"#TITLE:Window seat;#BPMS:0=135;\n#NOTES:dance-single:Morning:Hard:8:0,0,0,0,0:\n1[7]000\n// second phrase: keep the cross-step; play the tail below\n0010\n;\n";
    let parsed = extract_sections(song, "sm")?;
    let mut scratch = ChartNotesScratch::default();
    let (rows, _, _, _, _) = minimize_chart_count_rows_notes(parsed.notes_list[0].note_data, 4, &mut scratch);
    println!("Playable rows: {:?}", String::from_utf8_lossy(&rows));
    println!("Expected rows in this arrangement: 1000\\n0010\\n");
    Ok(())
}
