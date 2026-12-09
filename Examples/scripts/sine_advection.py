#!/usr/bin/env python3
"""Periodic sine-wave advection check for HyPar (1D/2D linear advection).

Writes a case directory, runs the given HyPar executable in it and prints the
error against the exact solution and the change of the domain mean of u.

  python3 sine_advection.py --hypar <path/to/HyPar> --n 64 64 --rk 44 --tf 1
"""
import math, sys, os
def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument('--dir', default='sine_case'); ap.add_argument('--hypar', required=True); ap.add_argument('--n', type=int, nargs='+', default=[64, 64])
    ap.add_argument('--scheme', default='crweno5'); ap.add_argument('--rk', default='ssprk3')
    ap.add_argument('--cfl', type=float, default=0.4); ap.add_argument('--tf', type=float, default=1.0)
    ap.add_argument('--adv', type=float, nargs='+', default=[1.0, 1.0])
    a = ap.parse_args()
    nd = len(a.n); adv = (a.adv + [1.0]*3)[:nd]
    h = min(1.0/n for n in a.n); dt0 = a.cfl*h/max(abs(v) for v in adv)
    nit = max(1, math.ceil(a.tf/dt0 - 1e-9)); dt = a.tf/nit
    os.makedirs(a.dir, exist_ok=True)
    w = lambda f, s: open(os.path.join(a.dir, f), 'w').write(s)
    w('solver.inp', f"""begin
	ndims              {nd}
	nvars              1
	size               {' '.join(map(str,a.n))}
	iproc              {' '.join(['1']*nd)}
	ghost              3
	n_iter             {nit}
	restart_iter       0
	time_scheme        rk
	time_scheme_type   {a.rk}
	hyp_space_scheme   {a.scheme}
	hyp_flux_split     no
	hyp_interp_type    components
	par_space_type     nonconservative-1stage
	par_space_scheme   4
	dt                 {dt:.17e}
	conservation_check yes
	screen_op_iter     {nit}
	file_op_iter       {nit}
	op_file_format     text
	ip_file_type       ascii
	input_mode         serial
	output_mode        serial
	op_overwrite       yes
	model              linear-advection-diffusion-reaction
end
""")
    b = [f"periodic {d} {f} " + ' '.join(('0 0' if e == d else '0 1') for e in range(nd)) for d in range(nd) for f in (1, -1)]
    w('boundary.inp', f"{len(b)}\n" + '\n'.join(b) + '\n')
    w('physics.inp', "begin\n\tadvection " + ' '.join(map(repr, adv)) + "\nend\n")
    w('weno.inp', "begin\n\tmapped 0\n\tborges 0\n\tyc 1\n\tno_limiting 0\n\tepsilon 1e-6\n\tp 2.0\n\trc 0.3\n\txi 0.001\n\ttol 1e-16\nend\n")
    w('lusolver.inp', "begin\n\treducedsolvetype jacobi\n\tevaluate_norm 1\n\tmaxiter 10\n\tatol 1e-12\n\trtol 1e-10\n\tverbose 0\nend\n")
    xs = [[i/n for i in range(n)] for n in a.n]
    def field(t):
        import itertools
        idx = itertools.product(*[range(n) for n in reversed(a.n)])  # last dim slowest
        out = []
        for rev in idx:
            ii = rev[::-1]
            v = math.sin(2*math.pi*(xs[0][ii[0]] - adv[0]*t))
            for d in range(1, nd):
                v *= math.cos(2*math.pi*(xs[d][ii[d]] - adv[d]*t))
            out.append(v)
        return out
    for name, t in (('initial.inp', 0.0), ('exact.inp', nit*dt)):
        with open(os.path.join(a.dir, name), 'w') as f:
            for d in range(nd): f.write(' '.join(f"{x:.16e}" for x in xs[d]) + '\n')
            f.write(' '.join(f"{v:.16e}" for v in field(t)) + '\n')
    print(f"case {a.dir}: n={a.n} scheme={a.scheme} rk={a.rk} dt={dt:.6e} n_iter={nit} tf={nit*dt}")
    import subprocess, re
    with open(os.path.join(a.dir, 'run.log'), 'w') as f:
        rc = subprocess.run([os.path.abspath(a.hypar)], cwd=a.dir, stdout=f, stderr=subprocess.STDOUT).returncode
    log = open(os.path.join(a.dir, 'run.log'), errors='replace').read()
    m = re.search(r"L2\s+Error\s*:\s*(\S+)", log)
    print(f"exit code      : {rc}")
    print(f"L2 error       : {m.group(1) if m else 'n/a'}")
    try:
        v = [float(l.split()[-1]) for l in open(os.path.join(a.dir, 'op.dat')) if l.strip()]
        print(f"mean of u (t=0 exact value 0): {sum(v)/len(v):.3e}")
    except OSError:
        print("no solution output (see run.log)")
main()
