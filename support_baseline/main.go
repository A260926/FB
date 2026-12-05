package main

import (
 "fmt"
 "sync"
 "sync/atomic"
 do "github.com/samber/do/v2"
)
type resource struct { value string; closes *atomic.Int32 }
func (r *resource) Shutdown() error { r.closes.Add(1); return nil }
type view interface { Name() string }
func (r *resource) Name() string { return r.value }
func check(ok bool) { if !ok { panic("baseline assertion") } }
func main() {
 root:=do.New();var builds,closes atomic.Int32
 do.ProvideValue(root,"root-config")
 do.Provide(root,func(i do.Injector)(*resource,error){builds.Add(1);return &resource{do.MustInvoke[string](i),&closes},nil})
 do.As[*resource,view](root)
 a,b:=root.Scope("a"),root.Scope("b")
 do.ProvideValue(a,"tenant-a");do.ProvideValue(b,"tenant-b")
 var wg sync.WaitGroup
 got:=make([]*resource,12)
 for n:=range got {wg.Add(1);go func(n int){defer wg.Done();got[n]=do.MustInvoke[*resource](a)}(n)}
 wg.Wait()
 for _,r:=range got {check(r==got[0])}
 rb:=do.MustInvoke[*resource](b);check(rb==got[0]);check(builds.Load()==1)
 av:=do.MustInvoke[view](a);check(av==got[0]);check(av.Name()=="root-config")
 check(len(root.ListInvokedServices())>=1)
 check(a.Shutdown().Succeed);check(closes.Load()==0);check(b.Shutdown().Succeed);check(closes.Load()==0)
 check(root.Shutdown().Succeed);check(closes.Load()==1)
 fmt.Printf("BASELINE_SINGLETON builds=%d shared_siblings=1 config=root-config alias_identity=1 closes=%d\n",builds.Load(),closes.Load())
 root2:=do.New();var tries atomic.Int32
 do.ProvideNamed(root2,"retry",func(i do.Injector)(int,error){if tries.Add(1)==1{return 0,fmt.Errorf("first")};return 7,nil})
 _,err:=do.InvokeNamed[int](root2,"retry");check(err!=nil)
 v,err:=do.InvokeNamed[int](root2,"retry");check(err==nil&&v==7&&tries.Load()==2)
 fmt.Printf("BASELINE_RETRY attempts=%d value=%d\n",tries.Load(),v)
 check(root2.Shutdown().Succeed)
}
