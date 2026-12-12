use hampel_filter::HampelExt;

fn main() {
    let x = [-14.0f64, -13.0, -4.0, 4.0, 14.0];
    let raw: Vec<_> = x.into_iter().hampel::<5>(1.3).collect();
    let units = 2.0f64.powi(1020);
    let scaled: Vec<_> = x.into_iter().map(|v| v * units)
        .hampel::<5>(1.3).map(|v| v / units).collect();
    println!("original units: {raw:?}");
    println!("converted units: {scaled:?}");
}
