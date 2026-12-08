# Compare old parser (baseline worktree binary) vs new on whole feeds
import subprocess, glob, sys
files=sorted(glob.glob('.work/*.xml'))
files=[f for f in files if not any(x in f for x in ('bench','big','shape','chat_','attr0','attr4','attr12'))]
bad=0
for f in files:
    a=subprocess.run(['.work/base/target/release/examples/stream',f,'--whole','--quiet'],capture_output=True,text=True)
    b=subprocess.run(['./target/release/examples/stream',f,'--whole','--quiet'],capture_output=True,text=True)
    if a.stdout!=b.stdout:
        bad+=1
        print('DIFF',f)
        la=a.stdout.splitlines(); lb=b.stdout.splitlines()
        for i,(x,y) in enumerate(zip(la,lb)):
            if x!=y: print(' line',i,'\n  old:',x,'\n  new:',y); break
        if len(la)!=len(lb): print(' len',len(la),len(lb))
print('diffs',bad,'of',len(files))
