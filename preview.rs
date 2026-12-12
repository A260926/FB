use plotters_backend::{BackendColor, DrawingBackend};
use plotters_svg::SVGBackend;
fn main() {
    let mut text = String::new();
    let mut svg = SVGBackend::with_string(&mut text, (400, 160));
    let color = BackendColor { rgb:(20, 55, 90), alpha:0.75 };
    svg.draw_path([(17, 18)], &color).unwrap();
    svg.fill_polygon([(17, 18), (19, 22)], &color).unwrap();
    svg.draw_path([(8, 9), (10, 26)], &color).unwrap();
    svg.present().unwrap();
    drop(svg);
    print!("{text}");
}
