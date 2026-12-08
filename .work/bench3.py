import subprocess, re, math, sys
base = sys.argv[1]
new = sys.argv[2]
reps = int(sys.argv[3]) if len(sys.argv) > 3 else 9
docs = sys.argv[4:] or ['big_bench_b64', 'big_bench_chat', 'big_bench_attrs']
def timeit(bin, f):
    ts = []
    for _ in range(reps):
        r = subprocess.run([bin, '.work/%s.xml' % f, '--chunk', '8192', '--quiet'],
                           capture_output=True, text=True).stderr
        ts.append(float(re.search(r', ([0-9.]+) s,', r).group(1)))
    return min(ts)
ratios = []
print('%-18s %10s %10s %8s' % ('doc', 'base_s', 'new_s', 'speed'))
for d in docs:
    b = timeit(base, d)
    n = timeit(new, d)
    ratios.append(b / n)
    print('%-18s %10.3f %10.3f %7.2fx' % (d, b, n, b / n))
print('geomean %.2fx' % math.exp(sum(math.log(r) for r in ratios) / len(ratios)))
