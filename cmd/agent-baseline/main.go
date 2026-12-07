package main
import (
 "crypto/ed25519"
 "crypto/rand"
 "fmt"
 "io"
 "os"
 "os/exec"
 "golang.org/x/crypto/ssh"
 "golang.org/x/crypto/ssh/agent"
)
type stream struct { io.Reader; io.Writer }
func must(err error) { if err != nil { panic(err) } }
func main() {
 if len(os.Args)>1 && os.Args[1]=="serve" {
  err:=agent.ServeAgent(agent.NewKeyring(), stream{os.Stdin,os.Stdout});if err!=nil && err!=io.EOF{panic(err)};return
 }
 exe,err:=os.Executable();must(err)
 child:=exec.Command(exe,"serve");child.Stderr=os.Stderr
 in,err:=child.StdinPipe();must(err);out,err:=child.StdoutPipe();must(err);must(child.Start())
 c:=agent.NewClient(stream{out,in})
 pub,priv,err:=ed25519.GenerateKey(rand.Reader);must(err)
 key,err:=ssh.NewPublicKey(pub);must(err)
 must(c.Add(agent.AddedKey{PrivateKey:priv,Comment:"local-development-key"}))
 keys,err:=c.List();must(err);if len(keys)!=1||keys[0].Comment!="local-development-key" {panic("list mismatch")}
 data:=[]byte("normal build approval");sig,err:=c.Sign(key,data);must(err);must(key.Verify(data,sig))
 if c.Add(agent.AddedKey{PrivateKey:priv,ConfirmBeforeUse:true})==nil {panic("legacy confirm unexpectedly accepted")}
 must(c.Lock([]byte("public-test-lock")));keys,err=c.List();must(err);if len(keys)!=0 {panic("locked list")}
 must(c.Unlock([]byte("public-test-lock")));sig,err=c.Sign(key,data);must(err);must(key.Verify(data,sig))
 must(c.Remove(key));keys,err=c.List();must(err);if len(keys)!=0 {panic("remove")}
 must(in.Close());must(child.Wait())
 fmt.Println("AGENT_BASELINE_OK protocol=child-process signatures=2 legacy-confirm=rejected lock=hidden removed=1")
}
