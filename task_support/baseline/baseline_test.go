package baseline_test

import (
 "strings"
 "sync/atomic"
 "testing"
 di "github.com/sarulabs/di/v2"
)

type resource struct { db *resource; value string }
func TestBaselineScopes(t *testing.T) {
 b,_:=di.NewEnhancedBuilder()
 var roots, requests, closes atomic.Int32
 if err:=b.Add(&di.Def{Name:"database",Scope:di.App,Build:func(di.Container)(interface{},error){roots.Add(1);return &resource{value:"shared"},nil},Close:func(interface{})error{closes.Add(1);return nil}});err!=nil{t.Fatal(err)}
 if err:=b.Add(&di.Def{Name:"work",Scope:di.Request,Build:func(c di.Container)(interface{},error){d,e:=c.SafeGet("database");if e!=nil{return nil,e};requests.Add(1);return &resource{db:d.(*resource),value:"request"},nil},Close:func(interface{})error{closes.Add(1);return nil}});err!=nil{t.Fatal(err)}
 app,err:=b.Build();if err!=nil{t.Fatal(err)}
 r1,_:=app.SubContainer();r2,_:=app.SubContainer()
 x:=r1.Get("work").(*resource);y:=r2.Get("work").(*resource)
 if r1.Get("work")!=x || x==y || x.db!=y.db || roots.Load()!=1 || requests.Load()!=2{t.Fatal("scope ownership mismatch")}
 if err:=r1.Delete();err!=nil{t.Fatal(err)}
 if closes.Load()!=1 || r2.IsClosed(){t.Fatal("sibling closed")}
 if err:=r2.Delete();err!=nil{t.Fatal(err)}
 if err:=app.Delete();err!=nil{t.Fatal(err)}
 if closes.Load()!=3{t.Fatalf("closes=%d",closes.Load())}
 t.Log("BASELINE scope: one app instance; two request instances; explicit leaf-first delete closes=3")
}

func TestBaselineSingleflight(t *testing.T) {
 b,_:=di.NewEnhancedBuilder()
 entered:=make(chan struct{});release:=make(chan struct{})
 var built atomic.Int32
 b.Add(&di.Def{Name:"service",Build:func(di.Container)(interface{},error){built.Add(1);close(entered);<-release;return &resource{value:"ready"},nil}})
 app,_:=b.Build()
 results:=make(chan interface{},2);errs:=make(chan error,2)
 go func(){v,e:=app.SafeGet("service");results<-v;errs<-e}()
 <-entered
 go func(){v,e:=app.SafeGet("service");results<-v;errs<-e}()
 close(release)
 x,y:=<-results,<-results
 if <-errs!=nil || <-errs!=nil || x!=y || built.Load()!=1{t.Fatal("singleflight mismatch")}
 app.Delete()
 t.Log("BASELINE singleflight: two callers share one successful factory")
}

func TestBaselineSynchronousCycleRetry(t *testing.T) {
 b,_:=di.NewEnhancedBuilder()
 var loop atomic.Bool;loop.Store(true)
 b.Add(&di.Def{Name:"A",Build:func(c di.Container)(interface{},error){if loop.Load(){return c.SafeGet("B")};return &resource{value:"recovered"},nil}})
 b.Add(&di.Def{Name:"B",Build:func(c di.Container)(interface{},error){return c.SafeGet("A")}})
 app,_:=b.Build()
 _,err:=app.SafeGet("A")
 if err==nil || !strings.Contains(err.Error(),"cycle"){t.Fatalf("cycle error=%v",err)}
 loop.Store(false)
 obj,err:=app.SafeGet("A");if err!=nil || obj.(*resource).value!="recovered"{t.Fatalf("retry=%v,%v",obj,err)}
 app.Delete()
 t.Log("BASELINE synchronous cycle: error returned; later explicit retry succeeds")
}
