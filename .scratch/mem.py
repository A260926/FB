import subprocess, resource, sys, os, time

S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'

def run(cmd):
    # use /usr/bin/time -l isn't available; use ps-like sampling via python resource
    pid=os.fork()
    if pid==0:
        os.execv(cmd[0],cmd)
    _,status,ru=os.wait4(pid,0)
    return ru.ru_maxrss, status

if __name__=='__main__':
    csv=sys.argv[1]
    for who,bin in (('base',S+'base_cpp/fc_batch'),('new',S+'../cpp/fc_batch')):
        t=time.time()
        rss,st=run([bin,'ward',csv,S+'rss_out.txt'])
        print(who,'rss',rss/1024.0/1024.0,'MiB time',round(time.time()-t,3),'status',st)
