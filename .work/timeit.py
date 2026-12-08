import subprocess,statistics,sys
files=sys.argv[2:]
b=sys.argv[1]
for f in files:
    ts=[]
    for k in range(5):
        r=subprocess.run([b,'.work/%s.xml'%f],capture_output=True,text=True).stderr.strip()
        ts.append(float(r.split()[2][:-1]))
    print(f,'median %.3fs'%statistics.median(ts))
