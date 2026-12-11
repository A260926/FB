//! Online usage scenario: a surrogate model that receives evaluations one at a time.
//!
//! Run with `cargo run --release --example online_update`.

use friedrich::gaussian_process::GaussianProcess;
use friedrich::kernel::Gaussian;
use friedrich::prior::ConstantPrior;
use std::time::Instant;

/// Small deterministic generator so that the example is reproducible without extra dependencies.
struct Rng(u64);
impl Rng
{
    fn uniform(&mut self) -> f64
    {
        self.0 = self.0.wrapping_mul(6364136223846793005).wrapping_add(1442695040888963407);
        ((self.0 >> 11) as f64) / ((1u64 << 53) as f64)
    }
}

fn objective(x: &[f64]) -> f64
{
    (1.3 * x[0]).cos() + 0.5 * x[x.len() - 1].sin() + 0.1 * x[0]
}

fn online_updates()
{
    println!("== online updates (noise 0.05) ==");
    let mut rng = Rng(42);
    let points: Vec<Vec<f64>> = (0..1400).map(|_| vec![rng.uniform() * 8.0, rng.uniform() * 8.0]).collect();
    let values: Vec<f64> = points.iter().map(|p| objective(p) + 0.05 * (rng.uniform() - 0.5)).collect();

    let mut gp = GaussianProcess::new(ConstantPrior::new(0.0),
                                      Gaussian::new(1.0, 1.0),
                                      0.05,
                                      None,
                                      points[..100].to_vec(),
                                      values[..100].to_vec());
    let mut start = Instant::now();
    let mut since = 0;
    for i in 100..points.len()
    {
        gp.add_samples(&points[i], &values[i]);
        since += 1;
        if (i + 1) % 200 == 0
        {
            println!("samples {:5}  {:6.3} ms/update", i + 1, start.elapsed().as_secs_f64() * 1e3 / since as f64);
            start = Instant::now();
            since = 0;
        }
    }
    let t = Instant::now();
    let _refit = GaussianProcess::new(ConstantPrior::new(0.0), Gaussian::new(1.0, 1.0), 0.05, None, points.clone(), values.clone());
    println!("refit from scratch on {} samples: {:.1} ms", points.len(), t.elapsed().as_secs_f64() * 1e3);
}

fn noiseless()
{
    println!("== noiseless simulator, cholesky_epsilon = 1e-8 ==");
    // a deterministic simulator queried by an optimizer that sometimes re-proposes a point it already evaluated
    let mut rng = Rng(7);
    let mut points: Vec<Vec<f64>> = vec![];
    for i in 0..60
    {
        if i > 3 && rng.uniform() < 0.3
        {
            let j = (rng.uniform() * points.len() as f64) as usize;
            let p = points[j].clone();
            points.push(p);
        }
        else
        {
            points.push(vec![rng.uniform() * 5.0]);
        }
    }
    let values: Vec<f64> = points.iter().map(|p| objective(p)).collect();
    let queries = vec![vec![0.7], vec![1.9], vec![3.1], vec![4.4]];

    let batch = GaussianProcess::new(ConstantPrior::new(0.0), Gaussian::new(1.0, 1.0), 0.0, Some(1e-8), points.clone(), values.clone());
    let (mean, var): (Vec<f64>, Vec<f64>) = batch.predict_mean_variance(&queries);
    println!("one-shot model   mean {:?}", mean);
    println!("one-shot model   var  {:?}", var);
    println!("one-shot model   likelihood {}", batch.likelihood());

    let result = std::panic::catch_unwind(|| {
        let mut gp = GaussianProcess::new(ConstantPrior::new(0.0), Gaussian::new(1.0, 1.0), 0.0, Some(1e-8), points[..5].to_vec(), values[..5].to_vec());
        for i in 5..points.len()
        {
            gp.add_samples(&points[i], &values[i]);
        }
        let (mean, var): (Vec<f64>, Vec<f64>) = gp.predict_mean_variance(&queries);
        (mean, var)
    });
    match result
    {
        Ok((mean, var)) =>
        {
            println!("online model     mean {:?}", mean);
            println!("online model     var  {:?}", var);
        }
        Err(_) => println!("online model     panicked while adding samples"),
    }
}

fn fitted_likelihood()
{
    println!("== hyper-parameter fit ==");
    let mut rng = Rng(3);
    let points: Vec<Vec<f64>> = (0..50).map(|i| vec![i as f64 * 0.2]).collect();
    let values: Vec<f64> = points.iter().map(|p| objective(p) + 0.1 * (rng.uniform() - 0.5)).collect();
    let mut gp = GaussianProcess::default(points, values);
    println!("likelihood before fit: {:.3}", gp.likelihood());
    gp.fit_parameters(true, true, 100, 0.05, chrono::Duration::seconds(60));
    println!("likelihood after fit:  {:.3}", gp.likelihood());
}

fn main()
{
    online_updates();
    noiseless();
    fitted_likelihood();
}
