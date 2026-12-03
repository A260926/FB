package main

import (
 "bufio"
 "encoding/json"
 "fmt"
 "os"
 "os/exec"
)
func main() {
 cmd:=exec.Command("go","test","-mod=vendor","-json","-race","-count=1","./page/...","-run","^TestScopedComponent")
 out,err:=cmd.StdoutPipe(); if err!=nil { panic(err) };cmd.Stderr=os.Stderr
 if err=cmd.Start();err!=nil {panic(err)}
 seen:=map[string]bool{}
 scanner:=bufio.NewScanner(out);scanner.Buffer(make([]byte,65536),4*1024*1024)
 for scanner.Scan(){ line:=scanner.Bytes();fmt.Println(string(line)); var e struct{Action,Test string}; if json.Unmarshal(line,&e)==nil && e.Action=="pass" {seen[e.Test]=true} }
 if err=scanner.Err();err!=nil{panic(err)};if err=cmd.Wait();err!=nil{fmt.Fprintln(os.Stderr,err);os.Exit(1)}
 for _,name:=range []string{"TestScopedComponentSockets","TestScopedComponentTree","TestScopedComponentRemount","TestScopedComponentFailure","TestScopedComponentInflight","TestScopedComponentSelfDetach","TestScopedComponentDisconnect"} {if !seen[name]{fmt.Fprintln(os.Stderr,"required executed test missing:",name);os.Exit(1)}}
 demo:=exec.Command("go","run","-mod=vendor","./cmd/scoped-components","--self-test");demo.Stdout=os.Stdout;demo.Stderr=os.Stderr
 if err=demo.Run();err!=nil{fmt.Fprintln(os.Stderr,err);os.Exit(1)}
}
