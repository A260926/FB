package baseline_test

import (
 "bytes"
 "encoding/json"
 "sync"
 "sync/atomic"
 "testing"
 gtf "github.com/noneback/go-taskflow"
)

func TestBaselineDiamond(t *testing.T) {
 tf := gtf.NewTaskFlow("approval")
 entered := make(chan string, 2)
 release := make(chan struct{})
 var finished atomic.Int32
 var joined atomic.Bool
 a := tf.NewTask("policy", func(){ entered <- "policy"; <-release; finished.Add(1) })
 b := tf.NewTask("preview", func(){ entered <- "preview"; <-release; finished.Add(1) })
 j := tf.NewTask("publish", func(){ joined.Store(finished.Load()==2) })
 a.Precede(j); b.Precede(j)
 ex := gtf.NewExecutor(4, gtf.WithTracer())
 done := make(chan struct{})
 go func(){ ex.Run(tf).Wait(); close(done) }()
 x,y := <-entered, <-entered
 if x==y { t.Fatal("branches not distinct") }
 close(release); <-done
 if !joined.Load() { t.Fatal("join started before both dependencies") }
 var trace bytes.Buffer
 if err:=ex.Trace(&trace); err!=nil { t.Fatal(err) }
 var events []struct{Name string `json:"name"`}
 if err:=json.Unmarshal(trace.Bytes(), &events); err!=nil {t.Fatal(err)}
 if len(events)!=3 { t.Fatalf("events=%v",events) }
 t.Log("BASELINE diamond: two branches completed before publish; trace=3")
}

func TestBaselineSequentialSubflow(t *testing.T) {
 tf := gtf.NewTaskFlow("nested")
 var expanded, leaves atomic.Int32
 var mu sync.Mutex
 var observed []int32
 s := tf.NewSubflow("review",func(sf *gtf.Subflow){
  expanded.Add(1)
  a:=sf.NewTask("check",func(){leaves.Add(1)})
  b:=sf.NewTask("prepare",func(){leaves.Add(1)})
  a.Precede(b)
 })
 tail:=tf.NewTask("finish",func(){mu.Lock();observed=append(observed,leaves.Load());mu.Unlock()})
 s.Precede(tail)
 ex:=gtf.NewExecutor(8,gtf.WithProfiler())
 ex.Run(tf).Wait(); ex.Run(tf).Wait()
 if expanded.Load()!=1 || leaves.Load()!=4 { t.Fatalf("expanded=%d leaves=%d",expanded.Load(),leaves.Load()) }
 if len(observed)!=2 || observed[0]!=2 || observed[1]!=4 {t.Fatalf("join observations=%v",observed)}
 var profile bytes.Buffer
 if err:=ex.Profile(&profile);err!=nil {t.Fatal(err)}
 if !bytes.Contains(profile.Bytes(),[]byte("subflow,review")) || !bytes.Contains(profile.Bytes(),[]byte("static,check")) { t.Fatal(profile.String()) }
 t.Log("BASELINE subflow: expanded once; sequential runs leaf counts=2,4; profile contains parent")
}
